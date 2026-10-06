#include <rbtree.h>
#include <stdio.h>
#include <stdlib.h>

static int g_tests_run = 0;
static int g_tests_passed = 0;
static int g_current_test_ok = 1;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("[fuzz]     FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
        g_current_test_ok = 0; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    g_current_test_ok = 1; \
    g_tests_run++; \
    fn(); \
    if (g_current_test_ok) g_tests_passed++; \
} while (0)


#include "insert_tests.h"
#include "delete_tests.h"
#include "fault_tests.h"
#include "pool_tests.h"
#include "aux_test.h"

static void test_create_destroy(){
    rbtree_t *tree = g_create(NULL);
    CHECK(tree != NULL);
    if (!tree) return;
    if(rb_validate(tree) != 0) {
        fprintf(stderr, "[fuzz] Tree validation failed\n");
        g_current_test_ok = 0;
    }
    rb_destroy(tree);
}

int main(int argc, char *argv[]) {
    long iterations = (argc > 1) ? strtol(argv[1], NULL, 10) : 1000;

    /* Shared create/insert suite (see insert_tests.h) -- run once per
     * invocation, not `iterations` times: several of these tests build
     * multi-thousand-node trees, so repeating them at fuzz.c's usual
     * iteration counts (100k in `make test`, 20k under valgrind) would be
     * enormously wasteful for no extra coverage, since they're already
     * internally seeded/randomized rather than depending on outer repeats. */
    /* invariant: pass 0 runs on malloc-backed trees, pass 1 on pooled */
    for (int pooled = 0; pooled <= 1; pooled++) {
        set_tree_mode(pooled);
        for(long i = 0; i < iterations; i++) {
            RUN_TEST(test_create_destroy);
        }
        run_shared_test_suite();
        run_shared_delete_suite();
        run_shared_fault_suite();
        run_shared_aux_suite();
    }
    set_tree_mode(0);
    run_pool_suite();

    printf("\n[fuzz] %d/%d tests passed\n", g_tests_passed, g_tests_run);
    return (g_tests_passed == g_tests_run) ? 0 : 1;
}