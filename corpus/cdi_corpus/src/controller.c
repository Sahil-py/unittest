#include "controller.h"
#include "fixed_point.h"
#include "beacon_hal.h"

/* File-scope RW global: how many steps this program has run across all controllers. */
static bcn_u32 g_step_count = 0;

/* Initialise every sub-component. Direct calls into three modules (call-graph fan-out). */
void controller_init(controller *c, bcn_u8 channel)
{
    if (c == 0) {
        return;
    }
    sensor_init(&c->input, channel);
    cmd_reset(&c->cmd);
    sm_init(&c->sm);
    c->mode = MODE_IDLE;
    c->setpoint = 0;
}

/* Configure mode + setpoint, validating both. A switch over the mode enum with a reject path. */
bcn_status controller_configure(controller *c, bcn_mode mode, bcn_i32 setpoint)
{
    if (c == 0) {
        return BCN_ERR_NULL;
    }
    switch (mode) {
        case MODE_IDLE:
        case MODE_ACTIVE:
        case MODE_SLEEP:
            c->mode = mode;
            c->setpoint = setpoint;
            return BCN_OK;
        case MODE_FAULT:
            return BCN_ERR_STATE;          /* cannot be commanded into FAULT */
        default:
            return BCN_ERR_RANGE;          /* unknown mode value */
    }
}

/* One control step: read the sensor, compute the error against the setpoint, drive the output.
 * Deep chain: controller_step -> sensor_read -> hal_read_raw (stub) & sensor_apply -> fp_* .
 * Also writes a global (carried state) and calls a stubbed output. */
bcn_i32 controller_step(controller *c)
{
    if (c == 0) {
        return 0;
    }
    if (c->mode != MODE_ACTIVE) {
        return 0;                          /* only ACTIVE mode acts */
    }
    bcn_variant sample;
    if (sensor_read(&c->input, &sample) != BCN_OK) {   /* deep call */
        return 0;
    }
    bcn_i32 measured = sample.as.i;
    bcn_i32 error    = c->setpoint - measured;

    g_step_count = g_step_count + 1u;                  /* carried state */
    hal_set_output(c->input.channel, error);           /* stubbed, void */
    return error;
}

/* A DENSE classifier: maps an error magnitude + fault flag to a mode. Deliberately branch-heavy
 * (nested if chain + a switch-like ladder) so decision/condition coverage has something to bite.
 * Pure: no globals, no pointers - a strong automatic-oracle target. */
bcn_mode controller_classify(bcn_i32 error, bcn_u8 faulted)
{
    if (faulted != 0) {
        return MODE_FAULT;
    }
    bcn_i32 mag = (error < 0) ? -error : error;        /* abs, a decision */

    if (mag == 0) {
        return MODE_IDLE;
    }
    if (mag < 10) {
        return MODE_ACTIVE;
    }
    if (mag < 100) {
        if (error > 0) {
            return MODE_ACTIVE;            /* under setpoint: keep driving */
        }
        return MODE_SLEEP;                 /* over setpoint: ease off */
    }
    /* large error */
    if (error > 0) {
        return MODE_ACTIVE;
    }
    return MODE_FAULT;                     /* large negative error: treat as a fault */
}

/* Apply a caller-supplied transform through a FUNCTION-POINTER parameter (indirect call), with a
 * null-guard fallback to identity. */
bcn_i32 controller_apply_transform(bcn_i32 value, bcn_transform fn)
{
    if (fn == 0) {
        return value;                      /* identity when no transform given */
    }
    return fn(value);                      /* indirect call through the parameter */
}

/* Run a command program then take one step - integration across command + sensor + fixed_point.
 * Direct calls to cmd_run_program and controller_step; returns the resulting accumulator. */
bcn_i32 controller_pipeline(controller *c, const command *program, bcn_u16 n)
{
    if (c == 0 || program == 0) {
        return 0;
    }
    (void)cmd_run_program(&c->cmd, program, n);        /* direct call */
    (void)controller_step(c);                          /* direct call -> deep chain */
    return cmd_accumulator(&c->cmd);                   /* direct call */
}

/* Health predicate over several sub-components. Compound boolean conditions (condition coverage). */
bcn_bool controller_healthy(const controller *c)
{
    if (c == 0) {
        return BCN_FALSE;
    }
    bcn_bool sensor_ok = sensor_is_ready(&c->input);   /* direct call */
    bcn_bool sm_ok     = (sm_state_of(&c->sm) != ST_HALT) ? BCN_TRUE : BCN_FALSE;
    bcn_bool mode_ok   = (c->mode != MODE_FAULT) ? BCN_TRUE : BCN_FALSE;
    return (sensor_ok == BCN_TRUE && sm_ok == BCN_TRUE && mode_ok == BCN_TRUE)
               ? BCN_TRUE : BCN_FALSE;
}
