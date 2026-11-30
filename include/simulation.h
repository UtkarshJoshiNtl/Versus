/*
 * simulation.h - one harness panel: scene state + one strategy + timing.
 *
 * A Sim is scene-agnostic: it owns a ScenePlugin state and the name of the
 * strategy currently driving it. sim_step times scene->step and records the
 * wall-clock screening cost; the GUI runs panels under a per-frame budget so
 * a faster structure simply completes more steps.
 */
#ifndef SIMULATION_H
#define SIMULATION_H

#include "scene.h"

typedef struct {
    const ScenePlugin *scene;
    void              *state;
    const StrategyVTable *strat;
    int                strat_idx;   /* index into scene->strategy(), survives scene switches */
    int                scenario;
    unsigned long      seed;

    double             screen_ms_last;
    double             screen_ms_total;
    size_t             work_last;
} Sim;

void sim_init(Sim *s, const ScenePlugin *scene, int scenario,
              const char *strat_name, unsigned long seed);
void sim_free(Sim *s);

/* Rebuild state + strategy (Reset button, scene/scenario switch). */
void sim_reset(Sim *s, const ScenePlugin *scene, int scenario,
               const char *strat_name, unsigned long seed);

void sim_set_strategy(Sim *s, const char *strat_name);
void sim_set_param(Sim *s, int idx, double v);

/* Advance one step; updates timing + work counters. */
void sim_step(Sim *s);

#endif /* SIMULATION_H */
