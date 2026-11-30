/*
 * gui.h - platform GUI entry point (Win32 only; SDL removed).
 *
 * The GUI drives two Sim panels. It owns scene/scenario selection UI and
 * calls back into main.c when the selection changes so main can rebuild
 * the Sim objects.
 */
#ifndef GUI_H
#define GUI_H

#include "simulation.h"

typedef struct {
    double      budget_ms;    /* per-panel compute budget per frame */
    int         max_frames;   /* 0 = run until closed */

    /* initial selection (indices into registry / scene scenarios) */
    int         scene_idx;
    int         scenario_idx;
    const char *engine_left;  /* strategy names; NULL = scene default */
    const char *engine_right;

    /* Reset button: rebuild both panels with current selection + seed */
    void      (*on_reset)(void *ud);
    void       *reset_ud;

    /* Scene knob / scenario combo changed: rebuild both panels.
     * scene_idx/scenario_idx are the NEW selection. */
    void      (*on_rebuild)(int scene_idx, int scenario_idx, void *ud);
    void       *rebuild_ud;
} GuiOptions;

/* Returns 0 on clean exit, non-zero if the UI could not be created. */
int gui_run(Sim *left, Sim *right, const GuiOptions *opt);

#endif /* GUI_H */
