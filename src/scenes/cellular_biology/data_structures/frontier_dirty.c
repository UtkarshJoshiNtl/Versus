/*
 * cellular_biology/data_structures/frontier_dirty.c - active-cell frontier.
 *
 * Visits exactly the cells in state->dirty: the Moore neighbourhood of every
 * cell that changed last generation. Provably a superset of the cells that
 * can change, and usually much smaller than the full grid.
 */
#include "scenes/cellular_biology.h"

static void *fd_build(void *state) { (void)state; return (void *)1; }
static void  fd_free(void *impl)   { (void)impl; }

static size_t fd_screen(void *impl, void *state, void *ud)
{
    (void)impl; (void)ud;
    BioState *s = (BioState *)state;
    s->visit_n = 0;
    for (int i = 0; i < BIO_N; i++) {
        if (s->dirty[i])
            s->visit[s->visit_n++] = i;
    }
    return s->visit_n;
}

const StrategyVTable bio_frontier_vtable = {
    .name  = "frontier_dirty",
    .label = "FRONTIER + DIRTY SET",
    .cx    = "O(frontier)",
    .desc  = "Visits only cells adjacent to last generation's changes. Exact for local rules; shrinks as the world goes quiet.",
    .build = fd_build,
    .free  = fd_free,
    .screen= fd_screen,
};
