/* beacon_hal.h - the hardware abstraction layer, DECLARED BUT NEVER DEFINED.
 *
 * These are the corpus's external dependencies. No .c file implements them, so any function that
 * calls one forces the engine to synthesise a stub - which is exactly the behaviour we want to
 * validate (return-value injection, call-count expectations, isolation of the unit under test).
 *
 * `gcc -c` compiles each translation unit without linking, so undefined externs are legal here.
 */
#ifndef BEACON_HAL_H
#define BEACON_HAL_H

#include "beacon_types.h"

/* Reads a raw sample from a hardware channel. Stubbed: the engine injects the returned value. */
bcn_i32 hal_read_raw(bcn_u8 channel);

/* Returns the monotonic millisecond tick. Stubbed. */
bcn_u32 hal_now_ms(void);

/* Drives an output line. Void return, one param - stubbed for call-count expectations. */
void hal_set_output(bcn_u8 channel, bcn_i32 value);

/* Reports a fault code to the platform. Void, one param. */
void hal_report_fault(bcn_status code);

#endif /* BEACON_HAL_H */
