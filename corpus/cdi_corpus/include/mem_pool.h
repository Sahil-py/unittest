/* mem_pool.h - a fixed-block memory pool with a free list.
 *
 * Exercises: a static byte-array backing store, a free list threaded through POINTER-TO-POINTER,
 * pointer arithmetic, void* returns, and null-on-exhaustion. The pointer-heavy module.
 */
#ifndef BEACON_MEM_POOL_H
#define BEACON_MEM_POOL_H

#include "beacon_types.h"

#define POOL_BLOCKS     8u
#define POOL_BLOCK_SIZE 32u

typedef struct pool_block {
    struct pool_block *next;                 /* self-referential free-list link */
    bcn_u8             bytes[POOL_BLOCK_SIZE];
} pool_block;

typedef struct {
    pool_block  blocks[POOL_BLOCKS];         /* array of struct */
    pool_block *free_list;                   /* head of the free list */
    bcn_u16     in_use;
    bcn_bool    initialised;
} mem_pool;

void       pool_init(mem_pool *p);
void      *pool_alloc(mem_pool *p);
bcn_status pool_free(mem_pool *p, void *block);
bcn_u16    pool_in_use(const mem_pool *p);
bcn_bool   pool_owns(const mem_pool *p, const void *block);

#endif /* BEACON_MEM_POOL_H */
