/*
 * reaction_chemistry/data_structures/cell_list.c - spatial-hash cell list.
 *
 * Uniform grid over the bounded box, cell size = reaction distance. Each
 * particle probes its 27 neighbouring cells; only j > i pairs are emitted so
 * every candidate pair is reported exactly once.
 */
#include "scenes/reaction_chemistry.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>

typedef struct {
    size_t  *items;
    size_t    n, cap;
} CLCell;

typedef struct {
    double   cell, inv_cell;
    int      gx, gy, gz;
    double   ox, oy, oz;
    CLCell  *cells;
    size_t   ncells;
} CLImpl;

static void cl_push(CLCell *c, size_t idx)
{
    if (c->n == c->cap) {
        size_t nc = c->cap ? c->cap * 2 : 8;
        size_t *ni = (size_t *)realloc(c->items, nc * sizeof(size_t));
        if (!ni) return;
        c->items = ni;
        c->cap = nc;
    }
    c->items[c->n++] = idx;
}

static size_t cl_idx(const CLImpl *g, int ix, int iy, int iz)
{
    if (ix < 0) ix = 0;
    if (iy < 0) iy = 0;
    if (iz < 0) iz = 0;
    if (ix >= g->gx) ix = g->gx - 1;
    if (iy >= g->gy) iy = g->gy - 1;
    if (iz >= g->gz) iz = g->gz - 1;
    return (size_t)ix + (size_t)g->gx * ((size_t)iy + (size_t)g->gy * (size_t)iz);
}

static void cl_layout(CLImpl *g, const ChemState *s)
{
    double b = s->bound;
    /* cell must be >= reaction_dist for the 27-cell probe to be complete,
     * but sizing it to the reaction distance explodes the cell count on a
     * large box. Derive from density instead: ~1.5x mean particle spacing,
     * floored at the reaction distance. */
    double vol = (2.0 * b) * (2.0 * b) * (0.8 * b);
    double spacing = cbrt(vol / (double)(s->n ? s->n : 1));
    g->cell = spacing * 1.5;
    if (g->cell < s->reaction_dist) g->cell = s->reaction_dist;
    if (g->cell < 1e-6) g->cell = 1e-6;
    g->inv_cell = 1.0 / g->cell;
    g->ox = -b; g->oy = -b; g->oz = -b * 0.4;
    double sx = 2.0 * b, sy = 2.0 * b, sz = 0.8 * b;
    g->gx = (int)ceil(sx * g->inv_cell);
    g->gy = (int)ceil(sy * g->inv_cell);
    g->gz = (int)ceil(sz * g->inv_cell);
    if (g->gx < 1) g->gx = 1;
    if (g->gy < 1) g->gy = 1;
    if (g->gz < 1) g->gz = 1;
    g->ncells = (size_t)g->gx * (size_t)g->gy * (size_t)g->gz;
}

static void cl_fill(CLImpl *g, const ChemState *s)
{
    for (size_t i = 0; i < s->n; i++) {
        const ChemP *p = &s->p[i];
        int ix = (int)floor((p->x - g->ox) * g->inv_cell);
        int iy = (int)floor((p->y - g->oy) * g->inv_cell);
        int iz = (int)floor((p->z - g->oz) * g->inv_cell);
        cl_push(&g->cells[cl_idx(g, ix, iy, iz)], i);
    }
}

static void *cl_build(void *state)
{
    ChemState *s = (ChemState *)state;
    CLImpl *g = (CLImpl *)calloc(1, sizeof(CLImpl));
    if (!g) return NULL;
    cl_layout(g, s);
    g->cells = (CLCell *)calloc(g->ncells, sizeof(CLCell));
    if (!g->cells) { free(g); return NULL; }
    /* no fill here: screen() re-bins every step since particles drift */
    return g;
}

static void cl_free(void *impl)
{
    CLImpl *g = (CLImpl *)impl;
    if (!g) return;
    for (size_t i = 0; i < g->ncells; i++) free(g->cells[i].items);
    free(g->cells);
    free(g);
}

static size_t cl_screen(void *impl, void *state, void *ud)
{
    (void)ud;
    CLImpl *g = (CLImpl *)impl;
    ChemState *s = (ChemState *)state;
    if (!g || s->n == 0) return 0;

    /* particles drifted since build: re-bin */
    for (size_t i = 0; i < g->ncells; i++) g->cells[i].n = 0;
    cl_fill(g, s);

    double r2 = s->reaction_dist * s->reaction_dist;
    size_t checks = 0;

    for (size_t i = 0; i < s->n; i++) {
        const ChemP *pi = &s->p[i];
        int ix = (int)floor((pi->x - g->ox) * g->inv_cell);
        int iy = (int)floor((pi->y - g->oy) * g->inv_cell);
        int iz = (int)floor((pi->z - g->oz) * g->inv_cell);
        for (int dx = -1; dx <= 1; dx++)
        for (int dy = -1; dy <= 1; dy++)
        for (int dz = -1; dz <= 1; dz++) {
            size_t ci = cl_idx(g, ix + dx, iy + dy, iz + dz);
            CLCell *cl = &g->cells[ci];
            for (size_t k = 0; k < cl->n; k++) {
                size_t j = cl->items[k];
                if (j <= i) continue;
                const ChemP *pj = &s->p[j];
                double ddx = pj->x - pi->x;
                double ddy = pj->y - pi->y;
                double ddz = pj->z - pi->z;
                double d2 = ddx * ddx + ddy * ddy + ddz * ddz;
                checks++;
                if (d2 <= r2) chem_emit_pair(s, i, j);
            }
        }
    }
    return checks;
}

const StrategyVTable chem_cell_list_vtable = {
    .name  = "cell_list",
    .label = "CELL LIST",
    .cx    = "O(n + k)",
    .desc  = "Uniform spatial hash, 27-cell probe. Fast for even densities; cell size tracks the reaction distance.",
    .build = cl_build,
    .free  = cl_free,
    .screen= cl_screen,
};
