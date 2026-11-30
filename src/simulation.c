/*
 * simulation.c - scene-agnostic harness panel.
 */
#include "simulation.h"

#include <time.h>
#include <string.h>

static double now_ms(void)
{
    return (double)clock() * 1000.0 / (double)CLOCKS_PER_SEC;
}

static int strat_index_of(const ScenePlugin *scene, const char *name)
{
    if (name) {
        for (int i = 0; i < scene->strategy_count(); i++)
            if (strcmp(scene->strategy(i)->name, name) == 0) return i;
    }
    return 0;
}

void sim_init(Sim *s, const ScenePlugin *scene, int scenario,
              const char *strat_name, unsigned long seed)
{
    s->scene = scene;
    s->state = NULL;
    s->strat = NULL;
    s->strat_idx = 0;
    s->scenario = scenario;
    s->seed = seed;
    s->screen_ms_last = 0.0;
    s->screen_ms_total = 0.0;
    s->work_last = 0;
    sim_reset(s, scene, scenario, strat_name, seed);
}

void sim_reset(Sim *s, const ScenePlugin *scene, int scenario,
               const char *strat_name, unsigned long seed)
{
    if (s->state && s->scene) s->scene->destroy(s->state);
    s->scene = scene;
    s->scenario = scenario;
    s->seed = seed;
    s->state = scene->create(scenario, seed);
    s->strat_idx = strat_index_of(scene, strat_name);
    s->strat = scene->strategy(s->strat_idx);
    s->screen_ms_last = 0.0;
    s->screen_ms_total = 0.0;
    s->work_last = 0;
}

void sim_free(Sim *s)
{
    if (s->state && s->scene) s->scene->destroy(s->state);
    s->state = NULL;
    s->strat = NULL;
}

void sim_set_strategy(Sim *s, const char *strat_name)
{
    int idx = strat_index_of(s->scene, strat_name);
    s->strat_idx = idx;
    s->strat = s->scene->strategy(idx);
}

void sim_set_param(Sim *s, int idx, double v)
{
    if (s->state && idx >= 0 && idx < s->scene->param_count())
        s->scene->param_set(s->state, idx, v);
}

void sim_step(Sim *s)
{
    if (!s->state || !s->strat) return;
    double t0 = now_ms();
    s->scene->step(s->state, s->strat, 0.0);
    double ms = now_ms() - t0;
    s->screen_ms_last = ms;
    s->screen_ms_total += ms;
    s->work_last = s->scene->stat_work(s->state);
}
