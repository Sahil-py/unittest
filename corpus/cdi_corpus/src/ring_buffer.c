#include "ring_buffer.h"

/* Reset to empty. Single struct-pointer param, no branches, one global-free effect. */
void rb_init(ring_buffer *rb)
{
    if (rb == 0) {
        return;                 /* defensive halting guard - not a real branch of behaviour */
    }
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
}

/* Boundary predicate: empty. const pointer, one relational decision. */
bcn_bool rb_is_empty(const ring_buffer *rb)
{
    if (rb == 0) {
        return BCN_TRUE;
    }
    return (rb->count == 0u) ? BCN_TRUE : BCN_FALSE;
}

/* Boundary predicate: full. */
bcn_bool rb_is_full(const ring_buffer *rb)
{
    if (rb == 0) {
        return BCN_FALSE;
    }
    return (rb->count >= RB_CAPACITY) ? BCN_TRUE : BCN_FALSE;
}

/* Simple accessor. */
bcn_u16 rb_count(const ring_buffer *rb)
{
    if (rb == 0) {
        return 0;
    }
    return rb->count;
}

/* Push one byte. Two error branches (null, full) plus the success path; modular wrap on head. */
bcn_status rb_push(ring_buffer *rb, bcn_u8 value)
{
    if (rb == 0) {
        return BCN_ERR_NULL;
    }
    if (rb->count >= RB_CAPACITY) {
        return BCN_ERR_FULL;
    }
    rb->data[rb->head] = value;
    rb->head = (bcn_u16)((rb->head + 1u) % RB_CAPACITY);
    rb->count = (bcn_u16)(rb->count + 1u);
    return BCN_OK;
}

/* Pop one byte through an out-pointer. Null (of either pointer) and empty branches. */
bcn_status rb_pop(ring_buffer *rb, bcn_u8 *out)
{
    if (rb == 0 || out == 0) {
        return BCN_ERR_NULL;
    }
    if (rb->count == 0u) {
        return BCN_ERR_EMPTY;
    }
    *out = rb->data[rb->tail];
    rb->tail = (bcn_u16)((rb->tail + 1u) % RB_CAPACITY);
    rb->count = (bcn_u16)(rb->count - 1u);
    return BCN_OK;
}

/* Peek without removing. const buffer, out-pointer written. */
bcn_status rb_peek(const ring_buffer *rb, bcn_u8 *out)
{
    if (rb == 0 || out == 0) {
        return BCN_ERR_NULL;
    }
    if (rb->count == 0u) {
        return BCN_ERR_EMPTY;
    }
    *out = rb->data[rb->tail];
    return BCN_OK;
}

/* Drain up to `max` bytes into dst, returning how many moved. A for-loop over a pointer target,
 * calling rb_pop (direct call, depth 2) - exercises call-graph depth and a loop bound. */
bcn_u16 rb_drain(ring_buffer *rb, bcn_u8 *dst, bcn_u16 max)
{
    bcn_u16 moved = 0;
    if (rb == 0 || dst == 0) {
        return 0;
    }
    for (bcn_u16 i = 0; i < max; ++i) {
        bcn_u8 byte = 0;
        if (rb_pop(rb, &byte) != BCN_OK) {
            break;              /* empty: stop early */
        }
        dst[i] = byte;
        moved = (bcn_u16)(moved + 1u);
    }
    return moved;
}
