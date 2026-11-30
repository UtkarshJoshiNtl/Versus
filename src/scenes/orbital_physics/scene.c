/*
 * orbital_physics/scene.c - gravity scene plugin.
 *
 * Sub-scenarios (trimmed essentials):
 *   close-encounter : 2 shells, periodic passes
 *   debris-field    : 3000 objects, sparse events
 *   kessler         : 15000 objects, the scaling test
 */
#include "scenes/orbital_physics.h"
#include "rng.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

#define PI 3.14159265358979323846

/* ------------------------------------------------------------ scenarios -- */

typedef struct {
    const char *id;
    const char *label;
    const char *desc;
    size_t       count;
    int          remove_on_collision;
    double       collision_dist;
    double       threshold;
} OrbitalScenario;

static const OrbitalScenario g_scenarios[] = {
    { "close-encounter", "CLOSE ENCOUNTER", "2 SHELLS, PERIODIC PASSES",
      2,     0, 0.010, 0.060 },
    { "debris-field",    "DEBRIS FIELD",    "3000 OBJECTS, SPARSE EVENTS",
      3000,  0, 0.004, 0.022 },
    { "kessler",         "KESSLER SYNDROME","15000 OBJECTS, THE SCALING TEST",
      15000, 0, 0.004, 0.014 },
};

#define N_SCEN (int)(sizeof(g_scenarios) / sizeof(g_scenarios[0]))

static const OrbitalScenario *scen(int i)
{
    return &g_scenarios[i < 0 ? 0 : (i >= N_SCEN ? N_SCEN - 1 : i)];
}

/* ------------------------------------------------------------ world gen -- */

static Vec3 g_pos, g_vel;

/* Circular Keplerian orbit state; velocity tangential, magnitude sqrt(mu/r). */
static void orbit_state(double r, double inc, double node, double phase, double mu)
{
    double c = cos(phase), s = sin(phase);
    Vec3 p = v3(r * c, r * s, 0.0);
    double vmag = sqrt(mu / r);
    Vec3 vv = v3(-vmag * s, vmag * c, 0.0);

    double ci = cos(inc), si = sin(inc);
    Vec3 p1 = v3(p.x, p.y * ci - p.z * si, p.y * si + p.z * ci);
    Vec3 v1 = v3(vv.x, vv.y * ci - vv.z * si, vv.y * si + vv.z * ci);

    double cn = cos(node), sn = sin(node);
    g_pos = v3(p1.x * cn - p1.y * sn, p1.x * sn + p1.y * cn, p1.z);
    g_vel = v3(v1.x * cn - v1.y * sn, v1.x * sn + v1.y * cn, v1.z);
}

static Object *make_object(size_t id, Vec3 pos, Vec3 vel, double radius)
{
    Object *o = (Object *)malloc(sizeof(Object));
    if (!o) return NULL;
    o->id = id;
    o->pos = pos;
    o->vel = vel;
    o->radius = radius;
    o->node = NULL;
    o->flag = 0;
    return o;
}

static void add_orbit(Catalog *c, size_t *id, double r, double inc, double node,
                      double phase, double mu, double radius)
{
    orbit_state(r, inc, node, phase, mu);
    Object *o = make_object((*id)++, g_pos, g_vel, radius);
    if (o) catalog_push_back(c, o);
}

static void build_catalog(Catalog *c, int scenario, double mu, unsigned long seed)
{
    const OrbitalScenario *s = scen(scenario);
    Rng rng;
    rng_seed(&rng, (uint64_t)seed);
    size_t id = 0;
    const double br = 0.004;

    if (strcmp(s->id, "close-encounter") == 0) {
        add_orbit(c, &id, 1.000, 0.0,  0.0, 0.0,  mu, br);
        add_orbit(c, &id, 1.030, 0.10, 0.0, PI,  mu, br);
        return;
    }
    if (strcmp(s->id, "debris-field") == 0) {
        for (size_t i = 0; i < s->count; i++)
            add_orbit(c, &id, rng_range(&rng, 0.90, 1.35),
                      rng_range(&rng, -0.50, 0.50),
                      rng_range(&rng, 0, 2 * PI),
                      rng_range(&rng, 0, 2 * PI), mu, br);
        return;
    }
    /* kessler */
    for (size_t i = 0; i < s->count; i++)
        add_orbit(c, &id, rng_range(&rng, 0.85, 1.45),
                  rng_range(&rng, -0.60, 0.60),
                  rng_range(&rng, 0, 2 * PI),
                  rng_range(&rng, 0, 2 * PI), mu, br);
}

/* --------------------------------------------------------------- physics -- */

/* semi-implicit Euler around a central point mass */
static void gravity_step(Catalog *c, double dt, double mu)
{
    for (CatalogNode *n = c->head; n; n = n->next) {
        Object *o = n->obj;
        double r2 = v3len2(o->pos);
        double r  = r2 > 1e-12 ? sqrt(r2) : 1e-6;
        double inv = mu / (r2 * r);
        o->vel = v3sub(o->vel, v3scale(o->pos, inv * dt));
        o->pos = v3add(o->pos, v3scale(o->vel, dt));
    }
}

/* ------------------------------------------------------------- lifecycle -- */

static void state_defaults(OrbitalState *s, int scenario)
{
    const OrbitalScenario *sc = scen(scenario);
    s->mu = 1.0;
    s->dt = 0.010;
    s->threshold = sc->threshold;
    s->collision_dist = sc->collision_dist;
    s->remove_on_collision = sc->remove_on_collision;
    s->yaw = 0.0;
    s->steps = 0;
    s->conj_total = 0;
    s->coll_total = 0;
    s->work_last = 0;
    s->nvis = 0;
}

static void *orbital_create(int scenario, unsigned long seed)
{
    OrbitalState *s = (OrbitalState *)calloc(1, sizeof(OrbitalState));
    if (!s) return NULL;
    catalog_init(&s->cat);
    state_defaults(s, scenario);
    build_catalog(&s->cat, scenario, s->mu, seed);
    return s;
}

static void orbital_destroy(void *state)
{
    OrbitalState *s = (OrbitalState *)state;
    if (!s) return;
    for (CatalogNode *n = s->cat.head; n; n = n->next)
        free(n->obj);
    catalog_free(&s->cat);
    free(s);
}

static void orbital_reset(void *state, int scenario, unsigned long seed)
{
    OrbitalState *s = (OrbitalState *)state;
    for (CatalogNode *n = s->cat.head; n; n = n->next)
        free(n->obj);
    catalog_init(&s->cat);
    state_defaults(s, scenario);
    build_catalog(&s->cat, scenario, s->mu, seed);
}

/* ----------------------------------------------------------------- step --- */

/* shared pair sink: classify, flag, record for render + collision removal.
 * ud is the OrbitalState itself. */
int orbital_report_pair(Object *a, Object *b, double d2, void *ud)
{
    OrbitalState *s = (OrbitalState *)ud;
    int collision = d2 <= s->collision_dist * s->collision_dist;

    a->flag = collision ? 2 : (a->flag ? a->flag : 1);
    b->flag = collision ? 2 : (b->flag ? b->flag : 1);

    s->conj_total++;
    if (collision) s->coll_total++;

    if (s->nvis < ORB_VIS_CAP) {
        s->vis[s->nvis].a = a;
        s->vis[s->nvis].b = b;
        s->vis[s->nvis].collision = collision;
        s->nvis++;
    }
    return 1;
}

static void orbital_step(void *state, const StrategyVTable *strat, double dt)
{
    (void)dt;
    OrbitalState *s = (OrbitalState *)state;

    gravity_step(&s->cat, s->dt, s->mu);

    for (CatalogNode *n = s->cat.head; n; n = n->next)
        n->obj->flag = 0;
    s->nvis = 0;

    void *impl = strat->build(state);
    size_t work = strat->screen(impl, state, state);
    strat->free(impl);
    s->work_last = work;

    if (s->remove_on_collision) {
        for (size_t i = 0; i < s->nvis; i++) {
            if (!s->vis[i].collision) continue;
            Object *a = s->vis[i].a;
            Object *b = s->vis[i].b;
            if (a->node) { catalog_remove(&s->cat, (CatalogNode *)a->node); free(a); }
            if (b->node) { catalog_remove(&s->cat, (CatalogNode *)b->node); free(b); }
        }
    }
    s->steps++;
}

/* --------------------------------------------------------------- render --- */

#define ORB_SCALE 112.0
#define ORB_EARTH_R 16

typedef struct { double px, py, depth; Object *o; } OrbDraw;

static void orb_project(double x, double y, double z, double cx, double cy,
                        double yaw, double *sx, double *sy, double *depth)
{
    double cyw = cos(yaw), syw = sin(yaw);
    double cp = cos(0.34), sp = sin(0.34);
    double x1 =  x * cyw + z * syw;
    double z1 = -x * syw + z * cyw;
    double y2 =  y * cp - z1 * sp;
    double z2 =  y * sp + z1 * cp;
    *sx = cx + x1 * ORB_SCALE;
    *sy = cy - y2 * ORB_SCALE;
    *depth = z2;
}

static int orb_cmp_far(const void *A, const void *B)
{
    const OrbDraw *a = (const OrbDraw *)A, *b = (const OrbDraw *)B;
    return (a->depth > b->depth) - (a->depth < b->depth);
}

static void orb_earth(RenderTarget *rt, int cx, int cy)
{
    /* radial gradient approximated by concentric discs, edge -> core */
    static const unsigned char edge[3] = { 34, 190, 128 };
    static const unsigned char core[3] = { 12,  46,  92 };
    for (int r = ORB_EARTH_R; r >= 1; r--) {
        double t = (double)r / ORB_EARTH_R;
        unsigned char cr = (unsigned char)(core[0] + (edge[0] - core[0]) * t);
        unsigned char cg = (unsigned char)(core[1] + (edge[1] - core[1]) * t);
        unsigned char cb = (unsigned char)(core[2] + (edge[2] - core[2]) * t);
        rt_disc(rt, cx, cy, r, cr, cg, cb);
    }
    for (int a = 0; a < 360; a += 4) {
        double t = a * 0.017453292519943295;
        rt_set(rt, cx + (int)(cos(t) * ORB_EARTH_R),
                  cy + (int)(sin(t) * ORB_EARTH_R), 150, 235, 190);
    }
}

static OrbDraw *g_drawbuf;
static size_t   g_drawcap;

static void orbital_render(void *state, RenderTarget *rt)
{
    OrbitalState *s = (OrbitalState *)state;
    s->yaw += 0.0035;

    rt_clear(rt, 6, 8, 14);
    int cx = rt->w / 2, cy = rt->h / 2;

    size_t n = s->cat.count;
    if (n > g_drawcap) {
        free(g_drawbuf);
        g_drawcap = n + 1024;
        g_drawbuf = (OrbDraw *)malloc(g_drawcap * sizeof(OrbDraw));
    }
    if (!g_drawbuf) return;

    size_t m = 0;
    for (CatalogNode *it = s->cat.head; it; it = it->next) {
        Object *o = it->obj;
        OrbDraw *d = &g_drawbuf[m++];
        d->o = o;
        orb_project(o->pos.x, o->pos.y, o->pos.z, cx, cy, s->yaw,
                    &d->px, &d->py, &d->depth);
    }
    qsort(g_drawbuf, m, sizeof(OrbDraw), orb_cmp_far);

    int drew_earth = 0;
    for (size_t i = 0; i < m; i++) {
        if (!drew_earth && g_drawbuf[i].depth <= 0.0) {
            orb_earth(rt, cx, cy);
            drew_earth = 1;
        }
        double dx = g_drawbuf[i].px - cx, dy = g_drawbuf[i].py - cy;
        int far_side = (g_drawbuf[i].depth > 0.0);
        if (far_side && dx * dx + dy * dy < (double)((ORB_EARTH_R - 2) * (ORB_EARTH_R - 2)))
            continue;

        unsigned char r = 150, g = 170, b = 190;
        int rad = 2;
        if (g_drawbuf[i].o->flag == 1) { r = 255; g = 72;  b = 72;  rad = 3; }
        if (g_drawbuf[i].o->flag == 2) { r = 255; g = 215; b = 40;  rad = 3; }
        rt_disc(rt, (int)g_drawbuf[i].px, (int)g_drawbuf[i].py, rad, r, g, b);
    }
    if (!drew_earth) orb_earth(rt, cx, cy);

    for (size_t i = 0; i < s->nvis; i++) {
        double ax, ay, ad, bx, by, bd;
        Object *a = s->vis[i].a, *b = s->vis[i].b;
        orb_project(a->pos.x, a->pos.y, a->pos.z, cx, cy, s->yaw, &ax, &ay, &ad);
        orb_project(b->pos.x, b->pos.y, b->pos.z, cx, cy, s->yaw, &bx, &by, &bd);
        if (s->vis[i].collision)
            rt_line(rt, (int)ax, (int)ay, (int)bx, (int)by, 255, 215, 40);
        else
            rt_line(rt, (int)ax, (int)ay, (int)bx, (int)by, 245, 90, 90);
    }
}

/* ------------------------------------------------------------ params etc -- */

static int orbital_param_count(void) { return 3; }
static const char *orbital_param_name(int i)
{
    static const char *names[] = { "dt", "threshold", "mu" };
    return names[i];
}
static const char *orbital_param_desc(int i)
{
    static const char *descs[] = {
        "SIMULATION TIMESTEP (SECONDS PER STEP)",
        "CONJUNCTION DISTANCE - PAIRS CLOSER THAN THIS ARE REPORTED",
        "CENTRAL BODY GRAVITY CONSTANT"
    };
    return descs[i];
}
static double orbital_param_min(int i)
{
    static const double v[] = { 0.001, 0.002, 0.1 };
    return v[i];
}
static double orbital_param_max(int i)
{
    static const double v[] = { 0.050, 0.200, 5.0 };
    return v[i];
}
static double orbital_param_step(int i)
{
    static const double v[] = { 0.001, 0.002, 0.1 };
    return v[i];
}
static double orbital_param_get(void *state, int i)
{
    OrbitalState *s = (OrbitalState *)state;
    switch (i) {
        case 0: return s->dt;
        case 1: return s->threshold;
        default: return s->mu;
    }
}
static void orbital_param_set(void *state, int i, double v)
{
    OrbitalState *s = (OrbitalState *)state;
    switch (i) {
        case 0: if (v > 0) s->dt = v; break;
        case 1: if (v > 0) s->threshold = v; break;
        default: if (v > 0) s->mu = v; break;
    }
}

static unsigned long orbital_stat_steps(void *state)
{
    return ((OrbitalState *)state)->steps;
}
static unsigned long orbital_stat_events(void *state)
{
    return ((OrbitalState *)state)->conj_total;
}
static size_t orbital_stat_work(void *state)
{
    return ((OrbitalState *)state)->work_last;
}

static unsigned long orbital_hash(void *state)
{
    OrbitalState *s = (OrbitalState *)state;
    unsigned long long h = 1469598103934665603ULL;
    for (CatalogNode *n = s->cat.head; n; n = n->next) {
        Object *o = n->obj;
        const unsigned char *p = (const unsigned char *)&o->pos;
        for (size_t i = 0; i < sizeof(Vec3); i++) {
            h ^= p[i];
            h *= 1099511628211ULL;
        }
    }
    h ^= (unsigned long)s->steps;
    h *= 1099511628211ULL;
    return (unsigned long)(h ^ (h >> 32));
}

/* --------------------------------------------------------------- plugin --- */

static int orbital_scenario_count(void) { return N_SCEN; }
static const char *orbital_scenario_id(int i)    { return scen(i)->id; }
static const char *orbital_scenario_label(int i) { return scen(i)->label; }
static const char *orbital_scenario_desc(int i)  { return scen(i)->desc; }

static int orbital_strategy_count(void) { return 3; }
static const StrategyVTable *orbital_strategy(int i)
{
    static const StrategyVTable *v[] = {
        &orbital_kd_vtable, &orbital_spatial_hash_vtable, &orbital_brute_vtable
    };
    return v[i < 0 ? 0 : (i > 2 ? 2 : i)];
}
static const StrategyVTable *orbital_strategy_by_name(const char *name)
{
    for (int i = 0; i < 3; i++)
        if (strcmp(orbital_strategy(i)->name, name) == 0) return orbital_strategy(i);
    return NULL;
}

const ScenePlugin orbital_plugin = {
    .id = "orbital_physics",
    .name = "ORBITAL PHYSICS",
    .desc = "GRAVITY ORBITS, CONJUNCTION SCREENING",
    .scenario_count = orbital_scenario_count,
    .scenario_id = orbital_scenario_id,
    .scenario_label = orbital_scenario_label,
    .scenario_desc = orbital_scenario_desc,
    .create = orbital_create,
    .destroy = orbital_destroy,
    .reset = orbital_reset,
    .strategy_count = orbital_strategy_count,
    .strategy = orbital_strategy,
    .strategy_by_name = orbital_strategy_by_name,
    .param_count = orbital_param_count,
    .param_name = orbital_param_name,
    .param_desc = orbital_param_desc,
    .param_min = orbital_param_min,
    .param_max = orbital_param_max,
    .param_step = orbital_param_step,
    .param_get = orbital_param_get,
    .param_set = orbital_param_set,
    .step = orbital_step,
    .render = orbital_render,
    .steps_per_frame = 6,
    .stat_steps = orbital_stat_steps,
    .stat_events = orbital_stat_events,
    .stat_work = orbital_stat_work,
    .work_unit = "checks",
    .state_hash = orbital_hash,
};
