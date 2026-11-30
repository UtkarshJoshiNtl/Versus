/*
 * orbital_physics.h - gravity scene: satellites + debris around a central body.
 *
 * State is a Catalog of Objects (shared versus.h type). The three strategies
 * are pair-screening structures; the scene maps their pair callback onto
 * conjunction/collision bookkeeping. Sub-scenarios: close-encounter,
 * debris-field, kessler.
 */
#ifndef ORBITAL_PHYSICS_H
#define ORBITAL_PHYSICS_H

#include "scenes/orbital_physics/catalog.h"
#include "scene.h"

#define ORB_VIS_CAP 8192

typedef struct {
    Object *a;
    Object *b;
    int     collision;
} OrbitalPair;

typedef struct {
    Catalog      cat;
    double       mu;
    double       dt;
    double       threshold;       /* conjunction distance */
    double       collision_dist;  /* contact distance */
    int          remove_on_collision;
    double       yaw;             /* render-only spin */

    unsigned long steps;
    unsigned long conj_total;
    unsigned long coll_total;
    size_t        work_last;      /* distance checks, last step */

    size_t        nvis;
    OrbitalPair   vis[ORB_VIS_CAP];
} OrbitalState;

extern const ScenePlugin orbital_plugin;

/* strategy vtables (defined under data_structures/) */
extern const StrategyVTable orbital_kd_vtable;
extern const StrategyVTable orbital_spatial_hash_vtable;
extern const StrategyVTable orbital_brute_vtable;

/* pair sink used by every orbital strategy; ud is the OrbitalState itself */
int orbital_report_pair(Object *a, Object *b, double d2, void *ud);

#endif /* ORBITAL_PHYSICS_H */
