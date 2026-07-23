/* stats.h - running statistics over a stream of integers.
 *
 * Exercises: a struct accumulator, arrays passed by pointer + length, min/max/mean with a
 * boundary (empty-sample) guard, a block-scope STATIC counter, and a file-scope RW call counter
 * (carried state read+written -> the oracle must ask for a user assertion).
 */
#ifndef BEACON_STATS_H
#define BEACON_STATS_H

#include "beacon_types.h"

typedef struct {
    bcn_i32 count;
    bcn_i32 sum;
    bcn_i32 min;
    bcn_i32 max;
} stats_acc;

void      stats_reset(stats_acc *a);
void      stats_push(stats_acc *a, bcn_i32 value);
bcn_i32   stats_mean(const stats_acc *a);
bcn_i32   stats_range(const stats_acc *a);
void      stats_accumulate(stats_acc *a, const bcn_i32 *values, bcn_u16 n);
bcn_i32   stats_max_of(const bcn_i32 *values, bcn_u16 n, bcn_bool *ok);
bcn_u32   stats_push_calls(void);
bcn_i32   stats_saturating_sum(const bcn_i32 *values, bcn_u16 n);

#endif /* BEACON_STATS_H */
