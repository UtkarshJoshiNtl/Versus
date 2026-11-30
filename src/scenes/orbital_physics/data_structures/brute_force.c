/*
 * orbital_physics/data_structures/brute_force.c - O(n^2) baseline.
 */
#include "scenes/orbital_physics.h"

static void *bf_build(void *state) { (void)state; return (void *)1; }
static void  bf_free(void *impl)   { (void)impl; }

static size_t bf_screen(void *impl, void *state, void *ud)
{
    (void)impl; (void)ud;
    OrbitalState *s = (OrbitalState *)state;
    const double r2 = s->threshold * s->threshold;
    size_t checks = 0;

    for (const CatalogNode *a = s->cat.head; a; a = a->next) {
        for (const CatalogNode *b = a->next; b; b = b->next) {
            double d2 = v3len2(v3sub(a->obj->pos, b->obj->pos));
            checks++;
            if (d2 <= r2)
                orbital_report_pair(a->obj, b->obj, d2, s);
        }
    }
    return checks;
}

const StrategyVTable orbital_brute_vtable = {
    .name  = "brute_force",
    .label = "BRUTE FORCE",
    .cx    = "O(n^2)",
    .desc  = "Checks every pair. Simple baseline. Cheap to build, expensive as n grows.",
    .build = bf_build,
    .free  = bf_free,
    .screen= bf_screen,
};
