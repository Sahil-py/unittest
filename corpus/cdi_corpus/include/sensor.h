/* sensor.h - a calibrated sensor channel.
 *
 * Exercises: a nested struct (calibration inside sensor), a tagged union sample (raw vs scaled), a
 * bitfield status, reads through the HAL (stubbed external call), and file-scope calibration
 * globals (one const RO table, one RW last-value cache).
 */
#ifndef BEACON_SENSOR_H
#define BEACON_SENSOR_H

#include "beacon_types.h"

typedef struct {
    bcn_i32 gain;     /* Q16.16 multiplier */
    bcn_i32 offset;   /* raw units */
} sensor_calibration;

typedef struct {
    bcn_u8             channel;
    sensor_calibration cal;      /* nested struct */
    bcn_flags          status;   /* bitfield record */
} sensor;

void       sensor_init(sensor *s, bcn_u8 channel);
void       sensor_set_calibration(sensor *s, bcn_i32 gain, bcn_i32 offset);
bcn_i32    sensor_apply(const sensor *s, bcn_i32 raw);
bcn_status sensor_read(sensor *s, bcn_variant *out);
bcn_bool   sensor_is_ready(const sensor *s);
bcn_i32    sensor_last_value(void);
bcn_status sensor_self_test(sensor *s);

#endif /* BEACON_SENSOR_H */
