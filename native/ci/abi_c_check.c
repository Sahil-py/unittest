/*  CI GATE 1 - the mechanical proof of ABI purity.
 *
 *  This file is compiled with a C compiler, in C mode (/TC), with warnings as errors.
 *  If candoit_abi.h contained a class, a template, an exception, an STL type, a
 *  reference, or a default argument, this would not compile.
 *
 *  Everything else we say about "no C++ crosses the boundary" is intention.
 *  THIS is verification. Do not delete it.
 */
#include "candoit_abi.h"

int main(void) {
    cdi_engine_config cfg;
    cdi_engine        engine = 0;
    cdi_status        rc;

    cfg.size        = (uint32_t)sizeof(cdi_engine_config);
    cfg.abi_version = CDI_ABI_VERSION;
    cfg.reserved0   = 0u;
    cfg.reserved1   = 0u;

    rc = cdi_engine_initialize(&cfg, &engine);
    if (rc != CDI_STATUS_OK) {
        return 1;
    }
    (void)cdi_status_message(rc);
    (void)cdi_engine_shutdown(engine);

    return (int)cdi_get_abi_version();
}
