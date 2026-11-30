/*
 * reaction_chemistry/data_structures/brute_force.c - O(n^2) baseline.
 */
#include "scenes/reaction_chemistry.h"

static void *cb_build(void *state) { (void)state; return (void *)1; }
static void  cb_free(void *impl)   { (void)impl; }

static size_t cb_screen(void *impl, void *state, void *ud)
{
    (void)impl; (void)ud;
    ChemState *s = (ChemState *)state;
    double r2 = s->reaction_dist * s->reaction_dist;
    size_t checks = 0;

    for (size_t i = 0; i < s->n; i++) {
        const ChemP *pi = &s->p[i];
        for (size_t j = i + 1; j < s->n; j++) {
            const ChemP *pj = &s->p[j];
            double dx = pj->x - pi->x;
            double dy = pj->y - pi->y;
            double dz = pj->z - pi->z;
            double d2 = dx * dx + dy * dy + dz * dz;
            checks++;
            if (d2 <= r2) chem_emit_pair(s, i, j);
        }
    }
    return checks;
}

const StrategyVTable chem_brute_vtable = {
    .name  = "brute_force",
    .label = "BRUTE FORCE",
    .cx    = "O(n^2)",
    .desc  = "Checks every pair. Simple baseline. Cheap to build, expensive as n grows.",
    .build = cb_build,
    .free  = cb_free,
    .screen= cb_screen,
};
