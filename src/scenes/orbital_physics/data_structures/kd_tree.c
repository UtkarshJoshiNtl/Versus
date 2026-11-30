/*
 * orbital_physics/data_structures/kd_tree.c - 3D KD-tree pair screening.
 *
 * Per-scene copy: builds a median-split KD-tree over the catalog each step
 * (objects move), then answers a radius query per object. Emits each
 * unordered pair once (lower id queries, higher id reported). Counts every
 * distance evaluation as one unit of work.
 */
#include "scenes/orbital_physics.h"
#include <stdlib.h>

/* ------------------------------------------------------------------ tree -- */

typedef struct KDNode {
    Object        *obj;
    int            axis;
    struct KDNode *left;
    struct KDNode *right;
} KDNode;

typedef struct {
    KDNode *root;
    KDNode *pool;
} KDImpl;

static void select_kth(Object **a, size_t n, size_t k, int axis)
{
    size_t lo = 0, hi = n - 1;
    for (;;) {
        if (lo == hi) return;
        double pivot = v3axis(a[hi]->pos, axis);
        size_t store = lo;
        for (size_t i = lo; i < hi; i++) {
            if (v3axis(a[i]->pos, axis) < pivot) {
                Object *t = a[i]; a[i] = a[store]; a[store] = t;
                store++;
            }
        }
        Object *t = a[store]; a[store] = a[hi]; a[hi] = t;
        if (store == k) return;
        if (k < store) { if (store == 0) return; hi = store - 1; }
        else           { lo = store + 1; }
    }
}

static KDNode *build_rec(Object **a, size_t n, int depth, KDNode *pool, size_t *idx)
{
    if (n == 0) return NULL;
    int axis = depth % 3;
    size_t mid = n / 2;
    select_kth(a, n, mid, axis);
    KDNode *node = &pool[(*idx)++];
    node->obj = a[mid];
    node->axis = axis;
    node->left  = build_rec(a, mid, depth + 1, pool, idx);
    node->right = build_rec(a + mid + 1, n - mid - 1, depth + 1, pool, idx);
    return node;
}

static void *kd_build(void *state)
{
    OrbitalState *s = (OrbitalState *)state;
    KDImpl *t = (KDImpl *)calloc(1, sizeof(KDImpl));
    if (!t) return NULL;
    if (s->cat.count == 0) return t;

    Object **arr = (Object **)malloc(s->cat.count * sizeof(Object *));
    KDNode  *pool = (KDNode *)malloc(s->cat.count * sizeof(KDNode));
    if (!arr || !pool) { free(arr); free(pool); free(t); return NULL; }

    size_t i = 0;
    for (CatalogNode *n = s->cat.head; n; n = n->next)
        arr[i++] = n->obj;
    size_t idx = 0;
    t->root = build_rec(arr, s->cat.count, 0, pool, &idx);
    t->pool = pool;
    free(arr);
    return t;
}

static void kd_free(void *impl)
{
    KDImpl *t = (KDImpl *)impl;
    if (!t) return;
    free(t->pool);
    free(t);
}

/* --------------------------------------------------------------- queries -- */

typedef struct {
    Object       *self;
    OrbitalState *st;
    double        r2, r;
    size_t       *checks;
    size_t        pairs;
} KDQ;

static void range_rec2(const KDNode *n, KDQ *q)
{
    if (!n) return;
    Object *o = n->obj;
    double d2 = v3len2(v3sub(o->pos, q->self->pos));
    (*q->checks)++;

    if (d2 <= q->r2 && o->id > q->self->id) {
        q->pairs++;
        orbital_report_pair(q->self, o, d2, q->st);
    }

    int axis = n->axis;
    double diff = v3axis(q->self->pos, axis) - v3axis(o->pos, axis);
    if (diff - q->r <= 0.0) range_rec2(n->left, q);
    if (diff + q->r >= 0.0) range_rec2(n->right, q);
}

static size_t kd_screen(void *impl, void *state, void *ud)
{
    (void)ud;
    KDImpl *t = (KDImpl *)impl;
    OrbitalState *s = (OrbitalState *)state;
    if (!t || !t->root || s->cat.count == 0) return 0;

    const double r2 = s->threshold * s->threshold;
    const double r  = s->threshold;
    size_t checks = 0, pairs = 0;

    for (CatalogNode *n = s->cat.head; n; n = n->next) {
        KDQ q;
        q.self = n->obj;
        q.st = s;
        q.r2 = r2; q.r = r;
        q.checks = &checks;
        q.pairs = 0;
        range_rec2(t->root, &q);
        pairs += q.pairs;
    }
    (void)pairs;
    return checks;
}

const StrategyVTable orbital_kd_vtable = {
    .name  = "kd",
    .label = "KD TREE",
    .cx    = "O(n log n)",
    .desc  = "Axis-aligned median splits in 3D. Good general-purpose pruning for moderate distributions.",
    .build = kd_build,
    .free  = kd_free,
    .screen= kd_screen,
};
