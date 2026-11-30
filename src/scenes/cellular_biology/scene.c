/*
 * cellular_biology/scene.c - CA world plugin.
 *
 * Sub-scenarios: brians-brain, growth-decay, highlife. Synchronous update:
 * next[] starts as a copy of cur[], visited cells are recomputed from cur[]
 * neighbourhoods, unvisited cells keep their state (provably unchanged).
 */
#include "scenes/cellular_biology.h"
#include "rng.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ scenarios -- */

typedef struct {
    const char *id;
    const char *label;
    const char *desc;
    int          rule;
} BioScenario;

static const BioScenario g_scenarios[] = {
    { "brians-brain", "BRIAN'S BRAIN", "3-STATE CA, REFRACTORY RECOVERY", BIO_RULE_BRIANS },
    { "growth-decay", "GROWTH-DECAY",   "ENERGY FIELD, EXPANDING FRONTS",  BIO_RULE_GROWTH },
    { "highlife",     "HI-LIFE",        "LIFE VARIANT B36/S23",            BIO_RULE_HILIFE },
};

#define N_SCEN (int)(sizeof(g_scenarios) / sizeof(g_scenarios[0]))

static const BioScenario *scen(int i)
{
    return &g_scenarios[i < 0 ? 0 : (i >= N_SCEN ? N_SCEN - 1 : i)];
}

/* ------------------------------------------------------------ world gen -- */

static void bio_seed(BioState *s, int rule, unsigned long seed)
{
    Rng rng;
    rng_seed(&rng, (uint64_t)seed);
    memset(s->cur, 0, BIO_N);

    if (rule == BIO_RULE_BRIANS) {
        for (int i = 0; i < BIO_N; i++)
            s->cur[i] = (rng_double(&rng) < 0.15) ? BIO_ALIVE : BIO_DEAD;
    } else if (rule == BIO_RULE_GROWTH) {
        /* scattered energy blobs so fronts have somewhere to grow from */
        for (int b = 0; b < 48; b++) {
            int cx = (int)rng_range(&rng, 8, BIO_W - 8);
            int cy = (int)rng_range(&rng, 8, BIO_H - 8);
            int rad = (int)rng_range(&rng, 3, 9);
            int energy = 1 + (int)(rng_double(&rng) * 3.0);
            for (int dy = -rad; dy <= rad; dy++)
                for (int dx = -rad; dx <= rad; dx++) {
                    if (dx * dx + dy * dy > rad * rad) continue;
                    int x = cx + dx, y = cy + dy;
                    if (x < 0 || y < 0 || x >= BIO_W || y >= BIO_H) continue;
                    s->cur[y * BIO_W + x] = (unsigned char)energy;
                }
        }
    } else {
        for (int i = 0; i < BIO_N; i++)
            s->cur[i] = (rng_double(&rng) < 0.30) ? BIO_ALIVE : BIO_DEAD;
    }
}

/* ------------------------------------------------------------- lifecycle -- */

static void *bio_create(int scenario, unsigned long seed)
{
    BioState *s = (BioState *)calloc(1, sizeof(BioState));
    if (!s) return NULL;
    s->cur = (unsigned char *)malloc(BIO_N);
    s->next = (unsigned char *)malloc(BIO_N);
    s->dirty = (unsigned char *)calloc(BIO_N, 1);
    s->dirty_next = (unsigned char *)calloc(BIO_N, 1);
    s->visit = (int *)malloc(BIO_N * sizeof(int));
    s->visit_cap = BIO_N;
    if (!s->cur || !s->next || !s->dirty || !s->dirty_next || !s->visit) {
        free(s->cur); free(s->next); free(s->dirty);
        free(s->dirty_next); free(s->visit); free(s);
        return NULL;
    }
    s->rule = scen(scenario)->rule;
    bio_seed(s, s->rule, seed);
    /* first generation must visit everything */
    memset(s->dirty, 1, BIO_N);
    return s;
}

static void bio_destroy(void *state)
{
    BioState *s = (BioState *)state;
    if (!s) return;
    free(s->cur); free(s->next); free(s->dirty);
    free(s->dirty_next); free(s->visit);
    free(s);
}

static void bio_reset(void *state, int scenario, unsigned long seed)
{
    BioState *s = (BioState *)state;
    s->rule = scen(scenario)->rule;
    s->steps = 0;
    s->events = 0;
    s->work_last = 0;
    s->changed_last = 0;
    s->visit_n = 0;
    bio_seed(s, s->rule, seed);
    memset(s->dirty, 1, BIO_N);
    memset(s->dirty_next, 0, BIO_N);
}

/* ----------------------------------------------------------------- rules -- */

static int bio_count8(const unsigned char *g, int x, int y, int rule)
{
    int n = 0;
    for (int dy = -1; dy <= 1; dy++) {
        int yy = y + dy;
        if (yy < 0 || yy >= BIO_H) continue;
        for (int dx = -1; dx <= 1; dx++) {
            if (!dx && !dy) continue;
            int xx = x + dx;
            if (xx < 0 || xx >= BIO_W) continue;
            unsigned char v = g[yy * BIO_W + xx];
            /* growth-decay stores energy 1..3: any nonzero counts as alive.
             * brians/highlife use 0/1/2 where only ALIVE(1) counts. */
            if (rule == BIO_RULE_GROWTH ? (v != BIO_DEAD) : (v == BIO_ALIVE)) n++;
        }
    }
    return n;
}

static unsigned char bio_rule(const BioState *s, int x, int y)
{
    int i = y * BIO_W + x;
    int c = bio_count8(s->cur, x, y, s->rule);
    unsigned char v = s->cur[i];

    if (s->rule == BIO_RULE_BRIANS) {
        if (v == BIO_ALIVE)   return BIO_REFRAC;
        if (v == BIO_REFRAC)  return BIO_DEAD;
        return (c == 2) ? BIO_ALIVE : BIO_DEAD;
    }
    if (s->rule == BIO_RULE_GROWTH) {
        /* energy field: grows where neighbours exist, decays in isolation */
        if (c >= 1) {
            unsigned char nv = (unsigned char)(v + 1);
            return nv > 3 ? (unsigned char)3 : nv;
        }
        return v > 0 ? (unsigned char)(v - 1) : (unsigned char)0;
    }
    /* HI-LIFE: B36/S23 */
    if (v == BIO_ALIVE)
        return (c == 2 || c == 3) ? BIO_ALIVE : BIO_DEAD;
    return (c == 3 || c == 6) ? BIO_ALIVE : BIO_DEAD;
}

/* ----------------------------------------------------------------- step --- */

static void bio_mark_dirty3(BioState *s, int x, int y)
{
    for (int dy = -1; dy <= 1; dy++) {
        int yy = y + dy;
        if (yy < 0 || yy >= BIO_H) continue;
        for (int dx = -1; dx <= 1; dx++) {
            int xx = x + dx;
            if (xx < 0 || xx >= BIO_W) continue;
            s->dirty_next[yy * BIO_W + xx] = 1;
        }
    }
}

static void bio_step(void *state, const StrategyVTable *strat, double dt)
{
    (void)dt;
    BioState *s = (BioState *)state;
    s->visit_n = 0;

    void *impl = strat->build(state);
    size_t work = strat->screen(impl, state, state);
    strat->free(impl);
    s->work_last = work;

    /* synchronous update: next[] = cur[] copy, then recompute visited cells */
    memcpy(s->next, s->cur, BIO_N);
    memset(s->dirty_next, 0, BIO_N);

    size_t changed = 0;
    for (size_t k = 0; k < s->visit_n; k++) {
        int idx = s->visit[k];
        int x = idx % BIO_W, y = idx / BIO_W;
        unsigned char nv = bio_rule(s, x, y);
        s->next[idx] = nv;
        if (nv != s->cur[idx]) {
            changed++;
            bio_mark_dirty3(s, x, y);
        }
    }

    unsigned char *tc = s->cur; s->cur = s->next; s->next = tc;
    unsigned char *td = s->dirty; s->dirty = s->dirty_next; s->dirty_next = td;

    s->changed_last = changed;
    s->events += changed;
    s->steps++;
}

/* --------------------------------------------------------------- render --- */

static void bio_render(void *state, RenderTarget *rt)
{
    BioState *s = (BioState *)state;
    rt_clear(rt, 5, 7, 12);

    /* nearest-cell sampling: each output pixel maps to one CA cell */
    for (int py = 0; py < rt->h; py++) {
        int cy = py * BIO_H / rt->h;
        unsigned char *row = rt->px + (size_t)py * (size_t)rt->stride;
        const unsigned char *crow = s->cur + (size_t)cy * BIO_W;
        for (int px = 0; px < rt->w; px++) {
            int cx = px * BIO_W / rt->w;
            unsigned char v = crow[cx];
            unsigned char r, g, b;
            if (s->rule == BIO_RULE_GROWTH) {
                /* energy 0..3 -> dim teal ramp */
                r = (unsigned char)(10 + v * 18);
                g = (unsigned char)(30 + v * 60);
                b = (unsigned char)(40 + v * 55);
            } else if (s->rule == BIO_RULE_BRIANS) {
                if (v == BIO_ALIVE)      { r = 130; g = 255; b = 140; }
                else if (v == BIO_REFRAC) { r = 45;  g = 95;  b = 60;  }
                else                     { r = 8;   g = 12;  b = 18;  }
            } else {
                if (v == BIO_ALIVE) { r = 235; g = 220; b = 90; }
                else                { r = 10;  g = 14;  b = 20;  }
            }
            unsigned char *p = row + (size_t)px * 3;
            p[0] = r; p[1] = g; p[2] = b;
        }
    }
}

/* ------------------------------------------------------------ params etc -- */

static int bio_param_count(void) { return 0; }
static const char *bio_param_name(int i) { (void)i; return ""; }
static const char *bio_param_desc(int i) { (void)i; return ""; }
static double bio_param_min(int i)  { (void)i; return 0; }
static double bio_param_max(int i)  { (void)i; return 0; }
static double bio_param_step(int i) { (void)i; return 0; }
static double bio_param_get(void *state, int i) { (void)state; (void)i; return 0; }
static void bio_param_set(void *state, int i, double v) { (void)state; (void)i; (void)v; }

static unsigned long bio_stat_steps(void *state)
{
    return ((BioState *)state)->steps;
}
static unsigned long bio_stat_events(void *state)
{
    return ((BioState *)state)->events;
}
static size_t bio_stat_work(void *state)
{
    return ((BioState *)state)->work_last;
}

static unsigned long bio_hash(void *state)
{
    BioState *s = (BioState *)state;
    unsigned long long h = 1469598103934665603ULL;
    for (int i = 0; i < BIO_N; i++) {
        h ^= s->cur[i];
        h *= 1099511628211ULL;
    }
    h ^= (unsigned long)s->steps;
    h *= 1099511628211ULL;
    return (unsigned long)(h ^ (h >> 32));
}

/* --------------------------------------------------------------- plugin --- */

static int bio_scenario_count(void) { return N_SCEN; }
static const char *bio_scenario_id(int i)    { return scen(i)->id; }
static const char *bio_scenario_label(int i) { return scen(i)->label; }
static const char *bio_scenario_desc(int i)  { return scen(i)->desc; }

static int bio_strategy_count(void) { return 3; }
static const StrategyVTable *bio_strategy(int i)
{
    static const StrategyVTable *v[] = {
        &bio_frontier_vtable, &bio_tile_vtable, &bio_brute_vtable
    };
    return v[i < 0 ? 0 : (i > 2 ? 2 : i)];
}
static const StrategyVTable *bio_strategy_by_name(const char *name)
{
    for (int i = 0; i < 3; i++)
        if (strcmp(bio_strategy(i)->name, name) == 0) return bio_strategy(i);
    return NULL;
}

const ScenePlugin biology_plugin = {
    .id = "cellular_biology",
    .name = "CELLULAR BIOLOGY",
    .desc = "2D CELLULAR AUTOMATA, FRONTIER TRACKING",
    .scenario_count = bio_scenario_count,
    .scenario_id = bio_scenario_id,
    .scenario_label = bio_scenario_label,
    .scenario_desc = bio_scenario_desc,
    .create = bio_create,
    .destroy = bio_destroy,
    .reset = bio_reset,
    .strategy_count = bio_strategy_count,
    .strategy = bio_strategy,
    .strategy_by_name = bio_strategy_by_name,
    .param_count = bio_param_count,
    .param_name = bio_param_name,
    .param_desc = bio_param_desc,
    .param_min = bio_param_min,
    .param_max = bio_param_max,
    .param_step = bio_param_step,
    .param_get = bio_param_get,
    .param_set = bio_param_set,
    .step = bio_step,
    .render = bio_render,
    .steps_per_frame = 2,
    .stat_steps = bio_stat_steps,
    .stat_events = bio_stat_events,
    .stat_work = bio_stat_work,
    .work_unit = "cells",
    .state_hash = bio_hash,
};
