/*
 * cellular_biology/data_structures/brute_grid.c - full-grid scan baseline.
 *
 * Visits every cell every generation. The reference the other two must
 * match; pays O(w*h) rule evaluations even in fully dormant regions.
 */
#include "scenes/cellular_biology.h"

static void *bg_build(void *state) { (void)state; return (void *)1; }
static void  bg_free(void *impl)   { (void)impl; }

static size_t bg_screen(void *impl, void *state, void *ud)
{
    (void)impl; (void)ud;
    BioState *s = (BioState *)state;
    s->visit_n = BIO_N;
    for (int i = 0; i < BIO_N; i++) s->visit[i] = i;
    return BIO_N;
}

const StrategyVTable bio_brute_vtable = {
    .name  = "brute_grid",
    .label = "BRUTE GRID",
    .cx    = "O(w*h)",
    .desc  = "Recomputes every cell every generation. Simple baseline; identical results, no pruning at all.",
    .build = bg_build,
    .free  = bg_free,
    .screen= bg_screen,
};
