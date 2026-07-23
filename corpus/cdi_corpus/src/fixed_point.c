#include "fixed_point.h"

/* Convert an integer to Q16.16. Single scalar param, no branches. */
bcn_fixed fp_from_int(bcn_i32 whole)
{
    return (bcn_fixed)(whole << FP_SHIFT);
}

/* Truncate Q16.16 to integer. */
bcn_i32 fp_to_int(bcn_fixed q)
{
    return (bcn_i32)(q >> FP_SHIFT);
}

/* Saturating add: two boundary decisions (overflow high, overflow low). */
bcn_fixed fp_add(bcn_fixed a, bcn_fixed b)
{
    int64_t r = (int64_t)a + (int64_t)b;
    if (r > (int64_t)FP_MAX) {
        return FP_MAX;
    }
    if (r < (int64_t)FP_MIN) {
        return FP_MIN;
    }
    return (bcn_fixed)r;
}

/* Saturating subtract. */
bcn_fixed fp_sub(bcn_fixed a, bcn_fixed b)
{
    int64_t r = (int64_t)a - (int64_t)b;
    if (r > (int64_t)FP_MAX) {
        return FP_MAX;
    }
    if (r < (int64_t)FP_MIN) {
        return FP_MIN;
    }
    return (bcn_fixed)r;
}

/* Fixed-point multiply with rounding, saturating. */
bcn_fixed fp_mul(bcn_fixed a, bcn_fixed b)
{
    int64_t r = ((int64_t)a * (int64_t)b) >> FP_SHIFT;
    if (r > (int64_t)FP_MAX) {
        return FP_MAX;
    }
    if (r < (int64_t)FP_MIN) {
        return FP_MIN;
    }
    return (bcn_fixed)r;
}

/* Fixed-point divide. Guards divide-by-zero (returns a saturated value by sign of numerator). */
bcn_fixed fp_div(bcn_fixed a, bcn_fixed b)
{
    if (b == 0) {
        return (a >= 0) ? FP_MAX : FP_MIN;   /* boundary: signed saturation on divide-by-zero */
    }
    int64_t r = ((int64_t)a << FP_SHIFT) / (int64_t)b;
    if (r > (int64_t)FP_MAX) {
        return FP_MAX;
    }
    if (r < (int64_t)FP_MIN) {
        return FP_MIN;
    }
    return (bcn_fixed)r;
}

/* Clamp to [lo, hi]. Three relational branches; a classic boundary function. */
bcn_fixed fp_clamp(bcn_fixed v, bcn_fixed lo, bcn_fixed hi)
{
    if (lo > hi) {
        return v;               /* degenerate range: pass through */
    }
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

/* Linear interpolate a..b by t in [0,1] (Q16.16). Calls fp_* - direct call depth. */
bcn_fixed fp_lerp(bcn_fixed a, bcn_fixed b, bcn_fixed t)
{
    bcn_fixed clamped = fp_clamp(t, 0, FP_ONE);
    bcn_fixed span    = fp_sub(b, a);
    bcn_fixed scaled  = fp_mul(span, clamped);
    return fp_add(a, scaled);
}

/* Sign as -1 / 0 / +1. Two relational decisions. */
bcn_i32 fp_sign(bcn_fixed v)
{
    if (v > 0) {
        return 1;
    }
    if (v < 0) {
        return -1;
    }
    return 0;
}
