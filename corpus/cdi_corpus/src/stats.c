#include "stats.h"

/* File-scope RW global: how many times stats_push has been called, ever (carried state). */
static bcn_u32 g_push_calls = 0;

#define I32_MAX ((bcn_i32)0x7FFFFFFF)
#define I32_MIN ((bcn_i32)(-0x7FFFFFFF - 1))

/* Reset to the empty accumulator. Note min/max sentinels are inverted so the first push wins. */
void stats_reset(stats_acc *a)
{
    if (a == 0) {
        return;
    }
    a->count = 0;
    a->sum = 0;
    a->min = I32_MAX;
    a->max = I32_MIN;
}

/* Fold one value in. Updates min/max via relational branches and bumps a global counter and a
 * block-scope static (two kinds of carried state in one function). */
void stats_push(stats_acc *a, bcn_i32 value)
{
    static bcn_u32 s_local_seq = 0;   /* block-scope static: survives across calls */
    if (a == 0) {
        return;
    }
    s_local_seq = s_local_seq + 1u;
    g_push_calls = g_push_calls + 1u;

    a->count = a->count + 1;
    a->sum = a->sum + value;
    if (value < a->min) {
        a->min = value;
    }
    if (value > a->max) {
        a->max = value;
    }
}

/* Mean with an empty guard: dividing by count==0 must be prevented (boundary). */
bcn_i32 stats_mean(const stats_acc *a)
{
    if (a == 0 || a->count == 0) {
        return 0;                     /* no samples: mean is undefined, report 0 */
    }
    return a->sum / a->count;
}

/* Range = max - min, or 0 when empty. */
bcn_i32 stats_range(const stats_acc *a)
{
    if (a == 0 || a->count == 0) {
        return 0;
    }
    return a->max - a->min;
}

/* Fold an array in. Loop over a pointer+length, calling stats_push (direct call). */
void stats_accumulate(stats_acc *a, const bcn_i32 *values, bcn_u16 n)
{
    if (a == 0 || values == 0) {
        return;
    }
    for (bcn_u16 i = 0; i < n; ++i) {
        stats_push(a, values[i]);
    }
}

/* Max of an array, reporting success through an out-bool. Empty array -> ok=false, return 0.
 * Exercises a pointer array read + an out-pointer for the "is the result meaningful" flag. */
bcn_i32 stats_max_of(const bcn_i32 *values, bcn_u16 n, bcn_bool *ok)
{
    if (values == 0 || n == 0) {
        if (ok != 0) {
            *ok = BCN_FALSE;
        }
        return 0;
    }
    bcn_i32 best = values[0];
    for (bcn_u16 i = 1; i < n; ++i) {
        if (values[i] > best) {
            best = values[i];
        }
    }
    if (ok != 0) {
        *ok = BCN_TRUE;
    }
    return best;
}

/* Reads the global (carried state read). */
bcn_u32 stats_push_calls(void)
{
    return g_push_calls;
}

/* Saturating sum of an array: each add is boundary-checked against int32 limits. Loop + relational
 * saturation, no globals - a good automatic-oracle target with real decisions. */
bcn_i32 stats_saturating_sum(const bcn_i32 *values, bcn_u16 n)
{
    int64_t acc = 0;
    if (values == 0) {
        return 0;
    }
    for (bcn_u16 i = 0; i < n; ++i) {
        acc += (int64_t)values[i];
        if (acc > (int64_t)I32_MAX) {
            return I32_MAX;
        }
        if (acc < (int64_t)I32_MIN) {
            return I32_MIN;
        }
    }
    return (bcn_i32)acc;
}
