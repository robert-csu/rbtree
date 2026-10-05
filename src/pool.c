#include <stddef.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fault_alloc.h>
#include "pool.h"

/*  Slab allocator: 4096-byte slabs carved into fixed-size slots.
    Every slab is one rb_malloc block, with its header in-band at the front:

        [ struct slab (8 B) | slot 0 | slot 1 | ... | slot per_slab-1 | slack ]

    - Slots are 8-byte aligned (alignment fixed at 8).
    - Freed slots form a LIFO free list; the next pointer lives in the first
      bytes of the dead slot, so no side table is needed.
    - New slabs are carved lazily: only the newest slab has uncarved slots. */

enum {
    SLAB_SIZE  = 4096,
    POOL_ALIGN = 8,
    POISON     = 0xDD, /* written over freed slots in debug builds */
};

/* In-band slab header. Its only job is chaining every slab so
   pool_destroy can rb_free them all. */
struct slab {
    struct slab *next;
};

/* A dead slot, viewed as a free-list link. */
struct free_obj {
    struct free_obj *next;
};

struct rb_pool {
    size_t slot_size;           /* obj_size rounded up to POOL_ALIGN, >= sizeof(void *) */
    size_t per_slab;            /* slots per slab */

    struct slab *slabs;         /* every slab, newest first */
    size_t nslabs;
    size_t live;                /* slots handed out and not yet freed */

    struct free_obj *free_head; /* LIFO stack of freed slots */

    unsigned char *carve_ptr;   /* next uncarved slot in the newest slab */
    size_t carve_left;          /* uncarved slots left in the newest slab */
};

/*  Create an empty pool. No slab yet: the first pool_alloc grows one. */
rb_pool_t *pool_create(size_t obj_size){
    if (obj_size > SLAB_SIZE - sizeof(struct slab)) return NULL;
    rb_pool_t *pool = rb_malloc(sizeof(*pool));
    if (!pool) return NULL;
    size_t size = obj_size > sizeof(void *) ? obj_size : sizeof(void *);
    pool->slot_size = (size + POOL_ALIGN - 1) & ~(size_t)(POOL_ALIGN - 1);
    pool->per_slab = (SLAB_SIZE - sizeof(struct slab)) / pool->slot_size;
    pool->slabs = NULL;
    pool->nslabs = 0;
    pool->live = 0;
    pool->free_head = NULL;
    pool->carve_ptr = NULL;
    pool->carve_left = 0;
    return pool;
}

static struct slab *create_new_slab_to_alloc(rb_pool_t *pool){
    struct slab *new_slab = rb_malloc(SLAB_SIZE);
    if (!new_slab) return NULL;
    new_slab->next = pool -> slabs;
    pool-> slabs = new_slab;
    pool ->nslabs++;
    pool->carve_ptr = (unsigned char *)new_slab + sizeof(struct slab);
    pool->carve_left = pool->per_slab;
    return new_slab;
}

#ifndef NDEBUG
static void poison_check(struct free_obj *obj, size_t slot_size){
    uint8_t *byte_ptr = (uint8_t *)obj;
    for (size_t i = sizeof(void *); i < slot_size; i++) {
        if (byte_ptr[i] != POISON) {
            abort();
        }
    }
}
#endif

/*  Pop the free list, else carve from the newest slab, else grow a slab.
    Returns NULL (pool unchanged) if growing fails. */
void *pool_alloc(rb_pool_t *pool){
    if(pool->free_head != NULL){
        struct free_obj *obj = pool->free_head;
        #ifndef NDEBUG
        poison_check(obj, pool->slot_size);
        #endif
        pool->free_head = obj->next;
        pool->live++;
        return obj;
    }
    if(pool->carve_left == 0){
        if(!create_new_slab_to_alloc(pool)) return NULL;
    }
    void *obj = pool->carve_ptr;
    pool->carve_ptr += pool->slot_size;
    pool->carve_left--;
    pool->live++;
    return obj;
}

/*  Poison the slot (debug), then push it on the free list. */
void pool_free(rb_pool_t *pool, void *obj){
    #ifndef NDEBUG
    uint8_t *byte_ptr = (uint8_t *)obj;
    for (size_t i = sizeof(void *); i < pool->slot_size; i++) {
        byte_ptr[i] = POISON;
    }
    #endif
    struct free_obj *free_obj = (struct free_obj *)obj;
    free_obj->next = pool->free_head;
    pool->free_head = free_obj;
    pool->live--;
}

/*  free_objs is derived: nslabs * per_slab - live. */
void pool_stats(const rb_pool_t *pool, size_t *slabs, size_t *live, size_t *free_objs){
    *slabs = pool->nslabs;
    *live = pool->live;
    *free_objs = pool->nslabs * pool->per_slab - pool->live;
}

/*  rb_free every slab (save next before freeing), then the pool. NULL-safe. */
void pool_destroy(rb_pool_t *pool){
    if(!pool) return;
    /* invariant: pool->slabs and every slab after it are still allocated */
    while(pool->slabs) {
        struct slab *slab = pool->slabs;
        pool->slabs = slab->next;
        rb_free(slab);
    }
    rb_free(pool);
}
