#ifndef RBTREE_DELETE_TESTS_H
#define RBTREE_DELETE_TESTS_H

/* Shared delete-test suite, included by both tests/test_rbtree.c and
 * tests/fuzz.c -- same one-copy rationale as insert_tests.h.
 *
 * The includer must define CHECK(cond) and RUN_TEST(fn) (and the globals
 * they use) before including this header, exactly like insert_tests.h.
 * This header pulls in insert_tests.h itself (safe/idempotent via its own
 * include guard) to reuse dup_str/counting_free/collect_cb/
 * assert_inorder_sorted_unique/g_free_count rather than redefining them. */

#include <rbtree.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "insert_tests.h"

/*  EMPTY / ABSENT-KEY TESTS */

static void test_delete_from_empty_tree_returns_error(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    CHECK(rb_delete(tree, "nonexistent") == -1);
    CHECK(rb_size(tree) == 0);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

static void test_delete_absent_key_leaves_tree_unchanged(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *keys[] = {"d", "b", "f", "a", "c"};
    size_t n = sizeof(keys) / sizeof(keys[0]);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_insert(tree, keys[i], (void *)keys[i]) == 0);
    }

    CHECK(rb_delete(tree, "zzz-not-present") == -1);
    CHECK(rb_size(tree) == n);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_find(tree, keys[i]) == (void *)keys[i]);
    }
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

static void test_delete_absent_key_does_not_call_value_free(void){
    rbtree_t *tree = rb_create(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    g_free_count = 0;
    char *value = dup_str("kept");
    CHECK(value != NULL);
    CHECK(rb_insert(tree, "present", value) == 0);

    CHECK(rb_delete(tree, "absent") == -1);
    CHECK(g_free_count == 0);
    CHECK(rb_size(tree) == 1);
    CHECK(strcmp((const char *)rb_find(tree, "present"), "kept") == 0);

    rb_destroy(tree);
}

/*  STRUCTURAL SHAPE TESTS */

static void test_delete_only_node_empties_tree(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    CHECK(rb_insert(tree, "solo", NULL) == 0);
    CHECK(rb_delete(tree, "solo") == 0);

    CHECK(rb_size(tree) == 0);
    CHECK(rb_find(tree, "solo") == NULL);
    CHECK(rb_validate(tree) == 0);

    /* tree must still be usable afterward */
    CHECK(rb_insert(tree, "again", NULL) == 0);
    CHECK(rb_size(tree) == 1);

    rb_destroy(tree);
}

static void test_delete_leaf_node(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    /* d,b,f,a,c,e,g inserted in this order forms a perfectly balanced
     * 7-node tree (root d, black children b/f, red leaves a,c,e,g) --
     * see test_insert_multiple_unique_keys. "a" is a red leaf here. */
    const char *keys[] = {"d", "b", "f", "a", "c", "e", "g"};
    size_t n = sizeof(keys) / sizeof(keys[0]);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_insert(tree, keys[i], (void *)keys[i]) == 0);
    }

    CHECK(rb_delete(tree, "a") == 0);
    CHECK(rb_find(tree, "a") == NULL);
    CHECK(rb_size(tree) == n - 1);
    CHECK(rb_validate(tree) == 0);

    const char *remaining[] = {"b", "c", "d", "e", "f", "g"};
    for (size_t i = 0; i < 6; i++) {
        CHECK(rb_find(tree, remaining[i]) == (void *)remaining[i]);
    }
    assert_inorder_sorted_unique(tree, 6);

    rb_destroy(tree);
}

static void test_delete_node_with_one_child(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (tree) {
        /* b,a: root b(black) with a single red left child a.
         * Deleting the root leaves a as the new (black) root. */
        CHECK(rb_insert(tree, "b", NULL) == 0);
        CHECK(rb_insert(tree, "a", NULL) == 0);

        CHECK(rb_delete(tree, "b") == 0);
        CHECK(rb_find(tree, "b") == NULL);
        CHECK(rb_size(tree) == 1);
        CHECK(rb_validate(tree) == 0);
        assert_inorder_sorted_unique(tree, 1);

        rb_destroy(tree);
    }

    tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (tree) {
        /* a,b: root a(black) with a single red right child b.
         * Deleting the root leaves b as the new (black) root. */
        CHECK(rb_insert(tree, "a", NULL) == 0);
        CHECK(rb_insert(tree, "b", NULL) == 0);

        CHECK(rb_delete(tree, "a") == 0);
        CHECK(rb_find(tree, "a") == NULL);
        CHECK(rb_size(tree) == 1);
        CHECK(rb_validate(tree) == 0);
        assert_inorder_sorted_unique(tree, 1);

        rb_destroy(tree);
    }
}

/* Deleting the root of the 7-node balanced tree forces the "successor is
 * not the deleted node's direct right child" splice path: d's right
 * subtree is f(black)[e(red)/g(red)], so the in-order successor of d is
 * e, two levels down inside that subtree, not f itself. */
static void test_delete_node_with_two_children_uses_inorder_successor(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *keys[] = {"d", "b", "f", "a", "c", "e", "g"};
    size_t n = sizeof(keys) / sizeof(keys[0]);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_insert(tree, keys[i], (void *)keys[i]) == 0);
    }

    CHECK(rb_delete(tree, "d") == 0);
    CHECK(rb_find(tree, "d") == NULL);
    CHECK(rb_size(tree) == n - 1);
    CHECK(rb_validate(tree) == 0);

    const char *remaining[] = {"a", "b", "c", "e", "f", "g"};
    for (size_t i = 0; i < 6; i++) {
        CHECK(rb_find(tree, remaining[i]) == (void *)remaining[i]);
    }
    assert_inorder_sorted_unique(tree, 6);

    rb_destroy(tree);
}

/*  OWNERSHIP TESTS */

static void test_delete_frees_value_via_value_free(void){
    rbtree_t *tree = rb_create(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    g_free_count = 0;
    char *value = dup_str("payload");
    CHECK(value != NULL);
    CHECK(rb_insert(tree, "k", value) == 0);

    CHECK(rb_delete(tree, "k") == 0);
    CHECK(g_free_count == 1);
    CHECK(rb_find(tree, "k") == NULL);
    CHECK(rb_size(tree) == 0);

    rb_destroy(tree);
}

/*  CASE-BY-CASE FIXUP TESTS
 * Each of these constructs a small tree via insert() (whose fixup behavior
 * is already covered/verified by insert_tests.h) into a specific, hand-
 * traced shape, then deletes one key to exercise one CLRS delete-fixup
 * case (see NOTES.md's deletion section). rb_validate() catches any
 * red-black invariant violation regardless of whether the fixup
 * implementation matches the exact case breakdown assumed here. */

/* b,a,c: root b(black) with two red leaf children. Deleting "a" removes a
 * red node directly -- RB-DELETE-FIXUP never runs at all. */
static void test_delete_case0_red_node_no_fixup_needed(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    CHECK(rb_insert(tree, "b", NULL) == 0);
    CHECK(rb_insert(tree, "a", NULL) == 0);
    CHECK(rb_insert(tree, "c", NULL) == 0);

    CHECK(rb_delete(tree, "a") == 0);
    CHECK(rb_find(tree, "a") == NULL);
    CHECK(rb_size(tree) == 2);
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, 2);

    rb_destroy(tree);
}

/* b,a,d,c,e,f: root b(black)[a(black) / d(red)[c(black)/e(black)[./f(red)]]].
 * Deleting "a" leaves a double-black at b's left with sibling d, which is
 * RED -- Case 1 (red sibling): rotate/recolor to convert to a black-sibling
 * case before continuing. */
static void test_delete_case1_red_sibling(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *seq[] = {"b", "a", "d", "c", "e", "f"};
    for (size_t i = 0; i < 6; i++) {
        CHECK(rb_insert(tree, seq[i], NULL) == 0);
    }
    CHECK(rb_validate(tree) == 0);

    CHECK(rb_delete(tree, "a") == 0);
    CHECK(rb_find(tree, "a") == NULL);
    CHECK(rb_size(tree) == 5);
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, 5);

    rb_destroy(tree);
}

/* b,a,c,d then delete "d" (red leaf, trivial) leaves
 * b(black)[a(black)/c(black, both children nil)]. Deleting "a" next hits a
 * double-black whose sibling c is BLACK with two black (nil) children --
 * Case 2: recolor the sibling red and push the double-black up to the
 * (root) parent, which absorbs it. */
static void test_delete_case2_black_sibling_black_children(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *seq[] = {"b", "a", "c", "d"};
    for (size_t i = 0; i < 4; i++) {
        CHECK(rb_insert(tree, seq[i], NULL) == 0);
    }
    CHECK(rb_validate(tree) == 0);

    CHECK(rb_delete(tree, "d") == 0);
    CHECK(rb_validate(tree) == 0);

    CHECK(rb_delete(tree, "a") == 0);
    CHECK(rb_find(tree, "a") == NULL);
    CHECK(rb_size(tree) == 2);
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, 2);

    rb_destroy(tree);
}

/* b,a,d,c: root b(black)[a(black)/d(black)[c(red)/nil]]. Deleting "a"
 * leaves a double-black at b's left with sibling d (black); d's near child
 * (c, same side as the double-black) is red but its far child (nil) is
 * black -- Case 3 (recolor+rotate the sibling) falling straight through
 * into Case 4 to finish. */
static void test_delete_case3_then_case4_near_red_far_black(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *seq[] = {"b", "a", "d", "c"};
    for (size_t i = 0; i < 4; i++) {
        CHECK(rb_insert(tree, seq[i], NULL) == 0);
    }
    CHECK(rb_validate(tree) == 0);

    CHECK(rb_delete(tree, "a") == 0);
    CHECK(rb_find(tree, "a") == NULL);
    CHECK(rb_size(tree) == 3);
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, 3);

    rb_destroy(tree);
}

/* b,a,d,c,e: root b(black)[a(black)/d(black)[c(red)/e(red)]]. Deleting "a"
 * leaves a double-black at b's left with sibling d (black) whose far child
 * (e, opposite side from the double-black) is red -- Case 4 fires
 * directly: recolor and a single rotation resolves the double-black. */
static void test_delete_case4_far_red(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    const char *seq[] = {"b", "a", "d", "c", "e"};
    for (size_t i = 0; i < 5; i++) {
        CHECK(rb_insert(tree, seq[i], NULL) == 0);
    }
    CHECK(rb_validate(tree) == 0);

    CHECK(rb_delete(tree, "a") == 0);
    CHECK(rb_find(tree, "a") == NULL);
    CHECK(rb_size(tree) == 4);
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, 4);

    rb_destroy(tree);
}

/*  BULK / SEQUENCE TESTS */

static void test_delete_ascending_sequence_stays_balanced(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    enum { N = 26 };
    char key[16];
    for (int i = 0; i < N; i++) {
        snprintf(key, sizeof key, "%02d", i);
        CHECK(rb_insert(tree, key, NULL) == 0);
    }
    CHECK(rb_validate(tree) == 0);

    /* invariant: tree stays valid after every delete, not just at the end */
    for (int i = 0; i < N; i++) {
        snprintf(key, sizeof key, "%02d", i);
        CHECK(rb_delete(tree, key) == 0);
        CHECK(rb_validate(tree) == 0);
        CHECK(rb_size(tree) == (size_t)(N - i - 1));
    }
    CHECK(rb_size(tree) == 0);

    rb_destroy(tree);
}

static void test_delete_descending_sequence_stays_balanced(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    enum { N = 26 };
    char key[16];
    for (int i = 0; i < N; i++) {
        snprintf(key, sizeof key, "%02d", i);
        CHECK(rb_insert(tree, key, NULL) == 0);
    }
    CHECK(rb_validate(tree) == 0);

    /* invariant: tree stays valid after every delete, not just at the end */
    for (int i = N - 1; i >= 0; i--) {
        snprintf(key, sizeof key, "%02d", i);
        CHECK(rb_delete(tree, key) == 0);
        CHECK(rb_validate(tree) == 0);
    }
    CHECK(rb_size(tree) == 0);

    rb_destroy(tree);
}

static void test_delete_large_random_set(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    enum { N = 2000 };
    static char keys[N][12];
    unsigned seed = 778899u;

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

    /* re-shuffle with a different seed so delete order != insert order */
    seed = 334455u;
    for (int i = N - 1; i > 0; i--) {
        seed = seed * 1103515245u + 12345u;
        int j = (int)(seed % (unsigned)(i + 1));
        char tmp[12];
        memcpy(tmp, keys[i], sizeof tmp);
        memcpy(keys[i], keys[j], sizeof tmp);
        memcpy(keys[j], tmp, sizeof tmp);
    }
    for (int i = 0; i < N; i++) {
        CHECK(rb_delete(tree, keys[i]) == 0);
    }
    CHECK(rb_size(tree) == 0);
    CHECK(rb_validate(tree) == 0);
    for (int i = 0; i < N; i += 97) {
        CHECK(rb_find(tree, keys[i]) == NULL);
    }

    rb_destroy(tree);
}

static void test_delete_reinsert_after_delete(void){
    rbtree_t *tree = rb_create(counting_free);
    CHECK(tree != NULL);
    if (!tree) return;

    g_free_count = 0;
    char *v1 = dup_str("first");
    CHECK(v1 != NULL);
    CHECK(rb_insert(tree, "k", v1) == 0);
    CHECK(rb_delete(tree, "k") == 0);
    CHECK(g_free_count == 1);
    CHECK(rb_find(tree, "k") == NULL);
    CHECK(rb_size(tree) == 0);

    char *v2 = dup_str("second");
    CHECK(v2 != NULL);
    CHECK(rb_insert(tree, "k", v2) == 0);
    CHECK(rb_size(tree) == 1);
    CHECK(strcmp((const char *)rb_find(tree, "k"), "second") == 0);
    CHECK(rb_validate(tree) == 0);

    rb_destroy(tree);
}

static void test_delete_prefix_keys(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    /* Keys that are prefixes of one another: "a" < "ab" < "abc" < "abcd". */
    const char *keys[] = {"abcd", "a", "abc", "ab"};
    size_t n = sizeof(keys) / sizeof(keys[0]);
    for (size_t i = 0; i < n; i++) {
        CHECK(rb_insert(tree, keys[i], (void *)keys[i]) == 0);
    }

    CHECK(rb_delete(tree, "ab") == 0);
    CHECK(rb_find(tree, "ab") == NULL);
    CHECK(rb_find(tree, "a") != NULL);
    CHECK(rb_find(tree, "abc") != NULL);
    CHECK(rb_find(tree, "abcd") != NULL);
    CHECK(rb_size(tree) == n - 1);
    CHECK(rb_validate(tree) == 0);
    assert_inorder_sorted_unique(tree, n - 1);

    rb_destroy(tree);
}

/*  EXHAUSTIVE SMALL-TREE COVERAGE
 * Hand-deriving every CLRS delete-fixup case by construction (above) is
 * fragile and doesn't scale. Instead, exhaustively try every (insert
 * order, delete order) permutation pair for trees of 1..5 keys -- small
 * enough to stay fast (~15k combinations total) but large enough that
 * every delete-fixup branch gets exercised many times over, validated
 * after every single operation. */

enum { MAX_PERM_N = 5, MAX_PERMS = 120 /* 5! */ };

static int g_perm_count;
static int g_perms[MAX_PERMS][MAX_PERM_N];

static void gen_permutations_recurse(int n, int k, int *arr){
    if (k == n) {
        memcpy(g_perms[g_perm_count], arr, (size_t)n * sizeof(int));
        g_perm_count++;
        return;
    }
    /* invariant: arr[0..k) holds the prefix fixed by outer calls; each
     * iteration swaps a different remaining element into slot k */
    for (int i = k; i < n; i++) {
        int tmp = arr[k]; arr[k] = arr[i]; arr[i] = tmp;
        gen_permutations_recurse(n, k + 1, arr);
        tmp = arr[k]; arr[k] = arr[i]; arr[i] = tmp;
    }
}

static int gen_permutations(int n){
    int arr[MAX_PERM_N];
    for (int i = 0; i < n; i++) arr[i] = i;
    g_perm_count = 0;
    gen_permutations_recurse(n, 0, arr);
    return g_perm_count;
}

static void test_delete_exhaustive_small_trees(void){
    static const char alphabet[MAX_PERM_N] = "abcde";

    for (int n = 1; n <= MAX_PERM_N; n++) {
        int perm_count = gen_permutations(n);

        /* insert order and delete order both range over permutations of
         * the same n keys, so the single generated list serves both roles */
        for (int ip = 0; ip < perm_count; ip++) {
            for (int dp = 0; dp < perm_count; dp++) {
                rbtree_t *tree = rb_create(NULL);
                CHECK(tree != NULL);
                if (!tree) continue;

                char key[2] = {0, 0};
                for (int i = 0; i < n; i++) {
                    key[0] = alphabet[g_perms[ip][i]];
                    CHECK(rb_insert(tree, key, NULL) == 0);
                    CHECK(rb_validate(tree) == 0);
                }
                CHECK(rb_size(tree) == (size_t)n);

                for (int i = 0; i < n; i++) {
                    key[0] = alphabet[g_perms[dp][i]];
                    CHECK(rb_delete(tree, key) == 0);
                    CHECK(rb_validate(tree) == 0);
                }
                CHECK(rb_size(tree) == 0);

                rb_destroy(tree);
            }
        }
    }
}

/* Differential fuzz: mixed random insert/delete on a small key space (64
 * keys) against a parallel oracle, validating after every single op --
 * mirrors test_insert_differential_fuzz_against_oracle but adds deletes. */
static void test_delete_differential_fuzz_against_oracle(void){
    rbtree_t *tree = rb_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;

    enum { KEY_SPACE = 64, OPS = 5000 };
    static char keybuf[KEY_SPACE][16];
    static int oracle_value[KEY_SPACE];
    static int oracle_present[KEY_SPACE];
    for (int i = 0; i < KEY_SPACE; i++) {
        snprintf(keybuf[i], sizeof keybuf[i], "%02d", i);
        oracle_present[i] = 0;
    }

    unsigned seed = 13371337u;
    int live_count = 0;
    for (int op = 0; op < OPS; op++) {
        seed = seed * 1103515245u + 12345u;
        int idx = (int)((seed >> 8) % KEY_SPACE);
        seed = seed * 1103515245u + 12345u;
        int do_delete = oracle_present[idx] && ((seed >> 16) % 2 == 0);

        if (do_delete) {
            CHECK(rb_delete(tree, keybuf[idx]) == 0);
            oracle_present[idx] = 0;
            live_count--;
        } else {
            CHECK(rb_insert(tree, keybuf[idx], (void *)(intptr_t)op) == 0);
            if (!oracle_present[idx]) live_count++;
            oracle_present[idx] = 1;
            oracle_value[idx] = op;
        }

        CHECK(rb_validate(tree) == 0);
        CHECK(rb_size(tree) == (size_t)live_count);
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

/* Runs the full delete suite once, in the same order for every includer. */
static void run_shared_delete_suite(void){
    RUN_TEST(test_delete_from_empty_tree_returns_error);
    RUN_TEST(test_delete_absent_key_leaves_tree_unchanged);
    RUN_TEST(test_delete_absent_key_does_not_call_value_free);

    RUN_TEST(test_delete_only_node_empties_tree);
    RUN_TEST(test_delete_leaf_node);
    RUN_TEST(test_delete_node_with_one_child);
    RUN_TEST(test_delete_node_with_two_children_uses_inorder_successor);

    RUN_TEST(test_delete_frees_value_via_value_free);

    RUN_TEST(test_delete_case0_red_node_no_fixup_needed);
    RUN_TEST(test_delete_case1_red_sibling);
    RUN_TEST(test_delete_case2_black_sibling_black_children);
    RUN_TEST(test_delete_case3_then_case4_near_red_far_black);
    RUN_TEST(test_delete_case4_far_red);

    RUN_TEST(test_delete_ascending_sequence_stays_balanced);
    RUN_TEST(test_delete_descending_sequence_stays_balanced);
    RUN_TEST(test_delete_large_random_set);
    RUN_TEST(test_delete_reinsert_after_delete);
    RUN_TEST(test_delete_prefix_keys);

    RUN_TEST(test_delete_exhaustive_small_trees);
    RUN_TEST(test_delete_differential_fuzz_against_oracle);
}

#endif
