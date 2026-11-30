/*
 * cellular_biology.h - cellular automaton scene.
 *
 * A 2D CA world (Brian's Brain / growth-decay / Hi-Life). The "screening"
 * question is WHICH CELLS need updating this generation: dormant regions
 * provably cannot change, so the three strategies differ only in how much
 * of the grid they visit. All three produce identical evolution.
 *
 * dirty[] marks cells whose Moore neighbourhood contains a cell that changed
 * last generation - exactly the set that can possibly change next generation.
 */
#ifndef CELLULAR_BIOLOGY_H
#define CELLULAR_BIOLOGY_H

#include "scene.h"

enum { BIO_DEAD = 0, BIO_ALIVE = 1, BIO_REFRAC = 2 };

enum { BIO_RULE_BRIANS = 0, BIO_RULE_GROWTH = 1, BIO_RULE_HILIFE = 2 };

#define BIO_W 160
#define BIO_H 160
#define BIO_N (BIO_W * BIO_H)

typedef struct {
    int           rule;
    unsigned char *cur, *next;       /* BIO_N each */
    unsigned char *dirty, *dirty_next;
    int           *visit;            /* scratch list filled by strategies */
    size_t         visit_n, visit_cap;

    unsigned long steps;             /* generations */
    unsigned long events;            /* cumulative changed cells */
    size_t        work_last;         /* cells visited, last gen */
    size_t        changed_last;
} BioState;

extern const ScenePlugin biology_plugin;

extern const StrategyVTable bio_frontier_vtable;
extern const StrategyVTable bio_tile_vtable;
extern const StrategyVTable bio_brute_vtable;

#endif /* CELLULAR_BIOLOGY_H */
