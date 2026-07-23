#include "product/environment_session.h"

#include "product/test_environment_store.h"   // Stage 3 serialize/deserialize - reused, not duplicated

#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>
#include <utility>

namespace cdi::product {
namespace {

namespace fs = std::filesystem;
using core::Status;

// -------------------------------------------------------------------------------------------------
// Identity minting. A random, opaque, UUID-shaped id (8-4-4-4-12 hex). Deliberately NON-deterministic
// (it is authored identity, not analysis output, so determinism invariant D1 does not apply) - which
// is exactly why it lives in the Product layer and not in Core.
std::string mint_id() {
    static thread_local std::mt19937_64 rng(std::random_device{}());
    static const char* kHex = "0123456789abcdef";
    auto emit = [](std::uint64_t v, int nibbles, std::string& out) {
        for (int i = nibbles - 1; i >= 0; --i) out += kHex[(v >> (i * 4)) & 0xF];
    };
    const std::uint64_t a = rng();
    const std::uint64_t b = rng();
    std::string s;
    emit(a >> 32, 8, s);                 s += '-';
    emit((a >> 16) & 0xFFFF, 4, s);      s += '-';
    emit(a & 0xFFFF, 4, s);              s += '-';
    emit((b >> 48) & 0xFFFF, 4, s);      s += '-';
    emit(b & 0xFFFFFFFFFFFFULL, 12, s);
    return s;
}

// -------------------------------------------------------------------------------------------------
// Filesystem. Atomic write = write a temp file in the same directory, back up any existing target,
// then atomically replace (MSVC std::filesystem::rename -> MoveFileEx with REPLACE_EXISTING). A crash
// at any point leaves either the previous good file or the fully-written new one - never a partial.
Status atomic_write(const std::string& target, const std::string& content) {
    fs::path t(target);
    fs::path tmp = t; tmp += ".tmp";

    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return Status::IoError;
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        f.flush();
        if (!f) return Status::IoError;
    }

    std::error_code ec;
    if (fs::exists(t, ec)) {
        fs::path bak = t; bak += ".bak";
        fs::copy_file(t, bak, fs::copy_options::overwrite_existing, ec);
        ec.clear();   // backup is best-effort; a failed backup must not fail the save
    }

    fs::rename(tmp, t, ec);
    if (ec) { std::error_code ec2; fs::remove(tmp, ec2); return Status::IoError; }
    return Status::Ok;
}

core::Result<std::string> read_file(const std::string& path) {
    std::error_code ec;
    if (!fs::exists(path, ec)) return Status::NotFound;
    std::ifstream f(path, std::ios::binary);
    if (!f) return Status::IoError;
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (f.bad()) return Status::IoError;
    return s;
}

}  // namespace

EnvironmentState EnvironmentSession::state() const {
    if (path_.empty()) return EnvironmentState::New;
    return (env_ == saved_) ? EnvironmentState::Clean : EnvironmentState::Dirty;
}

EnvironmentSession EnvironmentSession::create(std::string name) {
    EnvironmentSession s;
    s.env_.id   = mint_id();
    s.env_.name = std::move(name);
    // path_ stays empty => NEW; saved_ is meaningless until first save.
    return s;
}

core::Result<EnvironmentSession> EnvironmentSession::load(std::string path) {
    core::Result<std::string> text = read_file(path);
    if (!text) return text.error();

    EnvironmentSession s;
    core::Result<TestEnvironment> env = deserialize(text.value(), s.preserved_extras_);  // + capture unknowns
    if (!env) return env.error();
    s.env_   = env.value();
    s.saved_ = s.env_;                 // loaded == on disk => Clean
    s.path_  = std::move(path);
    return s;
}

core::Status EnvironmentSession::remove(const std::string& path) {
    std::error_code ec;
    fs::remove(path, ec);
    if (ec) return Status::IoError;
    fs::path bak(path); bak += ".bak";
    fs::remove(bak, ec);               // best-effort
    return Status::Ok;
}

core::Status EnvironmentSession::save() {
    if (path_.empty()) return Status::InvalidState;                       // NEW: caller must use save_as
    const Status w = atomic_write(path_, serialize(env_, preserved_extras_));  // re-emit unknowns
    if (core::is_error(w)) return w;                                      // saved_ NOT updated on failure
    saved_ = env_;                                                        // now Clean
    return Status::Ok;
}

core::Status EnvironmentSession::save_as(std::string path) {
    const Status w = atomic_write(path, serialize(env_, preserved_extras_));
    if (core::is_error(w)) return w;
    path_  = std::move(path);
    saved_ = env_;
    return Status::Ok;
}

core::Status EnvironmentSession::reload() {
    if (path_.empty()) return Status::InvalidState;
    core::Result<std::string> text = read_file(path_);
    if (!text) return text.error();
    core::json::Value extras;
    core::Result<TestEnvironment> env = deserialize(text.value(), extras);
    if (!env) return env.error();
    env_              = env.value();          // mutate only after both steps succeed (all-or-nothing)
    preserved_extras_ = std::move(extras);    // refresh unknowns from disk too
    saved_            = env_;
    return Status::Ok;
}

EnvironmentSession EnvironmentSession::clone(std::string new_name) const {
    EnvironmentSession s;
    s.env_             = env_;                // deep copy (value semantics)
    s.env_.id          = mint_id();          // new, independent identity
    s.env_.name        = std::move(new_name);
    s.preserved_extras_ = preserved_extras_;  // carry unknown keys to the clone (faithful copy)
    // path_ empty => the clone is NEW; *this is untouched.
    return s;
}

}  // namespace cdi::product
