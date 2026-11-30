/*
 * scene.h - scene plugin interface for the Versus comparison harness.
 *
 * A scene is a self-contained "find close pairs / find active cells"
 * workload: it owns its state, its sub-scenarios, its tunables, its
 * stepper and its renderer. Each scene also owns three spatial
 * structures (strategies) that produce IDENTICAL evolution; only the
 * cost of finding the work differs. The shared harness (simulation.c)
 * times scene->step and compares panels live; --bench compares fixed
 * step counts.
 *
 * Rendering is software-only: scenes draw into a top-down RGB24
 * RenderTarget. The Win32 GUI blits it; nothing here knows about HDC.
 */
#ifndef SCENE_H
#define SCENE_H

#include <stddef.h>

/* ------------------------------------------------------------ render target */

typedef struct {
    unsigned char *px;      /* top-down RGB24, stride bytes per row */
    int             w, h;
    int             stride;
} RenderTarget;

static inline void rt_set(RenderTarget *rt, int x, int y,
                          unsigned char r, unsigned char g, unsigned char b)
{
    if (x < 0 || y < 0 || x >= rt->w || y >= rt->h) return;
    unsigned char *p = rt->px + (size_t)y * (size_t)rt->stride + (size_t)x * 3;
    p[0] = r; p[1] = g; p[2] = b;
}

static inline void rt_hline(RenderTarget *rt, int x0, int x1, int y,
                            unsigned char r, unsigned char g, unsigned char b)
{
    if (y < 0 || y >= rt->h) return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x0 < 0) x0 = 0;
    if (x1 >= rt->w) x1 = rt->w - 1;
    unsigned char *p = rt->px + (size_t)y * (size_t)rt->stride + (size_t)x0 * 3;
    for (int x = x0; x <= x1; x++, p += 3) { p[0] = r; p[1] = g; p[2] = b; }
}

static inline void rt_vline(RenderTarget *rt, int x, int y0, int y1,
                            unsigned char r, unsigned char g, unsigned char b)
{
    if (x < 0 || x >= rt->w) return;
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    if (y0 < 0) y0 = 0;
    if (y1 >= rt->h) y1 = rt->h - 1;
    unsigned char *p = rt->px + (size_t)y0 * (size_t)rt->stride + (size_t)x * 3;
    for (int y = y0; y <= y1; y++, p += (size_t)rt->stride) { p[0] = r; p[1] = g; p[2] = b; }
}

static inline void rt_rect(RenderTarget *rt, int x0, int y0, int x1, int y1,
                           unsigned char r, unsigned char g, unsigned char b)
{
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y++) rt_hline(rt, x0, x1, y, r, g, b);
}

static inline void rt_disc(RenderTarget *rt, int cx, int cy, int rad,
                           unsigned char r, unsigned char g, unsigned char b)
{
    int r2 = rad * rad;
    for (int dy = -rad; dy <= rad; dy++) {
        int y = cy + dy;
        if (y < 0 || y >= rt->h) continue;
        int dx = 0;
        while (dx * dx + dy * dy <= r2) dx++;
        dx--;
        rt_hline(rt, cx - dx, cx + dx, y, r, g, b);
    }
}

static inline void rt_clear(RenderTarget *rt, unsigned char r, unsigned char g, unsigned char b)
{
    for (int y = 0; y < rt->h; y++)
        rt_hline(rt, 0, rt->w - 1, y, r, g, b);
}

static inline void rt_line(RenderTarget *rt, int x0, int y0, int x1, int y1,
                           unsigned char r, unsigned char g, unsigned char b)
{
    int dx = x1 - x0, dy = y1 - y0;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    int err = ax - ay;
    for (;;) {
        rt_set(rt, x0, y0, r, g, b);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -ay) { err -= ay; x0 += sx; }
        if (e2 <  ax) { err += ax; y0 += sy; }
    }
}

/* ------------------------------------------------------------- strategies */

/*
 * One spatial structure. build/screen/free are called once per step by the
 * scene's step function; `ud` is scene-defined (thresholds, output buffers).
 * screen returns the number of work units performed (distance checks for
 * pair scenes, cells visited for the CA scene) for the stats line.
 */
typedef struct StrategyVTable {
    const char *name;    /* short id for CLI (--engine-left kd) */
    const char *label;   /* display name in pickers */
    const char *cx;      /* complexity hint for panel captions */
    const char *desc;    /* tooltip text */
    void *(*build)(void *state);
    void  (*free)(void *impl);
    size_t (*screen)(void *impl, void *state, void *ud);
} StrategyVTable;

/* ----------------------------------------------------------------- plugin */

typedef struct ScenePlugin {
    const char *id;
    const char *name;
    const char *desc;

    /* sub-scenarios */
    int          (*scenario_count)(void);
    const char  *(*scenario_id)(int i);
    const char  *(*scenario_label)(int i);
    const char  *(*scenario_desc)(int i);

    /* state lifecycle (deterministic: same seed -> identical evolution) */
    void *(*create)(int scenario, unsigned long seed);
    void  (*destroy)(void *state);
    void  (*reset)(void *state, int scenario, unsigned long seed);

    /* strategies */
    int                    (*strategy_count)(void);
    const StrategyVTable  *(*strategy)(int i);
    const StrategyVTable  *(*strategy_by_name)(const char *name);

    /* tunables (0..n); both panels share the same values */
    int          (*param_count)(void);
    const char  *(*param_name)(int i);
    const char  *(*param_desc)(int i);   /* human-readable explanation */
    double       (*param_min)(int i);
    double       (*param_max)(int i);
    double       (*param_step)(int i);
    double       (*param_get)(void *state, int i);
    void         (*param_set)(void *state, int i, double v);

    /* one simulation step through the given strategy */
    void (*step)(void *state, const StrategyVTable *strat, double dt);

    /* software render into rt (rt->w x rt->h) */
    void (*render)(void *state, RenderTarget *rt);

    /* GUI pacing hint: max sim steps per panel per frame at 1x speed.
     * 0 = unlimited (budget-bound only). Keeps cheap scenes watchable. */
    int steps_per_frame;

    /* stats for the panel readout */
    unsigned long (*stat_steps)(void *state);
    unsigned long (*stat_events)(void *state);   /* pairs / reactions / changed cells */
    size_t         (*stat_work)(void *state);    /* last-step work units */
    const char    *work_unit;                    /* e.g. "cells", "checks" */
    unsigned long  (*state_hash)(void *state);   /* parity check for --bench */
} ScenePlugin;

#endif /* SCENE_H */
