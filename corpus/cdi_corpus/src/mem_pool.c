#include "mem_pool.h"

/* Thread every block onto the free list. A loop over the array, linking `next` pointers. */
void pool_init(mem_pool *p)
{
    if (p == 0) {
        return;
    }
    p->free_list = 0;
    p->in_use = 0;
    for (bcn_u16 i = 0; i < POOL_BLOCKS; ++i) {
        p->blocks[i].next = p->free_list;   /* push onto free list */
        p->free_list = &p->blocks[i];
    }
    p->initialised = BCN_TRUE;
}

/* Pop a block off the free list, or null when exhausted. Returns void*. */
void *pool_alloc(mem_pool *p)
{
    if (p == 0 || p->initialised == BCN_FALSE) {
        return 0;
    }
    if (p->free_list == 0) {
        return 0;                           /* exhausted */
    }
    pool_block *block = p->free_list;
    p->free_list = block->next;             /* advance head */
    block->next = 0;
    p->in_use = (bcn_u16)(p->in_use + 1u);
    return block->bytes;                    /* hand back the payload, not the header */
}

/* Return a block to the pool. Recovers the header from the payload pointer via pointer arithmetic,
 * validates ownership, and pushes it back. Two null/ownership guards. */
bcn_status pool_free(mem_pool *p, void *block)
{
    if (p == 0 || block == 0) {
        return BCN_ERR_NULL;
    }
    if (pool_owns(p, block) == BCN_FALSE) {
        return BCN_ERR_RANGE;               /* not one of ours */
    }
    /* payload is `bytes`, which sits after the `next` header field. */
    bcn_u8    *payload = (bcn_u8 *)block;
    pool_block *hdr    = (pool_block *)(payload - offsetof(pool_block, bytes));
    hdr->next = p->free_list;               /* push back */
    p->free_list = hdr;
    if (p->in_use > 0) {
        p->in_use = (bcn_u16)(p->in_use - 1u);
    }
    return BCN_OK;
}

/* Accessor. */
bcn_u16 pool_in_use(const mem_pool *p)
{
    if (p == 0) {
        return 0;
    }
    return p->in_use;
}

/* Whether a payload pointer lies within this pool's backing store. Pointer range comparison. */
bcn_bool pool_owns(const mem_pool *p, const void *block)
{
    if (p == 0 || block == 0) {
        return BCN_FALSE;
    }
    const bcn_u8 *lo = (const bcn_u8 *)&p->blocks[0];
    const bcn_u8 *hi = (const bcn_u8 *)&p->blocks[POOL_BLOCKS];
    const bcn_u8 *at = (const bcn_u8 *)block;
    return (at >= lo && at < hi) ? BCN_TRUE : BCN_FALSE;
}
