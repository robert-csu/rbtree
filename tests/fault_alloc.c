#include <stdlib.h>
#include <fault_alloc.h>

static long count;
static long armed_target;

void *rb_malloc(size_t n){
    count++;
    if(count == armed_target){
        return NULL;
    }
    return malloc(n);
}

void rb_free(void *p){
    free(p);
}

void fault_alloc_arm(long n){
    armed_target = count + n;
}

void fault_alloc_disarm(void){
    armed_target = 0;
}

long fault_alloc_total(void){
    return count;
}