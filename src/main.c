/* main.c - Versus driver: scene harness, Win32 GUI + headless benchmark */
#include "registry.h"
#include "simulation.h"
#include "gui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int streq(const char *a, const char *b) { return strcmp(a, b) == 0; }

static void usage(const char *prog)
{
    printf(
        "Versus - scene comparison harness\n"
        "usage: %s [options]\n"
        "  --scene <id|index>   scene id, sub-scenario id, or index\n"
        "                       (default: run all scenes in --bench)\n"
        "  --list-scenes        print scenes + sub-scenarios and exit\n"
        "  --scenario <id>      sub-scenario within --scene\n"
        "  --seed <n>           RNG seed (default 12345)\n"
        "  --engine-left <e>    left panel strategy (scene default)\n"
        "  --engine-right <e>   right panel strategy (scene default)\n"
        "  --<param> <v>        scene tunable, e.g. --dt 0.02 --threshold 0.05\n"
        "  --budget <ms>        per-panel compute budget per frame (default 10)\n"
        "  --frames <n>         quit after n frames (default 0 = until closed)\n"
        "  --bench              headless benchmark instead of the window\n"
        "  --steps <n>          steps per scenario in benchmark (default 400)\n"
        "  --shot <prefix>      headless render: write <prefix>.ppm (or\n"
        "                       <prefix>_NN.ppm sequence) instead of GUI\n"
        "  --shot-frames <n>    frames to capture (default 1)\n"
        "  --shot-every <n>     steps between captures (default 10)\n"
        "  (in the window: ESC quits, SPACE pauses)\n",
        prog);
}

static void list_scenes(void)
{
    printf("scenes:\n");
    for (int i = 0; i < scene_plugin_count(); i++) {
        const ScenePlugin *p = scene_plugin_at(i);
        printf("  [%d] %-18s %s\n", i, p->id, p->desc);
        for (int j = 0; j < p->scenario_count(); j++)
            printf("      %-18s %s\n", p->scenario_id(j), p->scenario_desc(j));
        printf("      strategies:");
        for (int k = 0; k < p->strategy_count(); k++)
            printf(" %s", p->strategy(k)->name);
        printf("\n");
        if (p->param_count() > 0) {
            printf("      params:");
            for (int k = 0; k < p->param_count(); k++)
                printf(" %s", p->param_name(k));
            printf("\n");
        }
    }
}

/* ------------------------------------------------------------------ bench */

static void bench_one(const ScenePlugin *scene, int scenario,
                      const char *sname_l, const char *sname_r,
                      unsigned long seed, size_t steps)
{
    Sim l, r;
    sim_init(&l, scene, scenario, sname_l, seed);
    sim_init(&r, scene, scenario, sname_r, seed);

    for (size_t i = 0; i < steps; i++) {
        sim_step(&l);
        sim_step(&r);
    }

    double l_ms = l.screen_ms_total, r_ms = r.screen_ms_total;
    double speed = l_ms > 0.0 ? r_ms / l_ms : 0.0;
    unsigned long lh = scene->state_hash(l.state);
    unsigned long rh = scene->state_hash(r.state);
    int parity = (scene->stat_events(l.state) == scene->stat_events(r.state)) &&
                 (lh == rh);

    printf("  %-16s %-16s %-14s vs %-14s steps=%-6lu events=%-8lu work=%-8zu  %8.2f / %9.2f ms  x%6.1f  %s\n",
           scene->id, scene->scenario_id(scenario),
           l.strat->name, r.strat->name,
           (unsigned long)steps,
           scene->stat_events(l.state),
           l.work_last,
           l_ms, r_ms, speed,
           parity ? "PARITY OK" : "PARITY MISMATCH");

    sim_free(&l);
    sim_free(&r);
}

static int run_bench(const ScenePlugin *only_scene, int only_scenario,
                     const char *sname_l, const char *sname_r,
                     unsigned long seed, size_t steps)
{
    printf("\nVersus benchmark  (same evolution expected; timing differs)\n\n");
    int first = 1;
    for (int i = 0; i < scene_plugin_count(); i++) {
        const ScenePlugin *p = scene_plugin_at(i);
        if (only_scene && p != only_scene) continue;
        for (int j = 0; j < p->scenario_count(); j++) {
            if (only_scene && only_scenario >= 0 && j != only_scenario) continue;
            const char *sl = sname_l ? sname_l : p->strategy(0)->name;
            const char *sr = sname_r ? sname_r : p->strategy(p->strategy_count() - 1)->name;
            if (first) {
                printf("  engines: %s vs %s (per scene)\n\n", sl, sr);
                first = 0;
            }
            bench_one(p, j, sl, sr, seed, steps);
        }
    }
    printf("\n");
    return 0;
}

/* ------------------------------------------------------------------- shot */

static void write_ppm(const char *path, const unsigned char *px, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    fwrite(px, 1, (size_t)w * h * 3, f);
    fclose(f);
}

/* Render both panels side by side after `warmup` steps; with frames>1 keep
 * capturing every `every` steps. PPM output - convert with any tool. */
static int run_shot(const char *prefix, const ScenePlugin *scene, int scenario,
                    const char *sl, const char *sr, unsigned long seed,
                    size_t warmup, int frames, int every,
                    const char **pnames, const double *pvals, int np)
{
    Sim l, r;
    sim_init(&l, scene, scenario, sl, seed);
    sim_init(&r, scene, scenario, sr, seed);
    for (int i = 0; i < np; i++)
        for (int k = 0; k < scene->param_count(); k++)
            if (streq(pnames[i], scene->param_name(k))) {
                sim_set_param(&l, k, pvals[i]);
                sim_set_param(&r, k, pvals[i]);
            }

    const int PW = 560, PH = 360;
    const int W = PW * 2, H = PH;
    unsigned char *buf = (unsigned char *)calloc((size_t)W * H * 3, 1);
    if (!buf) { sim_free(&l); sim_free(&r); return 1; }

    size_t total = warmup + (size_t)(frames > 1 ? frames * every : 0);
    int cap = 0;
    for (size_t t = 0; t < total; t++) {
        sim_step(&l);
        sim_step(&r);
        int shoot = (frames <= 1)
            ? (t + 1 == warmup)
            : (t >= warmup && ((t - warmup) % (size_t)every == 0) && cap < frames);
        if (!shoot) continue;

        memset(buf, 0, (size_t)W * H * 3);
        RenderTarget rtl, rtr;
        rtl.px = buf;            rtl.w = PW; rtl.h = PH; rtl.stride = W * 3;
        rtr.px = buf + (size_t)PW * 3; rtr.w = PW; rtr.h = PH; rtr.stride = W * 3;
        scene->render(l.state, &rtl);
        scene->render(r.state, &rtr);

        char path[600];
        if (frames > 1) snprintf(path, sizeof path, "%s_%02d.ppm", prefix, cap);
        else            snprintf(path, sizeof path, "%s.ppm", prefix);
        write_ppm(path, buf, W, H);
        cap++;
        if (frames <= 1) break;
    }
    free(buf);
    sim_free(&l);
    sim_free(&r);
    return 0;
}

/* ------------------------------------------------------------------- main */

#ifdef _WIN32
typedef struct {
    Sim         *l, *r;
    int          scene_idx, scenario_idx;
    unsigned long seed;
} ResetCtx;

static void do_reset(void *ud)
{
    ResetCtx *c = (ResetCtx *)ud;
    const ScenePlugin *p = scene_plugin_at(c->scene_idx);
    /* preserve strategy INDEX across scenes: names differ per scene, so a
     * name lookup would silently fall back to strategy 0 on both panels */
    int li = c->l->strat_idx, ri = c->r->strat_idx;
    if (li < 0 || li >= p->strategy_count()) li = 0;
    if (ri < 0 || ri >= p->strategy_count()) ri = p->strategy_count() - 1;
    sim_reset(c->l, p, c->scenario_idx, p->strategy(li)->name, c->seed);
    sim_reset(c->r, p, c->scenario_idx, p->strategy(ri)->name, c->seed);
}

static void do_rebuild(int scene_idx, int scenario_idx, void *ud)
{
    ResetCtx *c = (ResetCtx *)ud;
    c->scene_idx = scene_idx;
    c->scenario_idx = scenario_idx;
    do_reset(c);
}
#endif /* _WIN32 */

int main(int argc, char **argv)
{
    const char *scene_id = NULL;
    const char *scenario_id = NULL;
    unsigned long seed = 12345;
    double budget = 10.0;
    int frames = 0, bench = 0;
    size_t steps = 400;
    const char *eng_left = NULL, *eng_right = NULL;
    const char *shot_prefix = NULL;
    int shot_frames = 1, shot_every = 10;

    /* param overrides collected as --name value, applied after scene resolve */
    const char *param_name[16];
    double      param_val[16];
    int         n_params = 0;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if      (streq(a, "--help") || streq(a, "-h")) { usage(argv[0]); return 0; }
        else if (streq(a, "--list-scenes"))            { list_scenes(); return 0; }
        else if (streq(a, "--bench"))                  { bench = 1; }
        else {
            const char *v = (i + 1 < argc) ? argv[++i] : NULL;
            if      (streq(a, "--scene") && v)     { scene_id = v; }
            else if (streq(a, "--scenario") && v)  { scenario_id = v; }
            else if (streq(a, "--seed") && v)      { seed = strtoul(v, NULL, 10); }
            else if (streq(a, "--engine-left") && v)  { eng_left = v; }
            else if (streq(a, "--engine-right") && v) { eng_right = v; }
            else if (streq(a, "--budget") && v)    { budget = atof(v); }
            else if (streq(a, "--frames") && v)    { frames = atoi(v); }
            else if (streq(a, "--steps") && v)     { steps = (size_t)strtoul(v, NULL, 10); }
            else if (streq(a, "--shot") && v)      { shot_prefix = v; }
            else if (streq(a, "--shot-frames") && v) { shot_frames = atoi(v); }
            else if (streq(a, "--shot-every") && v)  { shot_every = atoi(v); }
            else if (a[0] == '-' && a[1] == '-' && v && n_params < 16) {
                param_name[n_params] = a + 2;
                param_val[n_params] = atof(v);
                n_params++;
            }
            else { fprintf(stderr, "unknown or incomplete option: %s\n\n", a); usage(argv[0]); return 2; }
        }
    }

    /* resolve scene + scenario */
    const ScenePlugin *scene = NULL;
    int scene_idx = -1, scenario_idx = -1;

    if (scene_id) {
        scene = scene_plugin_by_id(scene_id);
        if (scene) {
            for (int i = 0; i < scene_plugin_count(); i++)
                if (scene_plugin_at(i) == scene) scene_idx = i;
        } else {
            int si = -1;
            scene = scene_plugin_by_scenario(scene_id, &si);
            if (scene) {
                scenario_idx = si;
                for (int i = 0; i < scene_plugin_count(); i++)
                    if (scene_plugin_at(i) == scene) scene_idx = i;
            }
        }
        if (!scene) {
            char *end = NULL;
            long idx = strtol(scene_id, &end, 10);
            if (end && *end == '\0') {
                scene = scene_plugin_at((int)idx);
                if (scene) scene_idx = (int)idx;
            }
        }
        if (!scene) { fprintf(stderr, "no such scene: %s\n", scene_id); list_scenes(); return 2; }
    }

    if (scenario_id && scene) {
        for (int j = 0; j < scene->scenario_count(); j++)
            if (streq(scene->scenario_id(j), scenario_id)) scenario_idx = j;
        if (scenario_idx < 0) {
            fprintf(stderr, "no such scenario '%s' in scene %s\n",
                    scenario_id, scene->id);
            return 2;
        }
    }

    if (bench)
        return run_bench(scene, scenario_idx, eng_left, eng_right, seed, steps);

    if (shot_prefix) {
        if (!scene) { scene = scene_plugin_at(0); scene_idx = 0; }
        if (scenario_idx < 0) scenario_idx = 0;
        const char *sl = eng_left  ? eng_left  : scene->strategy(0)->name;
        const char *sr = eng_right ? eng_right : scene->strategy(scene->strategy_count() - 1)->name;
        return run_shot(shot_prefix, scene, scenario_idx, sl, sr, seed,
                        steps, shot_frames, shot_every,
                        param_name, param_val, n_params);
    }

#ifndef _WIN32
    (void)budget; (void)frames; (void)scene_idx; (void)n_params;
    (void)param_name; (void)param_val;
    fprintf(stderr, "GUI requires Windows; use --bench for headless runs.\n");
    return 2;
#else
    if (!scene) { scene = scene_plugin_at(0); scene_idx = 0; }
    if (scenario_idx < 0) scenario_idx = 0;

    Sim left, right;
    sim_init(&left,  scene, scenario_idx, eng_left  ? eng_left  : scene->strategy(0)->name, seed);
    sim_init(&right, scene, scenario_idx, eng_right ? eng_right : scene->strategy(scene->strategy_count() - 1)->name, seed);

    /* apply --param overrides to both panels */
    for (int i = 0; i < n_params; i++) {
        for (int k = 0; k < scene->param_count(); k++) {
            if (streq(param_name[i], scene->param_name(k))) {
                sim_set_param(&left, k, param_val[i]);
                sim_set_param(&right, k, param_val[i]);
            }
        }
    }

    GuiOptions opt;
    memset(&opt, 0, sizeof opt);
    opt.budget_ms = budget;
    opt.max_frames = frames;
    opt.scene_idx = scene_idx;
    opt.scenario_idx = scenario_idx;
    opt.engine_left = left.strat ? left.strat->name : NULL;
    opt.engine_right = right.strat ? right.strat->name : NULL;

    ResetCtx rctx = { &left, &right, scene_idx, scenario_idx, seed };
    opt.on_reset = do_reset;
    opt.reset_ud = &rctx;
    opt.on_rebuild = do_rebuild;
    opt.rebuild_ud = &rctx;

    printf("scene=%s scenario=%s  engines=%s vs %s\n",
           scene->id, scene->scenario_id(scenario_idx),
           left.strat ? left.strat->name : "?",
           right.strat ? right.strat->name : "?");

    int rc = gui_run(&left, &right, &opt);

    sim_free(&left);
    sim_free(&right);
    return rc;
#endif
}
