#ifndef POOL_TESTS_H
#define POOL_TESTS_H

/* Mutation 2 slab-pool suite, included by both tests/test_rbtree.c and
 * tests/fuzz.c -- same one-copy rationale as insert_tests.h.
 *
 * The includer must define CHECK(cond) and RUN_TEST(fn) (and the globals
 * they use) before including this header. */

#include <rbtree.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "pool.h"
#include "fault_alloc.h"
#include "fault_tests.h"

/* Object size for the pool-level tests: same as struct node (48 B), which
 * the tests can't see because it is private to rbtree.c. */
enum { OBJ = 48 };

/*  HELPERS */

/* Reads pool_stats and CHECKs live + free_objs == slabs * per. */
static void get_stats(const rb_pool_t *pool, size_t per,
                      size_t *slabs, size_t *live, size_t *free_objs){
    pool_stats(pool, slabs, live, free_objs);
    CHECK(*live + *free_objs == *slabs * per);
}

/* Learns objs_per_slab from a throwaway pool: after one alloc there is
 * exactly one slab, so live + free_objs is one slab's capacity. */
static size_t objs_per_slab(void){
    size_t slabs, live, free_objs;
    rb_pool_t *pool = pool_create(OBJ);
    if (!pool) return 0;
    pool_alloc(pool);
    pool_stats(pool, &slabs, &live, &free_objs);
    pool_destroy(pool);
    return live + free_objs;
}

/*  POOL TESTS */

/* Fresh pool has no slabs; first alloc carves slab 1. */
static void test_pool_first_slab(void){
    size_t per = objs_per_slab();
    size_t slabs, live, free_objs;
    rb_pool_t *pool = pool_create(OBJ);
    CHECK(pool != NULL);
    if (!pool) return;

    get_stats(pool, per, &slabs, &live, &free_objs);
    CHECK(slabs == 0);
    CHECK(live == 0);
    CHECK(free_objs == 0);

    void *ptr = pool_alloc(pool);
    CHECK(ptr != NULL);
    get_stats(pool, per, &slabs, &live, &free_objs);
    CHECK(slabs == 1);
    CHECK(live == 1);
    CHECK(free_objs == per - 1);

    pool_free(pool, ptr);
    get_stats(pool, per, &slabs, &live, &free_objs);
    CHECK(slabs == 1);
    CHECK(live == 0);
    CHECK(free_objs == per);

    pool_destroy(pool);
}

/* Every pointer is 8-aligned, across more than one slab. */
static void test_pool_alignment(void){
    enum { N = 200 }; /* > 2 slabs of 48-byte objects */
    void *ptrs[N];
    rb_pool_t *pool = pool_create(OBJ);
    CHECK(pool != NULL);
    if (!pool) return;

    /* invariant: ptrs[0..i) are live and 8-aligned */
    for (int i = 0; i < N; i++) {
        ptrs[i] = pool_alloc(pool);
        CHECK(ptrs[i] != NULL);
        CHECK((uintptr_t)ptrs[i] % 8 == 0);
    }
    for (int i = 0; i < N; i++) pool_free(pool, ptrs[i]);
    pool_destroy(pool);
}

/* Last freed slot is the first one handed back. */
static void test_pool_lifo_reuse(void){
    rb_pool_t *pool = pool_create(OBJ);
    CHECK(pool != NULL);
    if (!pool) return;
    void *ptr1 = pool_alloc(pool);
    CHECK(ptr1 != NULL);
    void *ptr2 = pool_alloc(pool);
    CHECK(ptr2 != NULL);
    pool_free(pool, ptr1);
    pool_free(pool, ptr2);
    void *ptr3 = pool_alloc(pool);
    CHECK(ptr3 == ptr2);
    void *ptr4 = pool_alloc(pool);
    CHECK(ptr4 == ptr1);
    pool_free(pool, ptr3);
    pool_free(pool, ptr4);
    pool_destroy(pool);
}

/* Random alloc/free; invariant, live count, slab growth, and tags
 * checked after every op. */
static void test_pool_stress_invariant(void){
    enum alloc_free { ALLOC, FREE };
    enum { STRESS_MAX = 512, STRESS_OPS = 100000 };
    static unsigned char *ptrs[STRESS_MAX];
    static unsigned char tags[STRESS_MAX];
    size_t per = objs_per_slab();
    size_t n = 0;
    size_t slabs, live, free_objs;
    rb_pool_t *pool = pool_create(OBJ);
    CHECK(pool != NULL);
    if (!pool) return;

    srand(370); /* fixed seed: a failure reproduces every run */
    /* invariant: ptrs[0..n) are exactly the live objects, and every byte
     * of ptrs[k] still holds tags[k] */
    for (int i = 0; i < STRESS_OPS; i++) {
        enum alloc_free choice = (rand() % 2 == 0) ? ALLOC : FREE;
        if (n == 0) choice = ALLOC;
        if (n == STRESS_MAX) choice = FREE;

        if (choice == ALLOC) {
            size_t old_slabs, old_free;
            get_stats(pool, per, &old_slabs, &live, &old_free);
            unsigned char *ptr = pool_alloc(pool);
            CHECK(ptr != NULL);
            if (!ptr) break;
            tags[n] = (unsigned char)i;
            memset(ptr, tags[n], OBJ);
            ptrs[n++] = ptr;
            get_stats(pool, per, &slabs, &live, &free_objs);
            /* a new slab only when nothing was free */
            CHECK(slabs == (old_free > 0 ? old_slabs : old_slabs + 1));
        } else {
            size_t k = (size_t)rand() % n;
            int intact = 1;
            for (size_t b = 0; b < OBJ; b++) {
                if (ptrs[k][b] != tags[k]) intact = 0;
            }
            CHECK(intact); /* no other alloc overlapped this slot */
            pool_free(pool, ptrs[k]);
            n--;
            ptrs[k] = ptrs[n]; /* swap-remove */
            tags[k] = tags[n];
            get_stats(pool, per, &slabs, &live, &free_objs);
        }
        CHECK(live == n);
    }

    while (n > 0) pool_free(pool, ptrs[--n]);
    get_stats(pool, per, &slabs, &live, &free_objs);
    CHECK(live == 0);
    CHECK(free_objs == slabs * per);
    pool_destroy(pool);
}

#ifndef NDEBUG
/* Freed slot body is 0xDD; a write after free aborts the next alloc. */
static void test_pool_poison(void){
    rb_pool_t *pool = pool_create(OBJ);
    CHECK(pool != NULL);
    if (!pool) return;
    void *ptr = pool_alloc(pool);
    CHECK(ptr != NULL);
    pool_free(pool, ptr);
    /* bytes [0, sizeof(void *)) hold the free-list next pointer */
    const uint8_t *byte_ptr = (const uint8_t *)ptr;
    for (size_t i = sizeof(void *); i < OBJ; i++) {
        CHECK(byte_ptr[i] == 0xDD);
    }
    void *ptr2 = pool_alloc(pool);
    CHECK(ptr2 == ptr);
    pool_free(pool, ptr2);
    pool_destroy(pool);
}
#endif

/*  FAULT TESTS */

/* Failed slab growth returns NULL and leaves stats unchanged. */
static void test_pool_fault_grow(void){
    size_t per = objs_per_slab();
    size_t slabs, live, free_objs;
    rb_pool_t *pool = pool_create(OBJ);
    CHECK(pool != NULL);
    if (!pool) return;

    /* first slab fails */
    fault_alloc_arm(1);
    void *ptr = pool_alloc(pool);
    fault_alloc_disarm();
    CHECK(ptr == NULL);
    get_stats(pool, per, &slabs, &live, &free_objs);
    CHECK(slabs == 0);
    CHECK(live == 0);
    CHECK(free_objs == 0);

    /* fill slab 1; pool_destroy reclaims these, no need to keep them */
    for (size_t i = 0; i < per; i++) CHECK(pool_alloc(pool) != NULL);

    /* second slab fails */
    fault_alloc_arm(1);
    ptr = pool_alloc(pool);
    fault_alloc_disarm();
    CHECK(ptr == NULL);
    get_stats(pool, per, &slabs, &live, &free_objs);
    CHECK(slabs == 1);
    CHECK(live == per);
    CHECK(free_objs == 0);

    /* pool still works after the failures */
    ptr = pool_alloc(pool);
    CHECK(ptr != NULL);
    get_stats(pool, per, &slabs, &live, &free_objs);
    CHECK(slabs == 2);
    CHECK(live == per + 1);

    pool_destroy(pool);
}

/* Arming each allocation of rb_create_pooled returns NULL, no leaks;
 * then failed inserts leave the pooled tree unchanged. */
static void test_pool_fault_create_pooled(void){
    rbtree_t *tree = NULL;
    int n;
    /* invariant: every n before this one returned NULL */
    for (n = 1; n < 100; n++) {
        fault_alloc_arm(n);
        tree = rb_create_pooled(NULL);
        fault_alloc_disarm();

        if (tree) break;
    }

    CHECK(n == 3); /* pool struct, first slab (nil + tree struct live in it) */
    CHECK(tree != NULL);
    if (!tree) return;
    CHECK(rb_size(tree) == 0);
    CHECK(rb_validate(tree) == 0);

    CHECK(rb_insert(tree, "k05", NULL) == 0);
    const char *keys[] = { "k10", "k15", "k20" };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        fault_alloc_arm(1);
        CHECK(rb_insert(tree, keys[i], NULL) == -1);
        fault_alloc_disarm();
    }
    CHECK(rb_size(tree) == 1);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

/* Insert that needs a new slab fails cleanly (tree unchanged). */
static void test_pool_fault_insert_slab_boundary(void){
    static struct tree_snapshot snap;
    char key[SNAP_KEYLEN];
    long before;
    rbtree_t *tree = rb_create_pooled(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    /* Find slab 1's boundary by probing instead of hard-coding the slot
     * count (sizeof(struct node) is private to rbtree.c and changes).
     * Each insert runs with allocation #2 armed: a key that fits in slab 1
     * makes only the entry allocation (#1), so the fault never fires; the
     * first key that needs a new slab hits it (#2) and returns -1.
     * invariant: k000..k(i-1) are in the tree, each cost exactly 1 alloc */
    char *value = NULL;
    int i;
    for (i = 0; i < SNAP_MAX; i++) {
        snprintf(key, sizeof key, "k%03d", i);
        value = dup_str(key);
        CHECK(value != NULL);
        before = fault_alloc_total();
        fault_alloc_arm(2);
        int rc = rb_insert(tree, key, value);
        fault_alloc_disarm();
        if (rc == -1) break; /* slab 1 is full: key needs entry + new slab */
        CHECK(fault_alloc_total() - before == 1);
    }
    CHECK(i > 0 && i < SNAP_MAX); /* boundary found, snapshot holds every key */
    if (i == 0 || i >= SNAP_MAX) {
        rb_destroy(tree);
        return;
    }

    /* the boundary insert must fail cleanly at either allocation */
    take_snapshot(tree, &snap);
    g_free_count = 0;
    /* invariant: every n before this one failed cleanly */
    for (int n = 1; n <= 2; n++) {
        fault_alloc_arm(n);
        CHECK(rb_insert(tree, key, value) == -1);
        fault_alloc_disarm();
        assert_matches_snapshot(tree, &snap);
        CHECK(rb_find(tree, key) == NULL);
        CHECK(g_free_count == 0);
    }

    before = fault_alloc_total();
    CHECK(rb_insert(tree, key, value) == 0);
    CHECK(fault_alloc_total() - before == 2);
    CHECK(rb_size(tree) == (size_t)i + 1);
    CHECK(rb_find(tree, key) == value);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

static void run_pool_suite(void){
    RUN_TEST(test_pool_first_slab);
    RUN_TEST(test_pool_alignment);
    RUN_TEST(test_pool_lifo_reuse);
    RUN_TEST(test_pool_stress_invariant);
#ifndef NDEBUG
    RUN_TEST(test_pool_poison);
#endif
    RUN_TEST(test_pool_fault_grow);
    RUN_TEST(test_pool_fault_create_pooled);
    RUN_TEST(test_pool_fault_insert_slab_boundary);
}

#endif
