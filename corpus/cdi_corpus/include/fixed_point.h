/* fixed_point.h - Q16.16 fixed-point arithmetic with saturation.
 *
 * Exercises: pure scalar functions, relational boundary decisions, saturation/clamp ranges, and
 * const inputs. No globals, no pointers - the cleanest functions for automatic-oracle testing.
 */
#ifndef BEACON_FIXED_POINT_H
#define BEACON_FIXED_POINT_H

#include "beacon_types.h"

#define FP_SHIFT 16
#define FP_ONE   ((bcn_fixed)(1 << FP_SHIFT))
#define FP_MAX   ((bcn_fixed)0x7FFFFFFF)
#define FP_MIN   ((bcn_fixed)0x80000000)

bcn_fixed fp_from_int(bcn_i32 whole);
bcn_i32   fp_to_int(bcn_fixed q);
bcn_fixed fp_add(bcn_fixed a, bcn_fixed b);
bcn_fixed fp_sub(bcn_fixed a, bcn_fixed b);
bcn_fixed fp_mul(bcn_fixed a, bcn_fixed b);
bcn_fixed fp_div(bcn_fixed a, bcn_fixed b);
bcn_fixed fp_clamp(bcn_fixed v, bcn_fixed lo, bcn_fixed hi);
bcn_fixed fp_lerp(bcn_fixed a, bcn_fixed b, bcn_fixed t);
bcn_i32   fp_sign(bcn_fixed v);

#endif /* BEACON_FIXED_POINT_H */
