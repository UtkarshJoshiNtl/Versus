/*
 * cellular_biology/data_structures/tile_skipper.c - dormant-tile skipping.
 *
 * The grid is divided into 16x16 tiles. A tile is active if it contains any
 * dirty cell; the strategy visits every cell in active tiles and skips the
 * rest. Coarser-grained than the frontier: less bookkeeping, more cells
 * visited, same evolution.
 */
#include "scenes/cellular_biology.h"
#include <stdlib.h>
#include <string.h>

#define TILE 16
#define TW   (BIO_W / TILE)
#define TH   (BIO_H / TILE)

typedef struct {
    unsigned char *active;   /* TW*TH flags, rebuilt each screen */
} TSImpl;

static void *ts_build(void *state)
{
    (void)state;
    TSImpl *t = (TSImpl *)calloc(1, sizeof(TSImpl));
    if (t) t->active = (unsigned char *)calloc(TW * TH, 1);
    if (t && !t->active) { free(t); return NULL; }
    return t;
}

static void ts_free(void *impl)
{
    TSImpl *t = (TSImpl *)impl;
    if (!t) return;
    free(t->active);
    free(t);
}

static size_t ts_screen(void *impl, void *state, void *ud)
{
    (void)ud;
    TSImpl *t = (TSImpl *)impl;
    BioState *s = (BioState *)state;
    s->visit_n = 0;
    if (!t || !t->active) return 0;

    memset(t->active, 0, TW * TH);
    for (int i = 0; i < BIO_N; i++) {
        if (!s->dirty[i]) continue;
        int tx = (i % BIO_W) / TILE;
        int ty = (i / BIO_W) / TILE;
        t->active[ty * TW + tx] = 1;
    }

    for (int ty = 0; ty < TH; ty++) {
        for (int tx = 0; tx < TW; tx++) {
            if (!t->active[ty * TW + tx]) continue;
            int x0 = tx * TILE, y0 = ty * TILE;
            for (int y = y0; y < y0 + TILE; y++)
                for (int x = x0; x < x0 + TILE; x++)
                    s->visit[s->visit_n++] = y * BIO_W + x;
        }
    }
    return s->visit_n;
}

const StrategyVTable bio_tile_vtable = {
    .name  = "tile_skipper",
    .label = "TILE SKIPPER",
    .cx    = "O(active tiles)",
    .desc  = "Skips dormant 16x16 tiles. Less bookkeeping than the frontier, more cells visited; identical evolution.",
    .build = ts_build,
    .free  = ts_free,
    .screen= ts_screen,
};
