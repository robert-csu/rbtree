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
    (void)key; (void)value; (void)ctx_;
    /* TODO: strcmp against prev, update prev/count/sorted */
}

/* Inserts n keys "%07d" in scrambled order ((i * 7919) % n), each with a
 * dup_str value so value_free has something to free. */
static rbtree_t *build_big_tree(size_t n, rb_value_free_fn value_free){
    (void)n; (void)value_free;
    /* TODO: g_create, insert loop, return tree (NULL on failure) */
    return NULL;
}

/* Arguments in and results out for work done on the small-stack thread.
 * CHECKs run on the main thread after join, never inside the thread. */
struct m3_job {
    size_t n;             /* in: tree size */
    size_t foreach_count; /* out */
    int sorted;           /* out */
    int built;            /* out: 1 if build_big_tree succeeded */
};

/* Thread body: build, rb_foreach (order_cb), rb_destroy. */
static void *m3_worker(void *arg){
    (void)arg;
    /* TODO */
    return NULL;
}

/* Runs m3_worker on a thread with a stack of M3_STACK bytes.
 * If stack_buf != NULL it is used as the stack (pthread_attr_setstack),
 * otherwise only the size is set (pthread_attr_setstacksize).
 * Returns 0 on success, nonzero if pthread_create/join failed. */
static int run_on_small_stack(struct m3_job *job, void *stack_buf){
    (void)job; (void)stack_buf;
    /* TODO: pthread_attr_init / set / create / join / destroy */
    return -1;
}

/* Paints buf, runs job on it as the stack, and returns how many bytes of
 * stack were touched (scan up from the low end to the first non-paint
 * byte; the stack grows down). Returns 0 on failure. */
static size_t measure_stack_use(struct m3_job *job){
    (void)job;
    /* TODO: aligned_alloc(16, M3_STACK), memset M3_PAINT, run, scan, free */
    return 0;
}

/*  AUX TESTS */

/* 10^6 keys come out of rb_foreach strictly ascending, exactly M3_N times. */
static void test_m3_foreach_large_in_order(void){
    /* TODO */
}

/* rb_destroy calls value_free once per node (g_free_count == M3_N). */
static void test_m3_destroy_frees_everything(void){
    /* TODO */
}

/* Neither rb_foreach nor rb_destroy allocates: fault_alloc_total() is
 * unchanged, and destroy still succeeds with fault_alloc_arm(1) pending.
 * Remember fault_alloc_disarm() afterwards. */
static void test_m3_no_alloc_during_teardown(void){
    /* TODO */
}

/* Stack high-water mark for M3_SMALL_N vs M3_N differs by < 256 bytes.
 * This is the test the recursive version fails. */
static void test_m3_stack_does_not_grow_with_n(void){
    /* TODO */
}

/* Build/foreach/destroy M3_N nodes on a 64 KB thread; plus NULL and empty. */
static void test_m3_destroy_on_64k_thread(void){
    /* TODO */
}

static void run_shared_aux_suite(void){
    RUN_TEST(test_m3_foreach_large_in_order);
    RUN_TEST(test_m3_destroy_frees_everything);
    RUN_TEST(test_m3_no_alloc_during_teardown);
    RUN_TEST(test_m3_stack_does_not_grow_with_n);
    RUN_TEST(test_m3_destroy_on_64k_thread);
}

#endif
