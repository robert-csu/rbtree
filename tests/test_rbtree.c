#include <rbtree.h>
#include <stdio.h>


static int g_tests_run = 0;
static int g_tests_passed = 0;
static int g_current_test_ok = 1;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("    FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
        g_current_test_ok = 0; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    g_current_test_ok = 1; \
    g_tests_run++; \
    fn(); \
    printf("[test_rbtree] [%s] %s\n", g_current_test_ok ? "PASS" : "FAIL", #fn); \
    if (g_current_test_ok) g_tests_passed++; \
} while (0)

#include "insert_tests.h"
#include "delete_tests.h"
#include "fault_tests.h"
#include "pool_tests.h"
#include "aux_test.h"

int main(void){
    /* invariant: pass 0 runs every shared suite on malloc-backed trees,
     * pass 1 on pooled trees */
    for (int pooled = 0; pooled <= 1; pooled++) {
        set_tree_mode(pooled);
        printf("\n[test_rbtree] --- %s trees ---\n", pooled ? "pooled" : "malloc");
        run_shared_test_suite();
        run_shared_delete_suite();
        run_shared_fault_suite();
        run_shared_aux_suite();
    }
    set_tree_mode(0);

    printf("\n[test_rbtree] --- slab pool ---\n");
    run_pool_suite();

    printf("\n[test_rbtree] %d/%d tests passed\n", g_tests_passed, g_tests_run);
    return (g_tests_passed == g_tests_run) ? 0 : 1;
}
