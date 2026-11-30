/*
 * registry.c - the three built-in scenes.
 */
#include "registry.h"
#include "scenes/orbital_physics.h"
#include "scenes/cellular_biology.h"
#include "scenes/reaction_chemistry.h"

#include <string.h>

static const ScenePlugin *const g_plugins[] = {
    &orbital_plugin,
    &biology_plugin,
    &chemistry_plugin,
};

#define N_PLUGINS (int)(sizeof(g_plugins) / sizeof(g_plugins[0]))

int scene_plugin_count(void) { return N_PLUGINS; }

const ScenePlugin *scene_plugin_at(int i)
{
    if (i < 0 || i >= N_PLUGINS) return NULL;
    return g_plugins[i];
}

const ScenePlugin *scene_plugin_by_id(const char *id)
{
    if (!id) return NULL;
    for (int i = 0; i < N_PLUGINS; i++)
        if (strcmp(g_plugins[i]->id, id) == 0) return g_plugins[i];
    return NULL;
}

const ScenePlugin *scene_plugin_by_scenario(const char *id, int *scenario_out)
{
    if (!id) return NULL;
    for (int i = 0; i < N_PLUGINS; i++) {
        const ScenePlugin *p = g_plugins[i];
        for (int j = 0; j < p->scenario_count(); j++) {
            if (strcmp(p->scenario_id(j), id) == 0) {
                if (scenario_out) *scenario_out = j;
                return p;
            }
        }
    }
    return NULL;
}
