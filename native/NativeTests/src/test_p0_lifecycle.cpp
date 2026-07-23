//==============================================================================
// P0 Stage 4 - TestEnvironment lifecycle (EnvironmentSession).
// create / load / save / save_as / reload / clone / delete + dirty transitions + overwrite + file
// errors + malformed documents. Lifecycle coordinates model + serializer + filesystem + Status.
// NO validation tests (validation is Stage 5).
//==============================================================================

#include "product/test_environment.h"
#include "product/environment_session.h"

#include "test_harness.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace cdi::product;
namespace fs = std::filesystem;

namespace {

using cdi::core::Status;

// A unique temp file path per call (parent dir created).
std::string temp_env_path(const char* tag) {
    static int counter = 0;
    fs::path dir = fs::temp_directory_path() / "cdi_p0_lifecycle";
    std::error_code ec; fs::create_directories(dir, ec);
    return (dir / (std::string(tag) + "_" + std::to_string(counter++) + ".cdienv.json")).string();
}

void test_p0l_create_mints_new_unsaved() {
    TEST("P0 Stage4: create makes a NEW, unsaved session with a minted id");
    EnvironmentSession s = EnvironmentSession::create("queue");
    CHECK(s.state() == EnvironmentState::New);
    CHECK(s.is_new());
    CHECK(!s.environment().id.empty());          // id minted by lifecycle
    CHECK(s.environment().name == "queue");
    CHECK(s.path().empty());
}

void test_p0l_create_ids_are_unique() {
    TEST("P0 Stage4: each create mints a distinct id");
    EnvironmentSession a = EnvironmentSession::create("a");
    EnvironmentSession b = EnvironmentSession::create("b");
    CHECK(a.environment().id != b.environment().id);
}

void test_p0l_save_as_then_load_roundtrip() {
    TEST("P0 Stage4: save_as writes to disk and load reconstructs an equal environment");
    EnvironmentSession s = EnvironmentSession::create("q");
    s.environment().description = "d";
    s.environment().units.push_back(Unit{"src/q.c"});
    const std::string p = temp_env_path("rt");

    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);
    CHECK(s.path() == p);

    cdi::core::Result<EnvironmentSession> loaded = EnvironmentSession::load(p);
    REQUIRE(loaded.has_value());
    CHECK(loaded.value().state() == EnvironmentState::Clean);
    CHECK(loaded.value().environment() == s.environment());
}

void test_p0l_save_requires_bound_path() {
    TEST("P0 Stage4: save on a NEW session is InvalidState; save_as then save works");
    EnvironmentSession s = EnvironmentSession::create("q");
    CHECK(s.save() == Status::InvalidState);     // NEW: nothing bound
    const std::string p = temp_env_path("sr");
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.save() == Status::Ok);               // now bound
}

void test_p0l_dirty_transitions() {
    TEST("P0 Stage4: NEW -> Clean (save) -> Dirty (edit) -> Clean (save); revert-to-snapshot is Clean");
    const std::string p = temp_env_path("dt");
    EnvironmentSession s = EnvironmentSession::create("q");
    CHECK(s.state() == EnvironmentState::New);

    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    s.environment().description = "changed";
    CHECK(s.state() == EnvironmentState::Dirty);
    CHECK(s.is_dirty());

    CHECK(s.save() == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    s.environment().name = "zzz";                 // edit away from snapshot
    CHECK(s.state() == EnvironmentState::Dirty);
    s.environment().name = "q";                   // edit back to the snapshot value
    CHECK(s.state() == EnvironmentState::Clean);  // snapshot comparison => Clean again
}

void test_p0l_reload_discards_edits() {
    TEST("P0 Stage4: reload restores the on-disk value and discards unsaved edits");
    const std::string p = temp_env_path("rl");
    EnvironmentSession s = EnvironmentSession::create("q");
    CHECK(s.save_as(p) == Status::Ok);
    const std::string on_disk_name = s.environment().name;

    s.environment().name = "edited";
    CHECK(s.state() == EnvironmentState::Dirty);

    CHECK(s.reload() == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);
    CHECK(s.environment().name == on_disk_name);   // edit gone
}

void test_p0l_clone_new_identity_source_intact() {
    TEST("P0 Stage4: clone makes an independent NEW copy with a new id; source unchanged");
    EnvironmentSession s = EnvironmentSession::create("orig");
    s.environment().units.push_back(Unit{"a.c"});

    EnvironmentSession c = s.clone("copy");
    CHECK(c.state() == EnvironmentState::New);
    CHECK(c.path().empty());
    CHECK(c.environment().id != s.environment().id);        // new identity
    CHECK(c.environment().name == "copy");
    CHECK(c.environment().units == s.environment().units);  // content deep-copied
    CHECK(s.environment().name == "orig");                  // source untouched
}

void test_p0l_overwrite_makes_backup() {
    TEST("P0 Stage4: overwriting an existing file backs up the prior good version");
    const std::string p = temp_env_path("ow");
    EnvironmentSession s = EnvironmentSession::create("q");
    CHECK(s.save_as(p) == Status::Ok);           // first write: no prior file to back up
    s.environment().description = "v2";
    CHECK(s.save() == Status::Ok);               // overwrite: prior version backed up

    cdi::core::Result<EnvironmentSession> loaded = EnvironmentSession::load(p);
    REQUIRE(loaded.has_value());
    CHECK(loaded.value().environment().description == "v2");

    fs::path bak(p); bak += ".bak";
    CHECK(fs::exists(bak));
}

void test_p0l_file_errors() {
    TEST("P0 Stage4: missing file -> NotFound; unwritable target -> IoError");
    cdi::core::Result<EnvironmentSession> r = EnvironmentSession::load(temp_env_path("nf"));  // never created
    CHECK(!r.has_value());
    CHECK(r.error() == Status::NotFound);

    const std::string bad =
        (fs::temp_directory_path() / "cdi_p0_absent_dir_zzz" / "x.cdienv.json").string();  // dir absent
    EnvironmentSession s = EnvironmentSession::create("q");
    CHECK(s.save_as(bad) == Status::IoError);
}

void test_p0l_malformed_document() {
    TEST("P0 Stage4: loading a malformed document surfaces the deserializer error");
    const std::string p = temp_env_path("mf");
    { std::ofstream f(p, std::ios::binary); f << "{ not valid json "; }
    cdi::core::Result<EnvironmentSession> r = EnvironmentSession::load(p);
    CHECK(!r.has_value());
    CHECK(r.error() == Status::MalformedInput);
}

void test_p0l_delete_removes_file() {
    TEST("P0 Stage4: remove deletes the file; a subsequent load is NotFound");
    const std::string p = temp_env_path("del");
    EnvironmentSession s = EnvironmentSession::create("q");
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(fs::exists(p));

    CHECK(EnvironmentSession::remove(p) == Status::Ok);
    CHECK(!fs::exists(p));
    CHECK(!EnvironmentSession::load(p).has_value());
}

}  // namespace

void run_p0_lifecycle_tests() {
    test_p0l_create_mints_new_unsaved();
    test_p0l_create_ids_are_unique();
    test_p0l_save_as_then_load_roundtrip();
    test_p0l_save_requires_bound_path();
    test_p0l_dirty_transitions();
    test_p0l_reload_discards_edits();
    test_p0l_clone_new_identity_source_intact();
    test_p0l_overwrite_makes_backup();
    test_p0l_file_errors();
    test_p0l_malformed_document();
    test_p0l_delete_removes_file();
}
