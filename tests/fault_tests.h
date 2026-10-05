#ifndef RBTREE_FAULT_TESTS_H
#define RBTREE_FAULT_TESTS_H

/* Mutation 1 fault-injection suite, included by both tests/test_rbtree.c and
 * tests/fuzz.c -- same one-copy rationale as insert_tests.h.
 *
 * The includer must define CHECK(cond) and RUN_TEST(fn) (and the globals
 * they use) before including this header. Reuses dup_str/counting_free/
 * collect_cb/g_free_count from insert_tests.h. */

#include <rbtree.h>
#include <stdio.h>
#include <string.h>

#include "insert_tests.h"
#include "fault_alloc.h"

/*  SNAPSHOT HELPERS
 * Records everything a caller can observe about a tree (keys, value
 * pointers, size, validity) so a failed operation can be checked for
 * "everything as it was". Keys are copied, not pointed at, so a key the
 * tree wrongly freed can't make the comparison pass by accident. */

enum { SNAP_MAX = 128, SNAP_KEYLEN = 32 };

struct tree_snapshot {
    char keys[SNAP_MAX][SNAP_KEYLEN];
    void *values[SNAP_MAX];
    size_t count;
    size_t size;
    int valid;
};

static void take_snapshot(const rbtree_t *tree, struct tree_snapshot *snap){
    static const char *keys[SNAP_MAX];
    struct collect_ctx ctx = { keys, snap->values, 0, SNAP_MAX };

    rb_foreach(tree, collect_cb, &ctx);

    snap->count = ctx.count;
    snap->size = rb_size(tree);
    snap->valid = rb_validate(tree);
    size_t limit = ctx.count < SNAP_MAX ? ctx.count : SNAP_MAX;
    for (size_t i = 0; i < limit; i++) {
        snprintf(snap->keys[i], SNAP_KEYLEN, "%s", keys[i]);
    }
}

static void assert_matches_snapshot(const rbtree_t *tree, const struct tree_snapshot *snap){
    static struct tree_snapshot now;
    take_snapshot(tree, &now);

    CHECK(now.size == snap->size);
    CHECK(now.valid == 0);
    CHECK(now.count == snap->count);
    size_t limit = now.count < snap->count ? now.count : snap->count;
    for (size_t i = 0; i < limit && i < SNAP_MAX; i++) {
        CHECK(strcmp(now.keys[i], snap->keys[i]) == 0);
        CHECK(now.values[i] == snap->values[i]); /* same pointer: nothing freed or swapped */
        CHECK(rb_find(tree, snap->keys[i]) == snap->values[i]);
    }
}

/* Builds a counting_free tree of n keys "k00".."k(n-1)", each with its own
 * heap value. Runs with the injector disarmed. */
static rbtree_t *build_fault_tree(int n){
    rbtree_t *tree = g_create(counting_free);
    if (!tree) return NULL;

    char key[SNAP_KEYLEN];
    for (int i = 0; i < n; i++) {
        snprintf(key, sizeof key, "k%02d", i);
        char *value = dup_str(key);
        CHECK(value != NULL);
        CHECK(rb_insert(tree, key, value) == 0);
    }
    return tree;
}

/*  FAULT TESTS */

/* rb_insert of a new key must route its allocations through rb_malloc, or
 * the injector can't reach them. Malloc mode: key copy + node = 2. Pooled
 * mode: key copy only = 1, since the node comes from a free slab slot. */
static void test_fault_counter_sees_tree_allocations(void){
    rbtree_t *tree = build_fault_tree(5);
    CHECK(tree != NULL);
    if (!tree) return;

    long before = fault_alloc_total();
    CHECK(rb_insert(tree, "new", NULL) == 0);
    CHECK(fault_alloc_total() - before == (g_pooled ? 1 : 2));

    rb_destroy(tree);
}

/* Fail allocation 1, then 2, ... of a new-key insert until one succeeds.
 * Every failure must leave the tree exactly as it was and leave the value
 * with the caller; n == 2 is the partial-success case (node or key copy
 * already acquired), which ASan/valgrind check was given back. */
static void test_fault_sweep_insert_new_key(void){
    rbtree_t *tree = build_fault_tree(20);
    CHECK(tree != NULL);
    if (!tree) return;

    static struct tree_snapshot snap;
    take_snapshot(tree, &snap);
    char *value = dup_str("payload");
    CHECK(value != NULL);
    g_free_count = 0;

    int n;
    /* invariant: every n before this one failed cleanly */
    for (n = 1; n < 100; n++) {
        fault_alloc_arm(n);
        int rc = rb_insert(tree, "zz-new", value);
        fault_alloc_disarm();

        if (rc == 0) break;

        CHECK(rc == -1);
        assert_matches_snapshot(tree, &snap);
        CHECK(rb_find(tree, "zz-new") == NULL);
        CHECK(g_free_count == 0); /* tree did not free the caller's value */
    }

    /* malloc mode: failed at 1 (key) and 2 (node), succeeded at 3.
     * pooled mode: failed at 1 (key), succeeded at 2 -- 20 keys + nil +
     * tree struct fit in slab 1, so the node needs no rb_malloc. */
    CHECK(n == (g_pooled ? 2 : 3));
    CHECK(rb_size(tree) == snap.size + 1);
    CHECK(rb_find(tree, "zz-new") == value);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree); /* tree owns value now */
}

/* Overwriting an existing key swaps the value in place: no allocation, so
 * an armed fault must not be able to make it fail. */
static void test_fault_sweep_overwrite_needs_no_alloc(void){
    rbtree_t *tree = build_fault_tree(20);
    CHECK(tree != NULL);
    if (!tree) return;

    size_t old_size = rb_size(tree);
    char *value = dup_str("replacement");
    CHECK(value != NULL);
    g_free_count = 0;

    long before = fault_alloc_total();
    fault_alloc_arm(1);
    CHECK(rb_insert(tree, "k05", value) == 0);
    fault_alloc_disarm();

    CHECK(fault_alloc_total() == before);
    CHECK(g_free_count == 1); /* old value freed */
    CHECK(rb_find(tree, "k05") == value);
    CHECK(rb_size(tree) == old_size);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

/* rb_delete can only report 0 or -1 (absent), so it must never allocate. */
static void test_fault_sweep_delete_needs_no_alloc(void){
    rbtree_t *tree = build_fault_tree(20);
    CHECK(tree != NULL);
    if (!tree) return;

    long before = fault_alloc_total();
    fault_alloc_arm(1);
    CHECK(rb_delete(tree, "k07") == 0);
    fault_alloc_disarm();

    CHECK(fault_alloc_total() == before);
    CHECK(rb_find(tree, "k07") == NULL);
    CHECK(rb_size(tree) == 19);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

/* Both create paths make two allocations -- malloc mode: nil sentinel +
 * tree struct; pooled mode: pool struct + first slab (nil and the tree
 * struct live in it). Every failure must return NULL without leaking. */
static void test_fault_create_sweep(void){
    rbtree_t *tree = NULL;
    int n;
    /* invariant: every n before this one returned NULL */
    for (n = 1; n < 100; n++) {
        fault_alloc_arm(n);
        tree = g_create(NULL);
        fault_alloc_disarm();

        if (tree) break;
    }

    CHECK(n == 3); /* failed at 1 and 2, succeeded at 3 */
    CHECK(tree != NULL);
    if (!tree) return;
    CHECK(rb_size(tree) == 0);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

/* Runs the full fault suite once, in the same order for every includer. */
static void run_shared_fault_suite(void){
    RUN_TEST(test_fault_counter_sees_tree_allocations);
    RUN_TEST(test_fault_sweep_insert_new_key);
    RUN_TEST(test_fault_sweep_overwrite_needs_no_alloc);
    RUN_TEST(test_fault_sweep_delete_needs_no_alloc);
    RUN_TEST(test_fault_create_sweep);
}

#endif
