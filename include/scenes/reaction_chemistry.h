/*
 * reaction_chemistry.h - reactive particle scene.
 *
 * Particles of species A and B drift in a bounded box; pairs within the
 * reaction distance react A+B -> C and release energy (rendered as glow).
 * The three strategies are pair-finding structures; the scene resolves the
 * union of candidate pairs in canonical order so evolution is identical.
 */
#ifndef REACTION_CHEMISTRY_H
#define REACTION_CHEMISTRY_H

#include "scene.h"

enum { CHEM_A = 0, CHEM_B = 1, CHEM_C = 2 };

typedef struct {
    double x, y, z;
    double vx, vy, vz;
    int    species;
    double glow;          /* decays each step; C products start hot */
} ChemP;

typedef struct {
    unsigned int a, b;    /* canonical: a < b (particle indices) */
} ChemPair;

typedef struct {
    ChemP          *p;
    size_t          n, cap;
    double          dt;
    double          reaction_dist;
    double          bound;          /* box half-extent */

    unsigned long   steps;
    unsigned long   reactions;
    size_t          work_last;      /* distance checks, last step */
    size_t          pairs_last;

    ChemPair       *pairs;
    size_t          pairs_n, pairs_cap;
    unsigned char  *spent;          /* scratch, cap bytes */
} ChemState;

extern const ScenePlugin chemistry_plugin;

extern const StrategyVTable chem_cell_list_vtable;
extern const StrategyVTable chem_sweep_vtable;
extern const StrategyVTable chem_brute_vtable;

/* strategies call this for every candidate pair within reaction_dist */
void chem_emit_pair(ChemState *s, size_t i, size_t j);

#endif /* REACTION_CHEMISTRY_H */
