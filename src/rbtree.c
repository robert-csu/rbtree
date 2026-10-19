#include <rbtree.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>
#include <fault_alloc.h>
#include <pool.h>


enum rb_color {RED, BLACK}; // 2 bits - {0,1}

struct entry{
    size_t rc; // 8 Bytes
    void *value; // 8 Bytes
    char key[]; // Variable length array, initialized 0
};

struct node{ // 40 Bytes
    struct entry *e; // 8 Bytes
    enum rb_color color; // 4 Bytes - Enum
    struct node *left, *right, *parent; // 24 Bytes - 8,8,8
};
_Static_assert(alignof(struct node) <= 8); // pool slots are 8-aligned

struct rbtree{ // 40 Bytes
    struct node *root; // 8 Bytes - Node Pointer
    struct node *nil; // 8 Bytes - Node Pointer
    size_t size; // 8 Bytes - Size Type
    rb_pool_t *pool; // 8 Bytes - Pool Pointer
    rb_value_free_fn value_free; // 8 Bytes - Function Pointer
};
_Static_assert(sizeof(struct rbtree) <= sizeof(struct node)); // tree fits in a pool slot

static void node_free(rbtree_t *t, struct node *n){
    if (t->pool) {
        pool_free(t->pool, n);
    } else {
        rb_free(n);
    }
}

static void *node_alloc(rbtree_t *t){
    if (t->pool) {
        return pool_alloc(t->pool);
    } else {
        return rb_malloc(sizeof(struct node));
    }
}

/*  Create a new red-black tree
    Makes *nil node first then initializes the tree */
rbtree_t *rb_create(rb_value_free_fn value_free){
    struct node *nil = rb_malloc(sizeof *nil); // 48 Bytes
    if (!nil) return NULL;

    nil->e = NULL;
    nil->color = BLACK;
    nil->left = nil->right = nil->parent = nil;

    rbtree_t *tree = rb_malloc(sizeof *tree);
    if (!tree) {
        rb_free(nil);
        return NULL;
    }

    tree->root = nil;
    tree->nil = nil;
    tree->pool = NULL; // malloc mode
    tree->size = 0;
    tree->value_free = value_free;

    return tree;
}

rbtree_t *rb_create_pooled(rb_value_free_fn value_free){
    rb_pool_t *pool = pool_create(sizeof(struct node));
    if (!pool) return NULL;

    struct node *nil = pool_alloc(pool);
    if (!nil) {
        pool_destroy(pool);
        return NULL;
    }

    nil->e = NULL;
    nil->color = BLACK;
    nil->left = nil->right = nil->parent = nil;

    rbtree_t *tree = pool_alloc(pool);
    if (!tree) {
        pool_destroy(pool);
        return NULL;
    }

    tree->root = nil;
    tree->nil = nil;
    tree->pool = pool;
    tree->size = 0;
    tree->value_free = value_free;

    return tree;
}

/* invariant: n's subtree holds every node not yet freed */
static void destroy_node(rbtree_t *t, struct node *n){
    n = t->root;
    while(n != t->nil){
        if(n->left != t->nil){
            struct node *left = n->left;
            n->left = left->right;
            left->right = n;
            n = left;
        }
        else{
            struct node *next = n->right;
            if(t->value_free) t->value_free(n->e->value);
            rb_free(n->e);
            node_free(t, n);
            n = next;
        }
    }
}

/*  Destroy a red-black tree
    Frees all nodes, key copies, owned values, and the tree structure */
void rb_destroy(rbtree_t *t){
    if (!t) return;
    if(t->pool) {
        destroy_node(t, t->root);
        pool_destroy(t->pool);
    } else {
        destroy_node(t, t->root);
        node_free(t, t->nil);
        rb_free(t);
    }
}

/*  CLRS left-rotation (LL): pivots x down-left, y (x->right) up into its place.
    Uses t->nil as the sentinel for "no parent" (i.e. x was root). */
static void left_rotate(rbtree_t *t, struct node *x){
    struct node *y = x->right;
    x->right = y->left;
    if (y->left != t->nil) y->left->parent = x;
    y->parent = x->parent;
    if (x->parent == t->nil) t->root = y;
    else if (x == x->parent->left) x->parent->left = y;
    else x->parent->right = y;
    y->left = x;
    x->parent = y;
}

/*  Mirror of left_rotate (RR): pivots x down-right, y (x->left) up into its place.
    Uses t->nil as the sentinel for "no parent" (i.e. x was root). */
static void right_rotate(rbtree_t *t, struct node *x){
    struct node *y = x->left;
    x->left = y->right;
    if (y->right != t->nil) y->right->parent = x;
    y->parent = x->parent;
    if (x->parent == t->nil) t->root = y;
    else if (x == x->parent->right) x->parent->right = y;
    else x->parent->left = y;
    y->right = x;
    x->parent = y;
}

/*  Restores red-black invariants after inserting red node z.
    t->nil->color is always BLACK, so "z->parent->color == RED" also
    safely terminates the loop once z reaches the root (root->parent == nil or z->parent->color == BLACK). */
static void insert_fixup(rbtree_t *t, struct node *z){
    while (z->parent->color == RED) { // Bubbles Up
        if (z->parent == z->parent->parent->left) { // Left-Left Case
            struct node *uncle = z->parent->parent->right;
            if (uncle->color == RED) {  // Red Uncle Rule : Parent gen becomes black, Grandparent becomes red, Bubble up
                z->parent->color = BLACK;
                uncle->color = BLACK;
                z->parent->parent->color = RED;
                z = z->parent->parent;
            } else { // Black/Nil Uncle Rule
                if (z == z->parent->right) { // LR to LL rotate GP,P,C as P node
                    z = z->parent;
                    left_rotate(t, z);
                }
                z->parent->color = BLACK;
                z->parent->parent->color = RED;
                right_rotate(t, z->parent->parent); // Restores Tree Structure
            }
        } else {
            struct node *uncle = z->parent->parent->left;
            if (uncle->color == RED) { // Red Uncle Rule : Parent gen becomes black, Grandparent becomes red, Bubble up
                z->parent->color = BLACK;
                uncle->color = BLACK;
                z->parent->parent->color = RED;
                z = z->parent->parent;
            } else {
                if (z == z->parent->left) { // RL to RR rotate GP,P,C as P node
                    z = z->parent;
                    right_rotate(t, z);
                }
                z->parent->color = BLACK;
                z->parent->parent->color = RED;
                left_rotate(t, z->parent->parent); // Restores Tree Structure
            }
        }
    }
    t->root->color = BLACK;
}

/*  Inserts key/value, or overwrites value if key already exists.
    Allocates the key copy and node before any tree pointer is touched,
    so a malloc failure leaves the tree exactly as it was. */
int rb_insert(rbtree_t *t, const char *key, void *value){
    struct node *parent = t->nil;
    struct node *cur = t->root;
    int cmp = 0;

    /* invariant: parent trails cur one level up until cur falls off a leaf */
    while (cur != t->nil) {
        cmp = strcmp(key, cur->e->key);
        if (cmp == 0) { // Same Key
            if (t->value_free) t->value_free(cur->e->value); // Free Existing Value
            cur->e->value = value; // Set new value to key
            return 0;
        }
        parent = cur;
        cur = (cmp < 0) ? cur->left : cur->right; // < 0 go Left, > 0 go Right
    }

    size_t keylen = strlen(key) + 1; // +1 because of null terminator ('\0')
    struct entry *e = rb_malloc(sizeof(struct entry) + keylen);
    if (!e) {
        return -1;
    }
    struct node *z = node_alloc(t); // 40 Bytes
    if (!z) {
        rb_free(e);
        return -1;
    }
    memcpy(e->key, key, keylen);

    e->value = value;
    e->rc = 1;
    z->e = e;
    z->color = RED;
    z->left = z->right = t->nil;
    z->parent = parent;

    if (parent == t->nil) t->root = z;
    else if (cmp < 0) parent->left = z;
    else parent->right = z;

    t->size++;
    insert_fixup(t, z);

    return 0;
}

/* Replaces one subtree as a child of its parent with another subtree */
static void transplant(rbtree_t *t, struct node *u, struct node *v){
    if (u->parent == t->nil) {
        t->root = v; // Replace Root
    } else if (u == u->parent->left) {
        u->parent->left = v; // Replace Left Child
    } else {
        u->parent->right = v; // Replace Right Child
    }
    v->parent = u->parent; // Set Parent of New Subtree
}

/* Returns the node with the minimum key in the subtree rooted at node */
static struct node *tree_minimum(rbtree_t *t, struct node *node){
    while (node->left != t->nil) {
        node = node->left;
    }
    return node;
}

/* Fixes the red-black tree properties after a node is deleted */
static void delete_fixup(rbtree_t *t, struct node *x){
    while (x != t->root && x->color == BLACK) { // Bubble Up
        if (x == x->parent->left) {
            struct node *w = x->parent->right;
            if (w->color == RED) { // Case 1: Sibling is red
                w->color = BLACK;
                x->parent->color = RED;
                left_rotate(t, x->parent);
                w = x->parent->right;
            }
            if (w->left->color == BLACK && w->right->color == BLACK) { // Case 2: Both children of sibling are black
                w->color = RED;
                x = x->parent;
            } else {
                if (w->right->color == BLACK) { // Case 3: Right child of sibling is black
                    w->left->color = BLACK;
                    w->color = RED;
                    right_rotate(t, w);
                    w = x->parent->right;
                }
                w->color = x->parent->color; // Case 4: Right child of sibling is red
                x->parent->color = BLACK;
                w->right->color = BLACK;
                left_rotate(t, x->parent);
                x = t->root;
            }
        } else {
            struct node *w = x->parent->left;
            if (w->color == RED) { // Case 1: Sibling is red
                w->color = BLACK;
                x->parent->color = RED;
                right_rotate(t, x->parent);
                w = x->parent->left;
            }
            if (w->right->color == BLACK && w->left->color == BLACK) { // Case 2: Both children of sibling are black
                w->color = RED;
                x = x ->parent;
            } else {
                if (w ->left -> color == BLACK) { // Case 3: Left child of sibling is black
                    w ->right -> color = BLACK;
                    w -> color = RED;
                    left_rotate(t, w);
                    w = x -> parent -> left;
                }
                w -> color = x -> parent -> color; // Case 4: Left child of sibling is red
                x -> parent -> color = BLACK;
                w -> left -> color = BLACK;
                right_rotate(t, x -> parent);
                x = t -> root;
            }
        }
    }
    x -> color = BLACK;
}

int rb_delete(rbtree_t *t, const char *key){
    struct node *z = t-> root;
    struct node *y;
    struct node *x;
    int y_original_color;

    while(z != t->nil){
        int cmp = strcmp(key, z->e->key);
        if (cmp == 0) {
            break;
        }
        z = (cmp < 0) ? z->left : z->right;
    }

    if (z == t->nil) {
        return -1;
    }

    y = z;
    y_original_color = y->color;

    if(z->left == t->nil){
        x = z->right;
        transplant(t,z,z->right);
    }
    else if (z->right == t->nil) {
        x = z->left;
        transplant(t,z,z->left);
    }
    else {
        y = tree_minimum(t, z->right);
        y_original_color = y->color;
        x = y->right;

        if (y->parent == z) {
            x->parent = y;
        }
        else {
            transplant(t,y,y->right);
            y->right = z->right;
            y->right->parent = y;
        }
        transplant(t,z,y);
        y->left = z->left;
        y->left->parent = y;
        y->color = z->color;
    }

    if(t->value_free != NULL && z->e->value != NULL) {
        t->value_free(z->e->value);
    }
    rb_free(z->e);
    node_free(t,z);
    t->size--;

    if(y_original_color == BLACK) {
        delete_fixup(t, x);
    }

    return 0;
}

/* Classic BST find */
void *rb_find(const rbtree_t *t, const char *key){
    if(!t || !key || t->root == t->nil) return NULL;

    struct node *current = t->root;

    while (current != t->nil) {
        int cmp = strcmp(key, current->e->key);
        if (cmp < 0) {
            current = current->left;
        } else if (cmp > 0) {
            current = current->right;
        } else {
            return current->e->value;
        }
    }

    return NULL;
}

/* invariant: every key smaller than n's has been visited */
static void foreach_node(const struct node *n, const struct node *nil, void (*fn)(const char *key, void *value, void *ctx), void *ctx){
    if (n == nil) return;
    while(n->left != nil){
        n = n->left;
    }
    while(n != nil){
        fn(n->e->key, n->e->value, ctx);
        if(n->right != nil){
            n = n->right;
            while(n->left != nil){
                n = n->left;
            }
        }
        else{
            struct node *parent = n->parent;
            while(parent != nil && n == parent->right){
                n = parent;
                parent = parent->parent;
            }
            n = parent;
        }
    }
}

void rb_foreach(const rbtree_t *t,
                void (*fn)(const char *key, void *value, void *ctx),
                void *ctx){
    foreach_node(t->root, t->nil, fn, ctx);
}

/*  Validates the red-black tree properties
    1) Every node is either red or black
    2) The root is black
    3) Every leaf (NIL) is black
    4) If a node is red, both its children are black
    5) All paths from a node to its descendant leaves contain the same number of black nodes */
static int validate_node(const rbtree_t *t, struct node *n, int *bh){
    if (n == t->nil) {
        *bh = 0;
        return 0;
    }
    if(n->color == RED && (n->left->color == RED || n->right->color == RED)) {
        return -1;
    }

    int left_black_height, right_black_height;
    if(validate_node(t, n->left, &left_black_height) || validate_node(t, n->right, &right_black_height)) {
        return -1;
    }

    if (left_black_height != right_black_height) {
        return -1;
    }

    *bh = left_black_height + (n->color == BLACK ? 1 : 0);
    return 0;
}

/*  Validates the red-black tree properties
    Returns 0 if valid, -1 otherwise */
int rb_validate(const rbtree_t *t){
    if(t->nil->color != BLACK) return -1;
    if(t->root == t->nil) return 0;
    if(t->root->color != BLACK) return -1;

    int bh;
    return validate_node(t, t->root, &bh) ? -1 : 0;
}

size_t rb_size(const rbtree_t *t){
    return t->size;
}