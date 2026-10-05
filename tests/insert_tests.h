#ifndef RBTREE_INSERT_TESTS_H
#define RBTREE_INSERT_TESTS_H

/* Shared test suite for rb_create/rb_insert, included by both
 * tests/test_rbtree.c (runs everything once) and tests/fuzz.c (adds this
 * suite alongside its own repeated create/destroy stress loop). Keeping
 * one copy avoids ~450 duplicated lines drifting out of sync between the
 * two binaries.
 *
 * The includer must define CHECK(cond) and RUN_TEST(fn) (and the globals
 * they use: g_current_test_ok, g_tests_run, g_tests_passed) before
 * including this header -- both test_rbtree.c and fuzz.c already declare
 * identical versions of these. */

#include <rbtree.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <assert.h>

/* Mutation 2: every shared suite runs once per tree flavour. Tests build
 * trees through g_create; set_tree_mode() picks the flavour for a pass.
 * g_pooled lets the few allocation-counting tests state each mode's
 * contract (pooled nodes come from a slab, not their own rb_malloc). */
static rbtree_t *(*g_create)(rb_value_free_fn) = rb_create;
static int g_pooled = 0;

static void set_tree_mode(int pooled){
    g_pooled = pooled;
    g_create = pooled ? rb_create_pooled : rb_create;
}

/* Heap-copies s; avoids strdup, which -std=c23 strict mode doesn't declare. */
static char *dup_str(const char *s){
    size_t len = strlen(s) + 1;
    char *p = malloc(len);
    if (p) memcpy(p, s, len);
    return p;
}

static int g_free_count = 0;

static void counting_free(void *v){
    g_free_count++;
    free(v);
}

/* Fault-injection malloc wrapper, active via -Wl,--wrap=malloc (Makefile).
 * Every malloc() call in this TU and in rbtree.c is rewritten by the linker
 * to call __wrap_malloc instead; __real_malloc is the linker-synthesized
 * alias for the real allocator. Lets us force a specific malloc call to
 * fail without actually exhausting memory, to test rb_insert's "tree
 * unchanged on OOM" contract. Must have external linkage: the calls being
 * redirected originate in rbtree.c, a different translation unit. */
extern void *__real_malloc(size_t size);

static long g_malloc_fail_after = -1; /* -1 = disabled; N = let N succeed, then fail the next */

void *__wrap_malloc(size_t size){
    if (g_malloc_fail_after == 0) {
        g_malloc_fail_after = -1; /* self-disarm so later mallocs are unaffected */
        return NULL;
    }
    if (g_malloc_fail_after > 0) g_malloc_fail_after--;
    return __real_malloc(size);
}

struct collect_ctx {
    const char **keys;
    void **values;
    size_t count;
    size_t cap;
};

static void collect_cb(const char *key, void *value, void *ctx_){
    struct collect_ctx *ctx = ctx_;
    if (ctx->count < ctx->cap) {
        ctx->keys[ctx->count] = key;
        if (ctx->values) ctx->values[ctx->count] = value;
    }
    ctx->count++;
}

/* rb_validate() only checks red-black color/height invariants -- it does not
 * check that the tree is actually a correctly ordered BST. A insert that
 * puts a key in the wrong slot but happens to keep colors/heights balanced
 * would still pass rb_validate(). Walking rb_foreach's in-order output and
 * requiring strict strcmp ordering (with no duplicates) is the only check
 * here that would catch that class of bug. */
static void assert_inorder_sorted_unique(const rbtree_t *tree, size_t expected_count){
    enum { MAX_COLLECT = 4096 };
    static const char *out_keys[MAX_COLLECT];
    struct collect_ctx ctx = { out_keys, NULL, 0, MAX_COLLECT };

    rb_foreach(tree, collect_cb, &ctx);

    CHECK(ctx.count == expected_count);
    size_t limit = ctx.count < MAX_COLLECT ? ctx.count : MAX_COLLECT;
    for (size_t i = 1; i < limit; i++) {
        CHECK(strcmp(out_keys[i - 1], out_keys[i]) < 0);
    }
}

/*  CREATE TESTS */
static void test_create_basic(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;
    assert(rb_size(tree) == 0);
    assert(rb_find(tree, "nonexistent") == NULL);
    assert(rb_validate(tree) == 0);

    rb_destroy(tree);
}

static void test_create_with_value_free(void){
    rbtree_t *tree = g_create(free);
    CHECK(tree != NULL);
    if (!tree) return;

    rb_destroy(tree);
}

/* INSERT TESTS */

static void test_insert_single_key(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    CHECK(rb_insert(tree, "a", (void *)"apple") == 0);
    CHECK(rb_size(tree) == 1);
    CHECK(strcmp((const char *)rb_find(tree, "a"), "apple") == 0);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

static void test_insert_returns_zero_on_success(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    CHECK(rb_insert(tree, "x", NULL) == 0);
    CHECK(rb_insert(tree, "y", NULL) == 0);
    CHECK(rb_insert(tree, "z", NULL) == 0);

    rb_destroy(tree);
}

static void test_insert_multiple_unique_keys(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *keys[] = {"d", "b", "f", "a", "c", "e", "g"};
    size_t n = sizeof(keys) / sizeof(keys[0]);

    for (size_t i = 0; i < n; i++) {
        CHECK(rb_insert(tree, keys[i], (void *)keys[i]) == 0);
    }

    CHECK(rb_size(tree) == n);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_find(tree, keys[i]) == (void *)keys[i]);
    }
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, n);

    rb_destroy(tree);
}

static void test_insert_duplicate_key_overwrites_value(void){
    rbtree_t *tree = g_create(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    g_free_count = 0;
    char *first = dup_str("first");
    char *second = dup_str("second");
    CHECK(first != NULL && second != NULL);

    CHECK(rb_insert(tree, "k", first) == 0);
    CHECK(rb_size(tree) == 1);
    CHECK(g_free_count == 0);

    CHECK(rb_insert(tree, "k", second) == 0);
    CHECK(rb_size(tree) == 1);
    CHECK(g_free_count == 1);
    CHECK(strcmp((const char *)rb_find(tree, "k"), "second") == 0);

    rb_destroy(tree);
}

static void test_insert_ascending_sequence_stays_balanced(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    char key[16];
    /* invariant: tree stays valid after every insert, not just at the end */
    for (int i = 0; i < 26; i++) {
        snprintf(key, sizeof key, "%02d", i);
        CHECK(rb_insert(tree, key, NULL) == 0);
        CHECK(rb_validate(tree) == 0);
    }
    CHECK(rb_size(tree) == 26);
    assert_inorder_sorted_unique(tree, 26);

    rb_destroy(tree);
}

static void test_insert_descending_sequence_stays_balanced(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    char key[16];
    /* invariant: tree stays valid after every insert, not just at the end */
    for (int i = 25; i >= 0; i--) {
        snprintf(key, sizeof key, "%02d", i);
        CHECK(rb_insert(tree, key, NULL) == 0);
        CHECK(rb_validate(tree) == 0);
    }
    CHECK(rb_size(tree) == 26);
    assert_inorder_sorted_unique(tree, 26);

    rb_destroy(tree);
}

static void test_insert_zigzag_triggers_lr_rl_cases(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (tree) {
        /* e,c,d: c is e's red left child; d lands as c's right child,
         * forcing a left-then-right (LR) rotation at fixup. */
        const char *lr[] = {"e", "c", "d"};
        for (size_t i = 0; i < 3; i++) {
            CHECK(rb_insert(tree, lr[i], NULL) == 0);
            CHECK(rb_validate(tree) == 0);
        }
        assert_inorder_sorted_unique(tree, 3);
        rb_destroy(tree);
    }

    tree = g_create(NULL);
    CHECK(tree != NULL);
    if (tree) {
        /* c,e,d: e is c's red right child; d lands as e's left child,
         * forcing a right-then-left (RL) rotation at fixup. */
        const char *rl[] = {"c", "e", "d"};
        for (size_t i = 0; i < 3; i++) {
            CHECK(rb_insert(tree, rl[i], NULL) == 0);
            CHECK(rb_validate(tree) == 0);
        }
        assert_inorder_sorted_unique(tree, 3);
        rb_destroy(tree);
    }
}

static void test_insert_large_random_set(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    enum { N = 2000 };
    static char keys[N][12];
    unsigned seed = 12345u;

    for (int i = 0; i < N; i++) {
        snprintf(keys[i], sizeof keys[i], "%08x", i);
    }
    /* Fisher-Yates with a fixed LCG seed: reproducible shuffled insert order */
    for (int i = N - 1; i > 0; i--) {
        seed = seed * 1103515245u + 12345u;
        int j = (int)(seed % (unsigned)(i + 1));
        char tmp[12];
        memcpy(tmp, keys[i], sizeof tmp);
        memcpy(keys[i], keys[j], sizeof tmp);
        memcpy(keys[j], tmp, sizeof tmp);
    }

    for (int i = 0; i < N; i++) {
        CHECK(rb_insert(tree, keys[i], keys[i]) == 0);
    }
    CHECK(rb_size(tree) == (size_t)N);
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, (size_t)N);

    for (int i = 0; i < N; i += 97) {
        char probe[12];
        snprintf(probe, sizeof probe, "%08x", i);
        void *found = rb_find(tree, probe);
        CHECK(found != NULL);
        if (found) CHECK(strcmp((const char *)found, probe) == 0);
    }

    rb_destroy(tree);
}

static void test_insert_repeated_overwrite_chain(void){
    rbtree_t *tree = g_create(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    g_free_count = 0;
    enum { REPEATS = 20 };
    for (int i = 0; i < REPEATS; i++) {
        char buf[24];
        snprintf(buf, sizeof buf, "value-%d", i);
        char *v = dup_str(buf);
        CHECK(v != NULL);
        CHECK(rb_insert(tree, "repeated", v) == 0);
        CHECK(rb_size(tree) == 1);
    }
    CHECK(g_free_count == REPEATS - 1);
    CHECK(strcmp((const char *)rb_find(tree, "repeated"), "value-19") == 0);

    rb_destroy(tree);
}

static void test_insert_boundary_keys(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    CHECK(rb_insert(tree, "", (void *)"empty-key") == 0);
    CHECK(rb_find(tree, "") != NULL);

    enum { LONG_LEN = 4096 };
    char *longkey = malloc(LONG_LEN + 1);
    CHECK(longkey != NULL);
    if (longkey) {
        memset(longkey, 'x', LONG_LEN);
        longkey[LONG_LEN] = '\0';
        CHECK(rb_insert(tree, longkey, (void *)"long-value") == 0);
        CHECK(rb_find(tree, longkey) != NULL);
        free(longkey);
    }

    CHECK(rb_size(tree) == 2);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

static void test_insert_null_value_permitted(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    CHECK(rb_insert(tree, "novalue", NULL) == 0);
    CHECK(rb_size(tree) == 1);
    CHECK(rb_validate(tree) == 0);
    /* rb_find can't distinguish "present with NULL value" from "absent";
     * this only confirms insert succeeds and invariants hold. */

    rb_destroy(tree);
}

/* Differential fuzz: a small key space (64 keys) forces heavy repeat
 * inserts/overwrites -- like a scheduler re-inserting the same (priority,pid)
 * slot as a process's timeslice/state changes. A parallel oracle array
 * tracks the last value written per key; after each op we check rb_validate
 * (balance) and at the end we check every key against the oracle plus
 * in-order sortedness (ordering) -- so both invariant classes are covered. */
static void test_insert_differential_fuzz_against_oracle(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    enum { KEY_SPACE = 64, OPS = 3000 };
    static char keybuf[KEY_SPACE][16];
    static int oracle_value[KEY_SPACE];
    static int oracle_present[KEY_SPACE];
    for (int i = 0; i < KEY_SPACE; i++) {
        snprintf(keybuf[i], sizeof keybuf[i], "%02d", i);
        oracle_present[i] = 0;
    }

    unsigned seed = 424242u;
    for (int op = 0; op < OPS; op++) {
        seed = seed * 1103515245u + 12345u;
        int idx = (int)((seed >> 8) % KEY_SPACE);
        int value = op; /* unique per op, so an overwrite is detectable */

        CHECK(rb_insert(tree, keybuf[idx], (void *)(intptr_t)value) == 0);
        oracle_value[idx] = value;
        oracle_present[idx] = 1;

        CHECK(rb_validate(tree) == 0);
    }

    int expected_count = 0;
    for (int i = 0; i < KEY_SPACE; i++) {
        void *found = rb_find(tree, keybuf[i]);
        if (oracle_present[i]) {
            expected_count++;
            CHECK(found == (void *)(intptr_t)oracle_value[i]);
        } else {
            CHECK(found == NULL);
        }
    }
    CHECK(rb_size(tree) == (size_t)expected_count);
    assert_inorder_sorted_unique(tree, (size_t)expected_count);

    rb_destroy(tree);
}

/* Scheduler-shaped keys: "<priority>-<pid>" so lexical order matches
 * scheduling order (lower priority number first, then pid). Simulates
 * several priority bands filling up with out-of-order process arrival. */
static void test_insert_scheduler_priority_burst(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    enum { PRIORITIES = 5, PIDS_PER_PRIORITY = 40, N = PRIORITIES * PIDS_PER_PRIORITY };
    static char keys[N][32];
    int n = 0;
    for (int p = 0; p < PRIORITIES; p++) {
        for (int pid = 0; pid < PIDS_PER_PRIORITY; pid++) {
            snprintf(keys[n], sizeof keys[n], "%02d-%05d", p, 1000 + pid * 7);
            n++;
        }
    }

    unsigned seed = 99991u;
    /* Fisher-Yates: shuffles arrival order across priority bands */
    for (int i = n - 1; i > 0; i--) {
        seed = seed * 1103515245u + 12345u;
        int j = (int)(seed % (unsigned)(i + 1));
        char tmp[sizeof keys[0]];
        memcpy(tmp, keys[i], sizeof tmp);
        memcpy(keys[i], keys[j], sizeof tmp);
        memcpy(keys[j], tmp, sizeof tmp);
    }

    for (int i = 0; i < n; i++) {
        CHECK(rb_insert(tree, keys[i], keys[i]) == 0);
        CHECK(rb_validate(tree) == 0);
    }

    CHECK(rb_size(tree) == (size_t)n);
    /* in-order traversal must yield priority 0's whole band before priority
     * 1's, etc. -- this is the property a scheduler actually depends on */
    assert_inorder_sorted_unique(tree, (size_t)n);

    rb_destroy(tree);
}

static void test_insert_straight_line_ll_rr_cases(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (tree) {
        /* c,b,a: b is c's red left child; a lands as b's left child too --
         * a straight left-left line, fixed by a single right rotation. */
        const char *ll[] = {"c", "b", "a"};
        for (size_t i = 0; i < 3; i++) {
            CHECK(rb_insert(tree, ll[i], NULL) == 0);
            CHECK(rb_validate(tree) == 0);
        }
        assert_inorder_sorted_unique(tree, 3);
        rb_destroy(tree);
    }

    tree = g_create(NULL);
    CHECK(tree != NULL);
    if (tree) {
        /* a,b,c: b is a's red right child; c lands as b's right child too --
         * a straight right-right line, fixed by a single left rotation. */
        const char *rr[] = {"a", "b", "c"};
        for (size_t i = 0; i < 3; i++) {
            CHECK(rb_insert(tree, rr[i], NULL) == 0);
            CHECK(rb_validate(tree) == 0);
        }
        assert_inorder_sorted_unique(tree, 3);
        rb_destroy(tree);
    }
}

/* d,b,f gives a root with two red children (no violation). Inserting a
 * creates a red-red violation whose uncle (f) is also red -- a pure
 * recolor, no rotation -- and the recolor propagates all the way up to
 * the root, which insert_fixup's final "root must be black" line has to
 * correct back down. */
static void test_insert_red_uncle_recolor_reaches_root(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *keys[] = {"d", "b", "f", "a"};
    for (size_t i = 0; i < 4; i++) {
        CHECK(rb_insert(tree, keys[i], NULL) == 0);
        CHECK(rb_validate(tree) == 0);
    }
    assert_inorder_sorted_unique(tree, 4);

    rb_destroy(tree);
}

static void test_insert_prefix_keys(void){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    /* Keys that are prefixes of one another are a classic strcmp gotcha:
     * "a" < "ab" < "abc" < "abcd" lexicographically purely by length. */
    const char *keys[] = {"abcd", "a", "abc", "ab"};
    size_t n = sizeof(keys) / sizeof(keys[0]);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_insert(tree, keys[i], (void *)keys[i]) == 0);
    }

    CHECK(rb_size(tree) == n);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_find(tree, keys[i]) == (void *)keys[i]);
    }
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, n);

    rb_destroy(tree);
}

/* rb_insert's key-copy malloc is the first allocation on the new-key path;
 * failing it must leave the tree completely untouched. */
static void test_insert_oom_on_key_copy_leaves_tree_unchanged(void){
    rbtree_t *tree = g_create(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    g_free_count = 0;
    char *value = dup_str("payload");
    CHECK(value != NULL);

    g_malloc_fail_after = 0; /* fail the very next malloc: the key copy */
    int rc = rb_insert(tree, "oom-key", value);
    g_malloc_fail_after = -1; /* disarm regardless of outcome */

    CHECK(rc == -1);
    CHECK(rb_size(tree) == 0);
    CHECK(rb_find(tree, "oom-key") == NULL);
    CHECK(rb_validate(tree) == 0);
    CHECK(g_free_count == 0); /* tree never took ownership of value */

    free(value); /* caller still owns it on failure */

    /* wrapper is disarmed now; insert must still work normally afterward */
    CHECK(rb_insert(tree, "oom-key", dup_str("second-try")) == 0);
    CHECK(rb_size(tree) == 1);

    rb_destroy(tree);
}

/* The node struct is the second allocation; failing it must free the
 * already-allocated key copy (no leak) and still leave the tree untouched. */
static void test_insert_oom_on_node_alloc_leaves_tree_unchanged(void){
    rbtree_t *tree = g_create(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    g_free_count = 0;
    char *value = dup_str("payload");
    CHECK(value != NULL);

    g_malloc_fail_after = 1; /* let the key-copy malloc succeed, fail the node malloc */
    int rc = rb_insert(tree, "oom-key", value);
    g_malloc_fail_after = -1;

    if (g_pooled) {
        /* the node comes from a free slot in slab 1, so there is no second
         * malloc to fail: the insert must succeed. A failing node alloc in
         * pooled mode (slab growth) is test_pool_fault_insert_slab_boundary. */
        CHECK(rc == 0);
        CHECK(rb_size(tree) == 1);
        CHECK(rb_find(tree, "oom-key") == value);
        CHECK(rb_validate(tree) == 0);
        rb_destroy(tree); /* tree owns value now */
        return;
    }

    CHECK(rc == -1);
    CHECK(rb_size(tree) == 0);
    CHECK(rb_find(tree, "oom-key") == NULL);
    CHECK(rb_validate(tree) == 0);
    CHECK(g_free_count == 0);

    free(value);

    CHECK(rb_insert(tree, "oom-key", dup_str("second-try")) == 0);
    CHECK(rb_size(tree) == 1);

    rb_destroy(tree);
}

/* Runs the full create+insert suite once, in the same order for every
 * includer. The only thing each binary's main() controls is what else
 * happens around this call (e.g. fuzz.c's own repeated-iteration loop). */
static void run_shared_test_suite(void){
    RUN_TEST(test_create_basic);
    RUN_TEST(test_create_with_value_free);

    RUN_TEST(test_insert_single_key);
    RUN_TEST(test_insert_returns_zero_on_success);
    RUN_TEST(test_insert_multiple_unique_keys);
    RUN_TEST(test_insert_duplicate_key_overwrites_value);
    RUN_TEST(test_insert_ascending_sequence_stays_balanced);
    RUN_TEST(test_insert_descending_sequence_stays_balanced);
    RUN_TEST(test_insert_zigzag_triggers_lr_rl_cases);
    RUN_TEST(test_insert_large_random_set);
    RUN_TEST(test_insert_repeated_overwrite_chain);
    RUN_TEST(test_insert_boundary_keys);
    RUN_TEST(test_insert_null_value_permitted);

    RUN_TEST(test_insert_differential_fuzz_against_oracle);
    RUN_TEST(test_insert_scheduler_priority_burst);

    RUN_TEST(test_insert_straight_line_ll_rr_cases);
    RUN_TEST(test_insert_red_uncle_recolor_reaches_root);
    RUN_TEST(test_insert_prefix_keys);

    RUN_TEST(test_insert_oom_on_key_copy_leaves_tree_unchanged);
    RUN_TEST(test_insert_oom_on_node_alloc_leaves_tree_unchanged);
}

#endif
