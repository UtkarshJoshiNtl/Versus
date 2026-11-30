/*
 * reaction_chemistry/data_structures/sweep_prune.c - sweep and prune.
 *
 * Sorts particles by x each step, then sweeps an active window: only pairs
 * whose x separation is within the reaction distance get a full 3D distance
 * check. Excellent when the distribution is spread along x.
 */
#include "scenes/reaction_chemistry.h"
#include <stdlib.h>
#include <math.h>

typedef struct {
    size_t  *order;    /* particle indices sorted by x */
    size_t   n;
} SWImpl;

/* portable sort: indices into s->p ordered by x */
static const ChemState *g_sort_state;
static int sw_cmp(const void *A, const void *B)
{
    size_t ia = *(const size_t *)A, ib = *(const size_t *)B;
    double xa = g_sort_state->p[ia].x, xb = g_sort_state->p[ib].x;
    if (xa < xb) return -1;
    if (xa > xb) return 1;
    return 0;
}

static void *sw_build(void *state)
{
    ChemState *s = (ChemState *)state;
    SWImpl *w = (SWImpl *)calloc(1, sizeof(SWImpl));
    if (!w) return NULL;
    w->n = s->n;
    w->order = (size_t *)malloc((s->n ? s->n : 1) * sizeof(size_t));
    if (!w->order) { free(w); return NULL; }
    for (size_t i = 0; i < s->n; i++) w->order[i] = i;
    /* no sort here: screen() re-sorts every step since particles drift */
    return w;
}

static void sw_free(void *impl)
{
    SWImpl *w = (SWImpl *)impl;
    if (!w) return;
    free(w->order);
    free(w);
}

static size_t sw_screen(void *impl, void *state, void *ud)
{
    (void)ud;
    SWImpl *w = (SWImpl *)impl;
    ChemState *s = (ChemState *)state;
    if (!w || s->n == 0) return 0;

    /* positions changed since build: re-sort */
    g_sort_state = s;
    qsort(w->order, s->n, sizeof(size_t), sw_cmp);

    double r = s->reaction_dist;
    double r2 = r * r;
    size_t checks = 0;

    for (size_t a = 0; a < s->n; a++) {
        size_t i = w->order[a];
        const ChemP *pi = &s->p[i];
        for (size_t b = a + 1; b < s->n; b++) {
            size_t j = w->order[b];
            const ChemP *pj = &s->p[j];
            double dx = pj->x - pi->x;
            if (dx > r) break;          /* sorted by x: no later j can match */
            double dy = pj->y - pi->y;
            double dz = pj->z - pi->z;
            double d2 = dx * dx + dy * dy + dz * dz;
            checks++;
            if (d2 <= r2) chem_emit_pair(s, i, j);
        }
    }
    return checks;
}

const StrategyVTable chem_sweep_vtable = {
    .name  = "sweep_prune",
    .label = "SWEEP & PRUNE",
    .cx    = "O(n log n + k)",
    .desc  = "Sorts on x and sweeps an active window. Sort cost every step; shines when pairs cluster along one axis.",
    .build = sw_build,
    .free  = sw_free,
    .screen= sw_screen,
};
