/*
 * reaction_chemistry/scene.c - reactive particle plugin.
 *
 * Sub-scenarios: mix (equal A/B), fuel-rich (2:1 A:B), dense-core (small box,
 * many particles). Reactions resolve in canonical pair order so every
 * strategy produces identical evolution regardless of enumeration order.
 */
#include "scenes/reaction_chemistry.h"
#include "rng.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ------------------------------------------------------------ scenarios -- */

typedef struct {
    const char *id;
    const char *label;
    const char *desc;
    size_t       count;
    double       bound;
    double       reaction_dist;
    double       a_frac;      /* fraction of particles that are species A */
} ChemScenario;

static const ChemScenario g_scenarios[] = {
    { "mix",       "REACTION MIX",   "500 PARTICLES, A:B = 1:1",   500,  1.00, 0.030, 0.50 },
    { "fuel-rich", "FUEL RICH",      "800 PARTICLES, A:B = 2:1",   800,  1.00, 0.030, 0.67 },
    { "dense-core","DENSE CORE",     "1200 PARTICLES, TIGHT BOX",  1200, 0.60, 0.030, 0.50 },
};

#define N_SCEN (int)(sizeof(g_scenarios) / sizeof(g_scenarios[0]))

static const ChemScenario *scen(int i)
{
    return &g_scenarios[i < 0 ? 0 : (i >= N_SCEN ? N_SCEN - 1 : i)];
}

/* ------------------------------------------------------------- lifecycle -- */

static int chem_reserve(ChemState *s, size_t cap)
{
    if (cap <= s->cap) return 1;
    size_t nc = s->cap ? s->cap : 256;
    while (nc < cap) nc *= 2;
    ChemP *np = (ChemP *)realloc(s->p, nc * sizeof(ChemP));
    unsigned char *ns = (unsigned char *)realloc(s->spent, nc);
    if (!np || !ns) { free(np); free(ns); return 0; }
    s->p = np;
    s->spent = ns;
    s->cap = nc;
    return 1;
}

static int chem_reserve_pairs(ChemState *s, size_t cap)
{
    if (cap <= s->pairs_cap) return 1;
    size_t nc = s->pairs_cap ? s->pairs_cap : 1024;
    while (nc < cap) nc *= 2;
    ChemPair *np = (ChemPair *)realloc(s->pairs, nc * sizeof(ChemPair));
    if (!np) return 0;
    s->pairs = np;
    s->pairs_cap = nc;
    return 1;
}

static void chem_seed(ChemState *s, int scenario, unsigned long seed)
{
    const ChemScenario *sc = scen(scenario);
    Rng rng;
    rng_seed(&rng, (uint64_t)seed);
    s->n = 0;
    chem_reserve(s, sc->count + 64);
    for (size_t i = 0; i < sc->count; i++) {
        ChemP *p = &s->p[s->n++];
        p->x = rng_range(&rng, -sc->bound, sc->bound);
        p->y = rng_range(&rng, -sc->bound, sc->bound);
        p->z = rng_range(&rng, -sc->bound * 0.4, sc->bound * 0.4);
        p->vx = rng_range(&rng, -0.15, 0.15);
        p->vy = rng_range(&rng, -0.15, 0.15);
        p->vz = rng_range(&rng, -0.05, 0.05);
        p->species = (rng_double(&rng) < sc->a_frac) ? CHEM_A : CHEM_B;
        p->glow = 0.0;
    }
}

static void *chem_create(int scenario, unsigned long seed)
{
    ChemState *s = (ChemState *)calloc(1, sizeof(ChemState));
    if (!s) return NULL;
    const ChemScenario *sc = scen(scenario);
    s->dt = 0.010;
    s->reaction_dist = sc->reaction_dist;
    s->bound = sc->bound;
    chem_seed(s, scenario, seed);
    return s;
}

static void chem_destroy(void *state)
{
    ChemState *s = (ChemState *)state;
    if (!s) return;
    free(s->p);
    free(s->pairs);
    free(s->spent);
    free(s);
}

static void chem_reset(void *state, int scenario, unsigned long seed)
{
    ChemState *s = (ChemState *)state;
    const ChemScenario *sc = scen(scenario);
    s->dt = 0.010;
    s->reaction_dist = sc->reaction_dist;
    s->bound = sc->bound;
    s->steps = 0;
    s->reactions = 0;
    s->work_last = 0;
    s->pairs_last = 0;
    s->pairs_n = 0;
    chem_seed(s, scenario, seed);
}

/* ------------------------------------------------------------- pair sink -- */

void chem_emit_pair(ChemState *s, size_t i, size_t j)
{
    if (i == j) return;
    if (i > j) { size_t t = i; i = j; j = t; }
    if (!chem_reserve_pairs(s, s->pairs_n + 1)) return;
    s->pairs[s->pairs_n].a = (unsigned int)i;
    s->pairs[s->pairs_n].b = (unsigned int)j;
    s->pairs_n++;
}

static int chem_pair_cmp(const void *A, const void *B)
{
    const ChemPair *a = (const ChemPair *)A, *b = (const ChemPair *)B;
    if (a->a != b->a) return a->a < b->a ? -1 : 1;
    if (a->b != b->b) return a->b < b->b ? -1 : 1;
    return 0;
}

/* --------------------------------------------------------------- step ---- */

static void chem_drift(ChemState *s)
{
    double b = s->bound;
    for (size_t i = 0; i < s->n; i++) {
        ChemP *p = &s->p[i];
        p->x += p->vx * s->dt;
        p->y += p->vy * s->dt;
        p->z += p->vz * s->dt;
        if (p->x >  b) p->x = -b; else if (p->x < -b) p->x =  b;
        if (p->y >  b) p->y = -b; else if (p->y < -b) p->y =  b;
        if (p->z >  b * 0.4) p->z = -b * 0.4; else if (p->z < -b * 0.4) p->z = b * 0.4;
        p->glow *= 0.97;
    }
}

static void chem_resolve(ChemState *s)
{
    if (s->pairs_n == 0) return;
    qsort(s->pairs, s->pairs_n, sizeof(ChemPair), chem_pair_cmp);
    memset(s->spent, 0, s->n);

    for (size_t k = 0; k < s->pairs_n; k++) {
        size_t i = s->pairs[k].a, j = s->pairs[k].b;
        if (i >= s->n || j >= s->n) continue;
        if (s->spent[i] || s->spent[j]) continue;
        ChemP *a = &s->p[i], *b = &s->p[j];
        /* only A+B reacts; everything else is just a close pass */
        int is_ab = (a->species == CHEM_A && b->species == CHEM_B) ||
                    (a->species == CHEM_B && b->species == CHEM_A);
        if (!is_ab) continue;
        /* product C takes the lower index; the other particle is consumed */
        ChemP *prod = (i < j) ? a : b;
        ChemP *dead = (i < j) ? b : a;
        prod->species = CHEM_C;
        prod->glow = 1.0;
        prod->vx += (dead->vx - prod->vx) * 0.5;
        prod->vy += (dead->vy - prod->vy) * 0.5;
        prod->vz += (dead->vz - prod->vz) * 0.5;
        s->spent[(i < j) ? j : i] = 1;
        s->reactions++;
    }

    /* stable compaction: preserve order so indices stay deterministic */
    size_t w = 0;
    for (size_t i = 0; i < s->n; i++) {
        if (!s->spent[i]) {
            if (w != i) s->p[w] = s->p[i];
            w++;
        }
    }
    s->n = w;
}

static void chem_step(void *state, const StrategyVTable *strat, double dt)
{
    (void)dt;
    ChemState *s = (ChemState *)state;

    chem_drift(s);
    s->pairs_n = 0;

    void *impl = strat->build(state);
    size_t checks = strat->screen(impl, state, state);
    strat->free(impl);
    s->work_last = checks;
    s->pairs_last = s->pairs_n;

    chem_resolve(s);
    s->steps++;
}

/* --------------------------------------------------------------- render --- */

static void chem_render(void *state, RenderTarget *rt)
{
    ChemState *s = (ChemState *)state;
    rt_clear(rt, 6, 8, 14);

    double b = s->bound > 0 ? s->bound : 1.0;
    double cx = rt->w * 0.5, cy = rt->h * 0.5;
    double scale = (rt->w < rt->h ? rt->w : rt->h) * 0.46 / b;

    for (size_t i = 0; i < s->n; i++) {
        ChemP *p = &s->p[i];
        /* orthographic-ish: x -> px, y -> py, z -> brightness offset */
        int px = (int)(cx + p->x * scale);
        int py = (int)(cy - p->y * scale);
        int lift = (int)(p->z * scale * 0.15);

        unsigned char r, g, b;
        int rad = 2;
        if (p->species == CHEM_A)      { r = 80;  g = 220; b = 255; }
        else if (p->species == CHEM_B) { r = 255; g = 160; b = 60;  }
        else {
            r = 255; g = 240; b = 160;
            rad = 3;
        }
        /* glow halo for fresh products */
        if (p->glow > 0.05) {
            int gr = rad + (int)(p->glow * 5.0);
            rt_disc(rt, px, py - lift, gr,
                    (unsigned char)(r / 3), (unsigned char)(g / 3), (unsigned char)(b / 3));
        }
        rt_disc(rt, px, py - lift, rad, r, g, b);
    }
}

/* ------------------------------------------------------------ params etc -- */

static int chem_param_count(void) { return 2; }
static const char *chem_param_name(int i)
{
    static const char *names[] = { "dt", "reaction_dist" };
    return names[i];
}
static const char *chem_param_desc(int i)
{
    static const char *descs[] = {
        "SIMULATION TIMESTEP (SECONDS PER STEP)",
        "REACTION RADIUS - A AND B PARTICLES CLOSER THAN THIS REACT"
    };
    return descs[i];
}
static double chem_param_min(int i)
{
    static const double v[] = { 0.001, 0.005 };
    return v[i];
}
static double chem_param_max(int i)
{
    static const double v[] = { 0.050, 0.150 };
    return v[i];
}
static double chem_param_step(int i)
{
    static const double v[] = { 0.001, 0.005 };
    return v[i];
}
static double chem_param_get(void *state, int i)
{
    ChemState *s = (ChemState *)state;
    return i == 0 ? s->dt : s->reaction_dist;
}
static void chem_param_set(void *state, int i, double v)
{
    ChemState *s = (ChemState *)state;
    if (i == 0) { if (v > 0) s->dt = v; }
    else        { if (v > 0) s->reaction_dist = v; }
}

static unsigned long chem_stat_steps(void *state)
{
    return ((ChemState *)state)->steps;
}
static unsigned long chem_stat_events(void *state)
{
    return ((ChemState *)state)->reactions;
}
static size_t chem_stat_work(void *state)
{
    return ((ChemState *)state)->work_last;
}

static unsigned long chem_hash(void *state)
{
    ChemState *s = (ChemState *)state;
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < s->n; i++) {
        const unsigned char *p = (const unsigned char *)&s->p[i].x;
        for (size_t k = 0; k < 3 * sizeof(double); k++) {
            h ^= p[k];
            h *= 1099511628211ULL;
        }
        h ^= (unsigned long)s->p[i].species;
        h *= 1099511628211ULL;
    }
    h ^= (unsigned long)s->steps;
    h *= 1099511628211ULL;
    return (unsigned long)(h ^ (h >> 32));
}

/* --------------------------------------------------------------- plugin --- */

static int chem_scenario_count(void) { return N_SCEN; }
static const char *chem_scenario_id(int i)    { return scen(i)->id; }
static const char *chem_scenario_label(int i) { return scen(i)->label; }
static const char *chem_scenario_desc(int i)  { return scen(i)->desc; }

static int chem_strategy_count(void) { return 3; }
static const StrategyVTable *chem_strategy(int i)
{
    static const StrategyVTable *v[] = {
        &chem_cell_list_vtable, &chem_sweep_vtable, &chem_brute_vtable
    };
    return v[i < 0 ? 0 : (i > 2 ? 2 : i)];
}
static const StrategyVTable *chem_strategy_by_name(const char *name)
{
    for (int i = 0; i < 3; i++)
        if (strcmp(chem_strategy(i)->name, name) == 0) return chem_strategy(i);
    return NULL;
}

const ScenePlugin chemistry_plugin = {
    .id = "reaction_chemistry",
    .name = "REACTION CHEMISTRY",
    .desc = "PARTICLE REACTIONS A+B->C, COLLISION SCREENING",
    .scenario_count = chem_scenario_count,
    .scenario_id = chem_scenario_id,
    .scenario_label = chem_scenario_label,
    .scenario_desc = chem_scenario_desc,
    .create = chem_create,
    .destroy = chem_destroy,
    .reset = chem_reset,
    .strategy_count = chem_strategy_count,
    .strategy = chem_strategy,
    .strategy_by_name = chem_strategy_by_name,
    .param_count = chem_param_count,
    .param_name = chem_param_name,
    .param_desc = chem_param_desc,
    .param_min = chem_param_min,
    .param_max = chem_param_max,
    .param_step = chem_param_step,
    .param_get = chem_param_get,
    .param_set = chem_param_set,
    .step = chem_step,
    .render = chem_render,
    .steps_per_frame = 6,
    .stat_steps = chem_stat_steps,
    .stat_events = chem_stat_events,
    .stat_work = chem_stat_work,
    .work_unit = "checks",
    .state_hash = chem_hash,
};
