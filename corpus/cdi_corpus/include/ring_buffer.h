/* ring_buffer.h - a fixed-capacity byte ring buffer.
 *
 * Exercises: a struct passed by pointer, a 1-D array member, modular index arithmetic, and the
 * full/empty boundary conditions that separate a correct ring from a broken one.
 */
#ifndef BEACON_RING_BUFFER_H
#define BEACON_RING_BUFFER_H

#include "beacon_types.h"

#define RB_CAPACITY 16u

typedef struct {
    bcn_u8  data[RB_CAPACITY];   /* 1-D array member */
    bcn_u16 head;                /* next write index */
    bcn_u16 tail;                /* next read index  */
    bcn_u16 count;               /* live elements    */
} ring_buffer;

void       rb_init(ring_buffer *rb);
bcn_bool   rb_is_empty(const ring_buffer *rb);
bcn_bool   rb_is_full(const ring_buffer *rb);
bcn_u16    rb_count(const ring_buffer *rb);
bcn_status rb_push(ring_buffer *rb, bcn_u8 value);
bcn_status rb_pop(ring_buffer *rb, bcn_u8 *out);
bcn_status rb_peek(const ring_buffer *rb, bcn_u8 *out);
bcn_u16    rb_drain(ring_buffer *rb, bcn_u8 *dst, bcn_u16 max);

#endif /* BEACON_RING_BUFFER_H */
