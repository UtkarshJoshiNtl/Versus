/*
 * orbital_physics/data_structures/spatial_hash.c - fixed-cell spatial hash.
 *
 * Per-scene copy (replaces the old uniform grid + octree slot): objects are
 * binned into a uniform 3D grid sized from the bounding box, then each object
 * probes its 27 neighbouring cells for partners within the conjunction
 * threshold. Cell size auto-derives from density and the threshold hint.
 */
#include "scenes/orbital_physics.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>

typedef struct {
    Object **objs;
    size_t    n, cap;
} SHCell;

typedef struct {
    double   cell, inv_cell;
    int      gx, gy, gz;
    double   ox, oy, oz;
    SHCell  *cells;
    size_t   ncells;
} SHImpl;

static void sh_push(SHCell *c, Object *o)
{
    if (c->n == c->cap) {
        size_t nc = c->cap ? c->cap * 2 : 8;
        Object **na = (Object **)realloc(c->objs, nc * sizeof(Object *));
        if (!na) return;
        c->objs = na;
        c->cap = nc;
    }
    c->objs[c->n++] = o;
}

static size_t sh_idx(const SHImpl *g, int ix, int iy, int iz)
{
    if (ix < 0) ix = 0;
    if (iy < 0) iy = 0;
    if (iz < 0) iz = 0;
    if (ix >= g->gx) ix = g->gx - 1;
    if (iy >= g->gy) iy = g->gy - 1;
    if (iz >= g->gz) iz = g->gz - 1;
    return (size_t)ix + (size_t)g->gx * ((size_t)iy + (size_t)g->gy * (size_t)iz);
}

static void sh_layout(SHImpl *g, const OrbitalState *s)
{
    double minx = 1e18, maxx = -1e18, miny = 1e18, maxy = -1e18;
    double minz = 1e18, maxz = -1e18;
    for (CatalogNode *n = s->cat.head; n; n = n->next) {
        Vec3 p = n->obj->pos;
        if (p.x < minx) minx = p.x;
        if (p.x > maxx) maxx = p.x;
        if (p.y < miny) miny = p.y;
        if (p.y > maxy) maxy = p.y;
        if (p.z < minz) minz = p.z;
        if (p.z > maxz) maxz = p.z;
    }
    double span = maxx - minx;
    if (maxy - miny > span) span = maxy - miny;
    if (maxz - minz > span) span = maxz - minz;
    if (span < 1e-9) span = 1e-9;

    /* auto cell: ~n cells target, never below the conjunction threshold so the
     * 3x3x3 neighbourhood shell stays ~1 cell, never absurdly small. */
    double spacing = span / cbrt((double)(s->cat.count ? s->cat.count : 1));
    g->cell = spacing * 1.5;
    if (g->cell < s->threshold) g->cell = s->threshold;
    if (g->cell > span) g->cell = span;
    if (g->cell < 1e-6) g->cell = 1e-6;
    g->inv_cell = 1.0 / g->cell;

    double pad = g->cell * 0.5;
    g->ox = minx - pad; g->oy = miny - pad; g->oz = minz - pad;
    double sx = (maxx - minx) + pad * 2.0;
    double sy = (maxy - miny) + pad * 2.0;
    double sz = (maxz - minz) + pad * 2.0;
    if (sx < g->cell) sx = g->cell;
    if (sy < g->cell) sy = g->cell;
    if (sz < g->cell) sz = g->cell;
    g->gx = (int)ceil(sx * g->inv_cell);
    g->gy = (int)ceil(sy * g->inv_cell);
    g->gz = (int)ceil(sz * g->inv_cell);
    if (g->gx < 1) g->gx = 1;
    if (g->gy < 1) g->gy = 1;
    if (g->gz < 1) g->gz = 1;
    g->ncells = (size_t)g->gx * (size_t)g->gy * (size_t)g->gz;
}

static void sh_fill(SHImpl *g, const OrbitalState *s)
{
    for (CatalogNode *n = s->cat.head; n; n = n->next) {
        Vec3 p = n->obj->pos;
        int ix = (int)floor((p.x - g->ox) * g->inv_cell);
        int iy = (int)floor((p.y - g->oy) * g->inv_cell);
        int iz = (int)floor((p.z - g->oz) * g->inv_cell);
        sh_push(&g->cells[sh_idx(g, ix, iy, iz)], n->obj);
    }
}

static void *sh_build(void *state)
{
    OrbitalState *s = (OrbitalState *)state;
    SHImpl *g = (SHImpl *)calloc(1, sizeof(SHImpl));
    if (!g) return NULL;
    if (s->cat.count == 0) {
        g->cell = 0.05; g->inv_cell = 20.0;
        g->gx = g->gy = g->gz = 1; g->ncells = 1;
        g->cells = (SHCell *)calloc(1, sizeof(SHCell));
        return g;
    }
    sh_layout(g, s);
    g->cells = (SHCell *)calloc(g->ncells, sizeof(SHCell));
    if (!g->cells) { free(g); return NULL; }
    /* no fill here: screen() re-bins every step since objects move */
    return g;
}

static void sh_free(void *impl)
{
    SHImpl *g = (SHImpl *)impl;
    if (!g) return;
    for (size_t i = 0; i < g->ncells; i++) free(g->cells[i].objs);
    free(g->cells);
    free(g);
}

static size_t sh_screen(void *impl, void *state, void *ud)
{
    (void)ud;
    SHImpl *g = (SHImpl *)impl;
    OrbitalState *s = (OrbitalState *)state;
    if (!g || s->cat.count == 0) return 0;

    /* rebuild bins: objects moved since build */
    for (size_t i = 0; i < g->ncells; i++) g->cells[i].n = 0;
    sh_fill(g, s);

    int rad = (int)ceil(s->threshold / g->cell);
    if (rad < 1) rad = 1;
    double r2 = s->threshold * s->threshold;
    size_t checks = 0;

    for (CatalogNode *nn = s->cat.head; nn; nn = nn->next) {
        Object *self = nn->obj;
        Vec3 p = self->pos;
        int ix = (int)floor((p.x - g->ox) * g->inv_cell);
        int iy = (int)floor((p.y - g->oy) * g->inv_cell);
        int iz = (int)floor((p.z - g->oz) * g->inv_cell);
        for (int dx = -rad; dx <= rad; dx++) {
            int nix = ix + dx;
            if (nix < 0 || nix >= g->gx) continue;
            for (int dy = -rad; dy <= rad; dy++) {
                int niy = iy + dy;
                if (niy < 0 || niy >= g->gy) continue;
                for (int dz = -rad; dz <= rad; dz++) {
                    int niz = iz + dz;
                    if (niz < 0 || niz >= g->gz) continue;
                    size_t ci = (size_t)nix + (size_t)g->gx *
                                ((size_t)niy + (size_t)g->gy * (size_t)niz);
                    SHCell *cl = &g->cells[ci];
                    for (size_t k = 0; k < cl->n; k++) {
                        Object *o = cl->objs[k];
                        if (o->id <= self->id) continue;
                        double dvx = o->pos.x - self->pos.x;
                        double dvy = o->pos.y - self->pos.y;
                        double dvz = o->pos.z - self->pos.z;
                        double d2 = dvx * dvx + dvy * dvy + dvz * dvz;
                        checks++;
                        if (d2 <= r2)
                            orbital_report_pair(self, o, d2, s);
                    }
                }
            }
        }
    }
    return checks;
}

const StrategyVTable orbital_spatial_hash_vtable = {
    .name  = "spatial_hash",
    .label = "SPATIAL HASH",
    .cx    = "O(n + k)",
    .desc  = "Uniform 3D cell bins, 27-neighbour probe. Fast for even densities; cell size is critical.",
    .build = sh_build,
    .free  = sh_free,
    .screen= sh_screen,
};
