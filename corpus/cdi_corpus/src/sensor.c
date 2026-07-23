#include "sensor.h"
#include "beacon_hal.h"
#include "fixed_point.h"

/* File-scope RO global: default calibration, read by sensor_init. */
static const sensor_calibration k_default_cal = { FP_ONE, 0 };

/* File-scope RW global: cache of the last scaled value any read produced (carried state). */
static bcn_i32 g_last_value = 0;

/* Initialise from the default calibration table. Reads k_default_cal (RO global). */
void sensor_init(sensor *s, bcn_u8 channel)
{
    if (s == 0) {
        return;
    }
    s->channel = channel;
    s->cal = k_default_cal;
    s->status.ready = 1;
    s->status.error = 0;
    s->status.calibrated = 0;
    s->status.channel = (bcn_u8)(channel & 0x7u);
    s->status.reserved = 0;
}

/* Override calibration; sets the `calibrated` status bit. */
void sensor_set_calibration(sensor *s, bcn_i32 gain, bcn_i32 offset)
{
    if (s == 0) {
        return;
    }
    s->cal.gain = gain;
    s->cal.offset = offset;
    s->status.calibrated = 1;
}

/* Apply calibration to a raw reading: (raw + offset) * gain, fixed-point. const sensor input,
 * calls fp_* (direct call depth). Pure w.r.t. globals. */
bcn_i32 sensor_apply(const sensor *s, bcn_i32 raw)
{
    if (s == 0) {
        return 0;
    }
    bcn_fixed shifted = fp_from_int(raw + s->cal.offset);
    bcn_fixed scaled  = fp_mul(shifted, s->cal.gain);
    return fp_to_int(scaled);
}

/* Read a sample through the HAL and write a tagged-union result. Exercises: an EXTERNAL stubbed
 * call (hal_read_raw), a discriminated union write, and a RW global update (carried state). */
bcn_status sensor_read(sensor *s, bcn_variant *out)
{
    if (s == 0 || out == 0) {
        return BCN_ERR_NULL;
    }
    if (s->status.ready == 0) {
        return BCN_ERR_STATE;
    }
    bcn_i32 raw = hal_read_raw(s->channel);      /* stubbed */
    bcn_i32 val = sensor_apply(s, raw);          /* direct call, depth to fp_* */
    out->kind = VAL_INT;
    out->as.i = val;
    g_last_value = val;                          /* carried state written */
    return BCN_OK;
}

/* Ready predicate over the bitfield status. */
bcn_bool sensor_is_ready(const sensor *s)
{
    if (s == 0) {
        return BCN_FALSE;
    }
    return (s->status.ready != 0 && s->status.error == 0) ? BCN_TRUE : BCN_FALSE;
}

/* Reads the RW global (carried state read only). */
bcn_i32 sensor_last_value(void)
{
    return g_last_value;
}

/* Self-test: reads the HAL twice, compares, reports a fault on mismatch. Two stubbed externals,
 * a switch on the outcome, and a defensive halting report path. */
bcn_status sensor_self_test(sensor *s)
{
    if (s == 0) {
        return BCN_ERR_NULL;
    }
    bcn_i32 a = hal_read_raw(s->channel);        /* stubbed */
    bcn_i32 b = hal_read_raw(s->channel);        /* stubbed */
    bcn_dir delta = (a == b) ? DIR_NONE : (a < b ? DIR_UP : DIR_DOWN);

    switch (delta) {
        case DIR_NONE:
            s->status.error = 0;
            return BCN_OK;
        case DIR_UP:
        case DIR_DOWN:
            s->status.error = 1;
            hal_report_fault(BCN_ERR_STATE);     /* stubbed, void */
            return BCN_ERR_STATE;
        default:
            return BCN_ERR_STATE;                /* unreachable given the enum, kept as a guard */
    }
}
