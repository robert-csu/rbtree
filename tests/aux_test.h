#ifndef AUX_TEST_H
#define AUX_TEST_H

/* Mutation 3 suite: O(1) auxiliary space for rb_foreach / rb_destroy.
 * Included by both tests/test_rbtree.c and tests/fuzz.c -- same one-copy
 * rationale as insert_tests.h.
 *
 * The includer must define CHECK(cond) and RUN_TEST(fn) (and the globals
 * they use) before including this header. Needs -pthread. */

#include <rbtree.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#if __has_include(<valgrind/valgrind.h>)
#include <valgrind/valgrind.h>
#else
#define RUNNING_ON_VALGRIND 0
#endif

#include "fault_alloc.h"
#include "insert_tests.h"

#ifndef M3_N
#define M3_N 1000000 /* big-tree size; Makefile may lower it for memcheck */
#endif

enum {
    M3_STACK   = 64 * 1024, /* thread stack size under test */
    M3_SMALL_N = 15,        /* small tree for the stack-growth comparison */
    M3_PAINT   = 0xA5,      /* fill byte for stack high-water measurement */
};

/*  HELPERS */

/* State for an O(1)-memory in-order check: compares each key to the one
 * before it instead of collecting them all. */
struct order_ctx {
    const char *prev;
    size_t count;
    int sorted; /* stays 1 while every key > prev */
};

static void order_cb(const char *key, void *value, void *ctx_){
    (void)value;
    struct order_ctx *ctx = ctx_;
    if (!ctx->prev) {
        ctx->prev = key;
        ctx->count++;
        return;
    }
    int cmp = strcmp(key, ctx->prev);
    if (cmp <= 0)
        ctx->sorted = 0;
    ctx->prev = key;
    ctx->count++;
}

/* Inserts n keys "%07d" in scrambled order ((i * 7919) % n), each with a
 * dup_str value so value_free has something to free. */
static rbtree_t *build_big_tree(size_t n, rb_value_free_fn value_free){
    rbtree_t *tree = g_create(value_free);
    if (!tree)
        return NULL;
    for (size_t i = 0; i < n; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%07d", (int)((i * 7919) % n));
        char *value = dup_str(key);
        if (!value || rb_insert(tree, key, value) != 0) {
            free(value);
            rb_destroy(tree);
            return NULL;
        }
    }
    return tree;
}

/* Arguments in and results out for work done on the small-stack thread.
 * CHECKs run on the main thread after join, never inside the thread. */
struct m3_job {
    size_t foreach_count; /* out */
    int sorted;           /* out */
    rbtree_t *tree;       /* in: tree to walk + destroy; worker sets NULL */
    unsigned char *stack_low; /* in: buffer base, NULL = dont measure */
    size_t stack_used; /* out: bytes used by foreach+destroy only */
};

__attribute__((noinline, no_sanitize("address", "undefined")))
static void paint(unsigned char *low, unsigned char *top){
    volatile unsigned char *paint = low;
    while(paint < top){
        *paint = M3_PAINT;
        paint++;
    }
}

__attribute__((noinline, no_sanitize("address", "undefined")))
static unsigned char *scan(unsigned char *low, unsigned char *top){
    volatile unsigned char *scan = low;
    while(scan < top && *scan == M3_PAINT){
        scan++;
    }
    return (unsigned char *)scan;
}

static void *m3_worker(void *arg){
    struct m3_job *job = (struct m3_job *)arg;
    unsigned char *top = NULL;
    if(job->stack_low){
        top = (unsigned char *)__builtin_frame_address(0) - 256;
        paint(job->stack_low, top);
    }
    struct order_ctx ctx = {NULL, 0, 1};
    rb_foreach(job->tree, order_cb, &ctx);
    job->foreach_count = ctx.count;
    job->sorted = ctx.sorted;
    rb_destroy(job->tree);
    job->tree = NULL;
    if(top){
        job->stack_used = top - scan(job->stack_low, top);
    }
    return NULL;
}

/* Runs m3_worker on a thread with a stack of M3_STACK bytes.
 * If stack_buf != NULL it is used as the stack (pthread_attr_setstack),
 * otherwise only the size is set (pthread_attr_setstacksize).
 * Returns 0 on success, nonzero if pthread_create/join failed. */
static int run_on_small_stack(struct m3_job *job, void *stack_buf){
    pthread_attr_t attr; pthread_t tid; int rc;
    rc = pthread_attr_init(&attr); if(rc) return rc;
    if(stack_buf){
        rc = pthread_attr_setstack(&attr, stack_buf, M3_STACK);
    }
    else{
        rc = pthread_attr_setstacksize(&attr, M3_STACK);
    }
    if(rc) goto out;
    rc = pthread_create(&tid, &attr, m3_worker, job); if(rc) goto out;
    rc = pthread_join(tid, NULL);
    
    out:
        pthread_attr_destroy(&attr);
    return rc;
}

/* Paints buf, runs job on it as the stack, and returns how many bytes of
 * stack were touched (scan up from the low end to the first non-paint
 * byte; the stack grows down). Returns 0 on failure. */
static size_t measure_stack_use(struct m3_job *job){
    unsigned char *buffer = aligned_alloc(4096, M3_STACK);
    if(!buffer) return SIZE_MAX;
    job->stack_low = buffer;
    int rc = run_on_small_stack(job, buffer);
    free(buffer);
    return rc ? SIZE_MAX : job->stack_used;
}

/*  AUX TESTS */

/* 10^6 keys come out of rb_foreach strictly ascending, exactly M3_N times. */
static void test_m3_foreach_large_in_order(void){
    rbtree_t *tree = build_big_tree(M3_N, counting_free); CHECK(tree); if(!tree) return;
    CHECK(rb_size(tree) == M3_N);
    struct order_ctx ctx = {NULL, 0, 1};
    rb_foreach(tree, order_cb, &ctx);
    CHECK(ctx.count == M3_N);
    CHECK(ctx.sorted == 1);
    struct order_ctx ctx2 = {NULL, 0, 1};
    rb_foreach(tree, order_cb, &ctx2);
    CHECK(ctx2.count == M3_N);
    CHECK(ctx2.sorted == 1);
    CHECK(rb_validate(tree) == 0);
    rb_destroy(tree);
}

/* rb_destroy calls value_free once per node (g_free_count == M3_N). */
static void test_m3_destroy_frees_everything(void){
    size_t sizes[] = {0,1,2,3,15,16,1000,M3_N};
    for(size_t i = 0; i < sizeof(sizes)/sizeof(sizes[0]); i++){
        g_free_count = 0;
        rbtree_t *tree = build_big_tree(sizes[i], counting_free);
        CHECK(tree);
        if(!tree) continue;
        CHECK(rb_size(tree) == sizes[i]);
        rb_destroy(tree);
        CHECK((size_t)g_free_count == sizes[i]);
    }
}

/* Neither rb_foreach nor rb_destroy allocates: fault_alloc_total() is
 * unchanged, and destroy still succeeds with fault_alloc_arm(1) pending.
 * Remember fault_alloc_disarm() afterwards. */
static void test_m3_no_alloc_during_teardown(void){
    rbtree_t *tree = build_big_tree(1000, counting_free);
    CHECK(tree);
    if(!tree) return;
    long before = fault_alloc_total();
    struct order_ctx ctx = {NULL, 0, 1};
    rb_foreach(tree, order_cb, &ctx);
    CHECK(fault_alloc_total() == before);
    fault_alloc_arm(1);
    rb_destroy(tree);
    CHECK(fault_alloc_total() == before);
    fault_alloc_disarm();
}

/* Stack high-water mark for M3_SMALL_N vs M3_N differs by < 256 bytes.
 * This is the test the recursive version fails. */
static void test_m3_stack_does_not_grow_with_n(void){
    struct m3_job small = {.tree = build_big_tree(M3_SMALL_N, counting_free)};
    struct m3_job big = {.tree = build_big_tree(M3_N, counting_free)};
    CHECK(small.tree && big.tree);
    if(small.tree && big.tree){
        if(RUNNING_ON_VALGRIND){
            CHECK(run_on_small_stack(&small, NULL) == 0);
            CHECK(run_on_small_stack(&big, NULL) == 0);
            printf("    stack: skipped under valgrind\n");
        }
        else{
            size_t small_size = measure_stack_use(&small);
            size_t big_size = measure_stack_use(&big);
            CHECK(small_size != SIZE_MAX && big_size != SIZE_MAX);
            size_t diff = big_size > small_size ? big_size - small_size : small_size - big_size;
            printf("    stack: small=%zu, big=%zu, diff=%zu\n", small_size, big_size, diff);
            #if defined(__SANITIZE_ADDRESS__)
                /* ASan's free() interceptor uses a variable amount of stack (stack-trace
                capture, quarantine recycling), so the diff measures ASan, not rb_*.
                Stack growth is enforced in the plain `make test` build. */
                (void)diff;
            #else
                CHECK(diff < 256);
            #endif
        }
        CHECK(big.foreach_count == M3_N && big.sorted == 1);
    }
    if(small.tree) rb_destroy(small.tree);
    if(big.tree) rb_destroy(big.tree);
}

/* Build/foreach/destroy M3_N nodes on a 64 KB thread; plus NULL and empty. */
static void test_m3_destroy_on_64k_thread(void){
    g_free_count = 0;
    struct m3_job job = {.tree = build_big_tree(M3_N, counting_free)};
    CHECK(job.tree); if(!job.tree) return;
    CHECK(run_on_small_stack(&job, NULL)== 0);
    CHECK(job.tree == NULL);
    CHECK(job.foreach_count == M3_N && job.sorted == 1);
    CHECK((size_t)g_free_count == M3_N);
    if(job.tree) rb_destroy(job.tree);

    rb_destroy(NULL);
    struct m3_job empty = {.tree = g_create(NULL)};
    CHECK(empty.tree);
    CHECK(run_on_small_stack(&empty, NULL)== 0);
    CHECK(empty.tree == NULL);
    CHECK(empty.foreach_count == 0 && empty.sorted == 1);
    if(empty.tree) rb_destroy(empty.tree);
}

static void run_shared_aux_suite(void){
    RUN_TEST(test_m3_foreach_large_in_order);
    RUN_TEST(test_m3_destroy_frees_everything);
    RUN_TEST(test_m3_no_alloc_during_teardown);
    RUN_TEST(test_m3_stack_does_not_grow_with_n);
    RUN_TEST(test_m3_destroy_on_64k_thread);
}

#endif
