/*
 * registry.h - the three built-in scenes.
 */
#ifndef REGISTRY_H
#define REGISTRY_H

#include "scene.h"

int                 scene_plugin_count(void);
const ScenePlugin  *scene_plugin_at(int i);
const ScenePlugin  *scene_plugin_by_id(const char *id);
/* also accepts a sub-scenario id (e.g. "kessler", "brians-brain") */
const ScenePlugin  *scene_plugin_by_scenario(const char *id, int *scenario_out);

#endif /* REGISTRY_H */
