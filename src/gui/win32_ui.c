/*
 * win32_ui.c - native Windows front-end.
 *
 * Standard Win32 controls and theme: buttons, trackbar speed selector,
 * combos, status bar, tooltips. The only custom-drawn control is the
 * rotary scene knob. All simulation logic lives in simulation.c / scenes.
 */
#ifdef _WIN32

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "gui.h"
#include "registry.h"

#define TIMER_ID    1
#define ID_START    1001
#define ID_STOP     1002
#define ID_RESET    1003
#define ID_SCENARIO 1010
#define ID_ENGL     1020
#define ID_ENGR     1021
#define ID_KNOB     1030
#define ID_SPEED    1040
#define ID_SPEEDVAL 1041
#define ID_PARAMM   1100   /* minus buttons: ID_PARAMM + i*4 */
#define ID_PARAMV   1101   /* value statics:  ID_PARAMV + i*4 */
#define ID_PARAMP   1102   /* plus buttons:  ID_PARAMP + i*4 */
#define ID_PARAMN   1103   /* name statics:  ID_PARAMN + i*4 */

#define MAX_PARAMS 3
#define SPEED_STEPS 7
static const double g_speed_mult[SPEED_STEPS] = { 0.1, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 };

/* ---- application state --------------------------------------------------- */

typedef struct {
    Sim              *sim[2];
    const GuiOptions *opt;
    int               scene_idx;
    int               scenario_idx;

    HWND              hMain;
    HWND              hStart, hStop, hReset;
    HWND              hKnob, hScenario;
    HWND              hSpeed, hSpeedVal;
    HWND              hSceneName, hStatus;
    HWND              hTag[2];
    HWND              hEng[2];
    HWND              hCap[2];
    HWND              hView[2];
    HWND              hStat[2][2];
    HWND              hTip;
    HWND              hParamTag, hSpeedTag;
    HWND              hParamN[MAX_PARAMS], hParamM[MAX_PARAMS];
    HWND              hParamV[MAX_PARAMS], hParamP[MAX_PARAMS];
    int               nparams;

    HFONT             hFont;

    int               paused;
    int               frames;
    int               speed_sel;
    double            acc[2];
    double            rate[2];
    unsigned long     win_steps[2];
    ULONGLONG         win_t0[2];
    int               skip[2];
} App;

typedef struct { App *app; int idx; } ViewCtx;

typedef struct {
    HDC      mem;
    HBITMAP  bmp;
    void    *bits;
    int      w, h, stride;
} ViewBuf;

typedef struct {
    App *app;
    int  detent;
} KnobData;

static App     g_app;
static ViewBuf g_vbuf[2];

static int streq_local(const char *a, const char *b);
static void refresh_scene_ui(void);

/* switch scene by index: rebuild sims, refresh all scene-dependent UI */
static void app_switch_scene(int idx)
{
    int n = scene_plugin_count();
    if (n < 1) return;
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    if (idx == g_app.scene_idx) return;
    g_app.scene_idx = idx;
    g_app.scenario_idx = 0;
    g_app.acc[0] = g_app.acc[1] = 0.0;
    g_app.win_t0[0] = g_app.win_t0[1] = 0;
    if (g_app.opt && g_app.opt->on_rebuild)
        g_app.opt->on_rebuild(idx, 0, g_app.opt->rebuild_ud);
    KnobData *kd = (KnobData *)GetWindowLongPtrA(g_app.hKnob, GWLP_USERDATA);
    if (kd) { kd->detent = idx; InvalidateRect(g_app.hKnob, NULL, FALSE); }
    refresh_scene_ui();
    InvalidateRect(g_app.hView[0], NULL, FALSE);
    InvalidateRect(g_app.hView[1], NULL, FALSE);
}

static ULONGLONG ms_now(void) { return GetTickCount64(); }

static const ScenePlugin *cur_scene(void)
{
    return scene_plugin_at(g_app.scene_idx);
}

/* ---- rotary knob control -------------------------------------------------- */

static void knob_paint(HWND h, HDC dc)
{
    RECT rc;
    GetClientRect(h, &rc);
    int w = rc.right, hh = rc.bottom;
    int cx = w / 2, cy = hh / 2;
    int rad = (w < hh ? w : hh) / 2 - 4;

    HBRUSH face = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    HPEN   edge = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_BTNSHADOW));
    HGDIOBJ ob = SelectObject(dc, face);
    HGDIOBJ op = SelectObject(dc, edge);
    Ellipse(dc, cx - rad, cy - rad, cx + rad + 1, cy + rad + 1);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(face);
    DeleteObject(edge);

    KnobData *kd = (KnobData *)GetWindowLongPtrA(h, GWLP_USERDATA);
    int ndet = scene_plugin_count();
    if (ndet < 1) ndet = 1;
    if (kd->detent >= ndet) kd->detent = ndet - 1;

    /* detent ticks around the lower arc */
    for (int i = 0; i < ndet; i++) {
        double ang = (-60.0 + (ndet > 1 ? i * 120.0 / (ndet - 1) : 0.0))
                     * 3.141592653589793 / 180.0;
        int x0 = cx + (int)(cos(ang) * (rad - 8));
        int y0 = cy + (int)(sin(ang) * (rad - 8));
        int x1 = cx + (int)(cos(ang) * (rad - 3));
        int y1 = cy + (int)(sin(ang) * (rad - 3));
        HPEN tick = CreatePen(PS_SOLID, 1,
                              i == kd->detent ? RGB(0, 0, 0)
                                              : GetSysColor(COLOR_BTNSHADOW));
        HGDIOBJ ot = SelectObject(dc, tick);
        MoveToEx(dc, x0, y0, NULL);
        LineTo(dc, x1, y1);
        SelectObject(dc, ot);
        DeleteObject(tick);
    }

    /* pointer */
    double ang = (-60.0 + (ndet > 1 ? kd->detent * 120.0 / (ndet - 1) : 0.0))
                 * 3.141592653589793 / 180.0;
    HPEN ind = CreatePen(PS_SOLID, 2, RGB(0, 0, 0));
    HGDIOBJ oi = SelectObject(dc, ind);
    MoveToEx(dc, cx, cy, NULL);
    LineTo(dc, cx + (int)(cos(ang) * (rad - 9)),
              cy + (int)(sin(ang) * (rad - 9)));
    SelectObject(dc, oi);
    DeleteObject(ind);

    HBRUSH hub = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    HGDIOBJ oh = SelectObject(dc, hub);
    HGDIOBJ on = SelectObject(dc, GetStockObject(BLACK_PEN));
    Ellipse(dc, cx - 4, cy - 4, cx + 5, cy + 5);
    SelectObject(dc, on);
    SelectObject(dc, oh);
    DeleteObject(hub);
}

static int knob_detent_from_point(HWND h, int mx, int my)
{
    RECT rc;
    GetClientRect(h, &rc);
    double cx = rc.right / 2.0, cy = rc.bottom / 2.0;
    double ang = atan2((double)(my - cy), (double)(mx - cx));
    double deg = ang * 180.0 / 3.141592653589793;
    int ndet = scene_plugin_count();
    if (ndet <= 1) return 0;
    if (deg < -60) deg = -60;
    if (deg >  60) deg =  60;
    int d = (int)floor((deg + 60.0) / 120.0 * (ndet - 1) + 0.5);
    if (d < 0) d = 0;
    if (d >= ndet) d = ndet - 1;
    return d;
}

static void knob_set_detent(HWND h, int d)
{
    KnobData *kd = (KnobData *)GetWindowLongPtrA(h, GWLP_USERDATA);
    if (!kd || d == kd->detent) return;
    kd->detent = d;
    InvalidateRect(h, NULL, FALSE);
    app_switch_scene(d);
}

static LRESULT CALLBACK KnobProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc = ps.rcPaint;
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        RECT full; GetClientRect(h, &full);
        HBRUSH bg = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
        FillRect(mem, &full, bg);
        DeleteObject(bg);
        knob_paint(h, mem);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
        SetCapture(h);
        knob_set_detent(h, knob_detent_from_point(h, (short)LOWORD(l),
                                                  (short)HIWORD(l)));
        return 0;
    case WM_MOUSEMOVE:
        if (GetCapture() == h)
            knob_set_detent(h, knob_detent_from_point(h, (short)LOWORD(l),
                                                      (short)HIWORD(l)));
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == h) ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL: {
        int ndet = scene_plugin_count();
        KnobData *kd = (KnobData *)GetWindowLongPtrA(h, GWLP_USERDATA);
        int d = kd ? kd->detent : g_app.scene_idx;
        d += (GET_WHEEL_DELTA_WPARAM(w) > 0) ? -1 : 1;
        if (d < 0) d = 0;
        if (d >= ndet) d = ndet - 1;
        knob_set_detent(h, d);
        return 0;
    }
    case WM_DESTROY: {
        KnobData *k = (KnobData *)GetWindowLongPtrA(h, GWLP_USERDATA);
        free(k);
        return 0;
    }
    }
    return DefWindowProcA(h, m, w, l);
}

/* ---- view window --------------------------------------------------------- */

static void vbuf_ensure(ViewBuf *vb, int w, int h)
{
    if (vb->w == w && vb->h == h && vb->bmp) return;
    if (vb->mem) {
        SelectObject(vb->mem, GetStockObject(NULL_PEN));
        if (vb->bmp) DeleteObject(vb->bmp);
        DeleteDC(vb->mem);
    }
    memset(vb, 0, sizeof *vb);
    if (w <= 0 || h <= 0) return;

    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;

    HDC scr = GetDC(NULL);
    vb->mem = CreateCompatibleDC(scr);
    vb->bmp = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &vb->bits, NULL, 0);
    ReleaseDC(NULL, scr);
    if (vb->bmp) SelectObject(vb->mem, vb->bmp);
    vb->w = w; vb->h = h;
    vb->stride = ((w * 3 + 3) / 4) * 4;
}

static void vbuf_free(ViewBuf *vb)
{
    if (vb->mem) {
        if (vb->bmp) DeleteObject(vb->bmp);
        DeleteDC(vb->mem);
    }
    memset(vb, 0, sizeof *vb);
}

static void view_paint(HWND h)
{
    ViewCtx *vc = (ViewCtx *)GetWindowLongPtrA(h, GWLP_USERDATA);
    if (!vc) return;

    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT cr;
    GetClientRect(h, &cr);
    int w = cr.right, hh = cr.bottom;
    if (w <= 0 || hh <= 0) { EndPaint(h, &ps); return; }

    ViewBuf *vb = &g_vbuf[vc->idx];
    vbuf_ensure(vb, w, hh);
    if (vb->bits) {
        RenderTarget rt;
        rt.px = (unsigned char *)vb->bits;
        rt.w = w; rt.h = hh; rt.stride = vb->stride;
        Sim *s = vc->app->sim[vc->idx];
        if (s && s->state && s->scene)
            s->scene->render(s->state, &rt);
        else
            rt_clear(&rt, 6, 8, 14);
        BitBlt(dc, 0, 0, w, hh, vb->mem, 0, 0, SRCCOPY);
    }
    EndPaint(h, &ps);
}

static LRESULT CALLBACK ViewProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PAINT:      view_paint(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_DESTROY: {
        ViewCtx *vc = (ViewCtx *)GetWindowLongPtrA(h, GWLP_USERDATA);
        free(vc);
        return 0;
    }
    }
    return DefWindowProcA(h, m, w, l);
}

/* ---- simulation stepping + stats ---------------------------------------- */

static void step_panels(void)
{
    const ScenePlugin *p = cur_scene();
    const double mult = g_speed_mult[g_app.speed_sel];
    const double budget = g_app.opt->budget_ms * mult;

    for (int i = 0; i < 2; i++) {
        Sim *s = g_app.sim[i];
        if (g_app.skip[i]) { g_app.skip[i] = 0; continue; }
        size_t cap = 200000;
        if (p && p->steps_per_frame > 0) {
            g_app.acc[i] += p->steps_per_frame * mult;
            cap = (size_t)g_app.acc[i];
            g_app.acc[i] -= (double)cap;
            if (cap == 0) continue;
        }
        ULONGLONG t0 = ms_now();
        size_t done = 0;
        do { sim_step(s); done++; }
        while (done < cap && (double)(ms_now() - t0) < budget);
        if (s->screen_ms_last > budget * 2.0) g_app.skip[i] = 1;
    }
}

static void update_stats(void)
{
    char line[192];
    const ScenePlugin *p = cur_scene();
    ULONGLONG now = ms_now();
    for (int i = 0; i < 2; i++) {
        Sim *s = g_app.sim[i];
        if (!s || !s->state || !p) continue;
        unsigned long steps = p->stat_steps(s->state);
        if (g_app.win_t0[i] == 0 || steps < g_app.win_steps[i]) {
            g_app.win_t0[i] = now;
            g_app.win_steps[i] = steps;
        } else if (now - g_app.win_t0[i] >= 500) {
            double dt = (double)(now - g_app.win_t0[i]) / 1000.0;
            g_app.rate[i] = (double)(steps - g_app.win_steps[i]) / dt;
            g_app.win_steps[i] = steps;
            g_app.win_t0[i] = now;
        }
        snprintf(line, sizeof line, "Steps %lu    %.1f/s",
                 steps, g_app.rate[i]);
        SetWindowTextA(g_app.hStat[i][0], line);

        snprintf(line, sizeof line,
                 "Events %lu    Work %zu %s    Step %.2f ms",
                 p->stat_events(s->state), s->work_last,
                 p->work_unit ? p->work_unit : "ops", s->screen_ms_last);
        SetWindowTextA(g_app.hStat[i][1], line);

        SetWindowTextA(g_app.hCap[i],
                       s->strat ? s->strat->cx : "");
    }
}

/* ---- scene UI refresh ---------------------------------------------------- */

static void refresh_engine_combos(void)
{
    const ScenePlugin *p = cur_scene();
    for (int i = 0; i < 2; i++) {
        SendMessageA(g_app.hEng[i], CB_RESETCONTENT, 0, 0);
        if (!p) continue;
        for (int k = 0; k < p->strategy_count(); k++)
            SendMessageA(g_app.hEng[i], CB_ADDSTRING, 0,
                         (LPARAM)p->strategy(k)->label);
        const char *want = g_app.sim[i] && g_app.sim[i]->strat
                           ? g_app.sim[i]->strat->name : NULL;
        int sel = 0;
        if (want) {
            for (int k = 0; k < p->strategy_count(); k++)
                if (streq_local(p->strategy(k)->name, want)) { sel = k; break; }
        }
        SendMessageA(g_app.hEng[i], CB_SETCURSEL, (WPARAM)sel, 0);
    }
}

static int streq_local(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

static void refresh_scenario_combo(void)
{
    const ScenePlugin *p = cur_scene();
    SendMessageA(g_app.hScenario, CB_RESETCONTENT, 0, 0);
    if (!p) return;
    for (int j = 0; j < p->scenario_count(); j++)
        SendMessageA(g_app.hScenario, CB_ADDSTRING, 0,
                     (LPARAM)p->scenario_label(j));
    SendMessageA(g_app.hScenario, CB_SETCURSEL,
                 (WPARAM)g_app.scenario_idx, 0);
    SetWindowTextA(g_app.hSceneName, p->name);
}

static void rebuild_param_tooltip(void)
{
    if (g_app.hTip) { DestroyWindow(g_app.hTip); g_app.hTip = NULL; }
    const ScenePlugin *p = cur_scene();
    if (!p || p->param_count() <= 0 || !p->param_desc || !g_app.hMain) return;
    g_app.hTip = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL,
        WS_POPUP | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        g_app.hMain, NULL, GetModuleHandleA(NULL), NULL);
    if (!g_app.hTip) return;
    for (int i = 0; i < p->param_count() && i < MAX_PARAMS; i++) {
        TOOLINFO ti;
        memset(&ti, 0, sizeof ti);
        ti.cbSize = sizeof ti;
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = g_app.hMain;
        ti.uId = (UINT_PTR)g_app.hParamN[i];
        ti.lpszText = (LPSTR)p->param_desc(i);
        SendMessageA(g_app.hTip, TTM_ADDTOOL, 0, (LPARAM)&ti);
    }
}

static void refresh_param_rows(void)
{
    const ScenePlugin *p = cur_scene();
    int np = p ? p->param_count() : 0;
    if (np > MAX_PARAMS) np = MAX_PARAMS;
    g_app.nparams = np;
    for (int i = 0; i < MAX_PARAMS; i++) {
        int show = i < np;
        ShowWindow(g_app.hParamN[i], show ? SW_SHOW : SW_HIDE);
        ShowWindow(g_app.hParamM[i], show ? SW_SHOW : SW_HIDE);
        ShowWindow(g_app.hParamV[i], show ? SW_SHOW : SW_HIDE);
        ShowWindow(g_app.hParamP[i], show ? SW_SHOW : SW_HIDE);
        if (!show) continue;
        SetWindowTextA(g_app.hParamN[i], p->param_name(i));
        char buf[64];
        double v = p->param_get(g_app.sim[0]->state, i);
        snprintf(buf, sizeof buf, "%.4g", v);
        SetWindowTextA(g_app.hParamV[i], buf);
    }
    ShowWindow(g_app.hParamTag, np > 0 ? SW_SHOW : SW_HIDE);
    rebuild_param_tooltip();
}

static void refresh_status(void)
{
    const ScenePlugin *p = cur_scene();
    char sb[256];
    snprintf(sb, sizeof sb,
             "Scene: %s   Scenario: %s   [Space] pause  [Esc] quit  "
             "[wheel/knob] scene  [1-%d] scene",
             p ? p->name : "-",
             p && g_app.scenario_idx < p->scenario_count()
                 ? p->scenario_label(g_app.scenario_idx) : "-",
             scene_plugin_count());
    SendMessageA(g_app.hStatus, SB_SETTEXT, 0, (LPARAM)sb);
}

static void refresh_scene_ui(void)
{
    refresh_scenario_combo();
    refresh_engine_combos();
    refresh_param_rows();
    refresh_status();
    update_stats();
}

static void param_bump(int idx, int dir)
{
    const ScenePlugin *p = cur_scene();
    if (!p || idx < 0 || idx >= p->param_count()) return;
    double v = p->param_get(g_app.sim[0]->state, idx);
    v += dir * p->param_step(idx);
    if (v < p->param_min(idx)) v = p->param_min(idx);
    if (v > p->param_max(idx)) v = p->param_max(idx);
    sim_set_param(g_app.sim[0], idx, v);
    sim_set_param(g_app.sim[1], idx, v);
    char buf[64];
    snprintf(buf, sizeof buf, "%.4g", v);
    SetWindowTextA(g_app.hParamV[idx], buf);
}

/* ---- main window --------------------------------------------------------- */

static void create_controls(HWND h)
{
    g_app.hMain = h;
    g_app.hStart = CreateWindowExA(0, "BUTTON", "Start",
        WS_CHILD | WS_VISIBLE,
        0, 0, 10, 10, h, (HMENU)(INT_PTR)ID_START, NULL, NULL);
    g_app.hStop = CreateWindowExA(0, "BUTTON", "Stop",
        WS_CHILD | WS_VISIBLE,
        0, 0, 10, 10, h, (HMENU)(INT_PTR)ID_STOP, NULL, NULL);
    g_app.hReset = CreateWindowExA(0, "BUTTON", "Reset",
        WS_CHILD | WS_VISIBLE,
        0, 0, 10, 10, h, (HMENU)(INT_PTR)ID_RESET, NULL, NULL);

    /* scene knob */
    WNDCLASSA kc;
    memset(&kc, 0, sizeof kc);
    kc.lpfnWndProc = KnobProc;
    kc.hInstance = GetModuleHandleA(NULL);
    kc.lpszClassName = "VersusKnob";
    kc.hCursor = LoadCursor(NULL, IDC_HAND);
    RegisterClassA(&kc);
    g_app.hKnob = CreateWindowExA(0, "VersusKnob", "",
        WS_CHILD | WS_VISIBLE,
        0, 0, 10, 10, h, (HMENU)(INT_PTR)ID_KNOB, NULL, NULL);
    KnobData *kd = (KnobData *)malloc(sizeof *kd);
    kd->app = &g_app;
    kd->detent = g_app.scene_idx;
    SetWindowLongPtrA(g_app.hKnob, GWLP_USERDATA, (LONG_PTR)kd);

    g_app.hSceneName = CreateWindowExA(0, "STATIC", "",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 10, 10, h, NULL, NULL, NULL);

    g_app.hScenario = CreateWindowExA(0, "COMBOBOX", "",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        0, 0, 10, 160, h, (HMENU)(INT_PTR)ID_SCENARIO, NULL, NULL);

    /* speed trackbar */
    g_app.hSpeed = CreateWindowExA(0, TRACKBAR_CLASSA, "",
        WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS | TBS_TOOLTIPS,
        0, 0, 10, 10, h, (HMENU)(INT_PTR)ID_SPEED, NULL, NULL);
    SendMessageA(g_app.hSpeed, TBM_SETRANGE, TRUE, MAKELONG(0, SPEED_STEPS - 1));
    SendMessageA(g_app.hSpeed, TBM_SETPAGESIZE, 0, 1);
    SendMessageA(g_app.hSpeed, TBM_SETTICFREQ, 1, 0);
    SendMessageA(g_app.hSpeed, TBM_SETPOS, TRUE, g_app.speed_sel);

    g_app.hSpeedVal = CreateWindowExA(0, "STATIC", "1.00x",
        WS_CHILD | WS_VISIBLE | SS_RIGHT,
        0, 0, 10, 10, h, NULL, NULL, NULL);

    g_app.hParamTag = CreateWindowExA(0, "STATIC", "Tunables:",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 10, 10, h, NULL, NULL, NULL);

    g_app.hSpeedTag = CreateWindowExA(0, "STATIC", "Speed:",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 10, 10, h, NULL, NULL, NULL);

    for (int i = 0; i < MAX_PARAMS; i++) {
        g_app.hParamN[i] = CreateWindowExA(0, "STATIC", "",
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            0, 0, 10, 10, h, (HMENU)(INT_PTR)(ID_PARAMN + i * 4), NULL, NULL);
        g_app.hParamM[i] = CreateWindowExA(0, "BUTTON", "-",
            WS_CHILD | WS_VISIBLE,
            0, 0, 10, 10, h, (HMENU)(INT_PTR)(ID_PARAMM + i * 4), NULL, NULL);
        g_app.hParamV[i] = CreateWindowExA(0, "STATIC", "",
            WS_CHILD | WS_VISIBLE | SS_CENTER,
            0, 0, 10, 10, h, (HMENU)(INT_PTR)(ID_PARAMV + i * 4), NULL, NULL);
        g_app.hParamP[i] = CreateWindowExA(0, "BUTTON", "+",
            WS_CHILD | WS_VISIBLE,
            0, 0, 10, 10, h, (HMENU)(INT_PTR)(ID_PARAMP + i * 4), NULL, NULL);
    }

    for (int i = 0; i < 2; i++) {
        g_app.hTag[i] = CreateWindowExA(0, "STATIC",
            i == 0 ? "P1" : "P2",
            WS_CHILD | WS_VISIBLE | SS_CENTER,
            0, 0, 10, 10, h, NULL, NULL, NULL);

        g_app.hEng[i] = CreateWindowExA(0, "COMBOBOX", "",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 10, 140, h,
            (HMENU)(INT_PTR)(i == 0 ? ID_ENGL : ID_ENGR), NULL, NULL);

        g_app.hCap[i] = CreateWindowExA(0, "STATIC", "",
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            0, 0, 10, 10, h, NULL, NULL, NULL);

        for (int j = 0; j < 2; j++)
            g_app.hStat[i][j] = CreateWindowExA(0, "STATIC", "",
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                0, 0, 10, 10, h, NULL, NULL, NULL);

        ViewCtx *vc = (ViewCtx *)malloc(sizeof *vc);
        if (vc) { vc->app = &g_app; vc->idx = i; }
        g_app.hView[i] = CreateWindowExA(0, "VersusView", "",
            WS_CHILD | WS_VISIBLE | WS_BORDER,
            0, 0, 10, 10, h, NULL, NULL, NULL);
        if (g_app.hView[i] && vc)
            SetWindowLongPtrA(g_app.hView[i], GWLP_USERDATA, (LONG_PTR)vc);
        else
            free(vc);
    }

    g_app.hStatus = CreateWindowExA(0, STATUSCLASSNAMEA, "",
        WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
        0, 0, 10, 10, h, NULL, NULL, NULL);

    /* default GUI font everywhere */
    g_app.hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HWND all[] = {
        g_app.hStart, g_app.hStop, g_app.hReset,
        g_app.hSceneName, g_app.hScenario, g_app.hSpeedVal, g_app.hSpeedTag,
        g_app.hParamTag, g_app.hTag[0], g_app.hTag[1],
        g_app.hEng[0], g_app.hEng[1], g_app.hCap[0], g_app.hCap[1],
        g_app.hStat[0][0], g_app.hStat[0][1],
        g_app.hStat[1][0], g_app.hStat[1][1],
        g_app.hParamN[0], g_app.hParamN[1], g_app.hParamN[2],
        g_app.hParamM[0], g_app.hParamM[1], g_app.hParamM[2],
        g_app.hParamV[0], g_app.hParamV[1], g_app.hParamV[2],
        g_app.hParamP[0], g_app.hParamP[1], g_app.hParamP[2],
    };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        if (all[i]) SendMessageA(all[i], WM_SETFONT, (WPARAM)g_app.hFont, TRUE);
}

static void layout(HWND h)
{
    RECT cr;
    GetClientRect(h, &cr);
    int W = cr.right, H = cr.bottom;
    const int margin = 8;

    /* ---- row 1: transport + scene + speed ------------------------------ */
    const int bh = 24, y1 = 8;
    int bx = margin;
    MoveWindow(g_app.hStart, bx, y1, 64, bh, TRUE); bx += 68;
    MoveWindow(g_app.hStop,  bx, y1, 64, bh, TRUE); bx += 68;
    MoveWindow(g_app.hReset, bx, y1, 64, bh, TRUE); bx += 76;

    MoveWindow(g_app.hKnob, bx, y1 - 4, 32, 32, TRUE); bx += 40;
    MoveWindow(g_app.hSceneName, bx, y1 + 4, 140, bh - 8, TRUE); bx += 146;
    MoveWindow(g_app.hScenario, bx, y1, 190, 200, TRUE); bx += 198;

    /* speed group, right-aligned */
    int svw = 52, tbw = 150;
    int sx = W - margin - svw;
    MoveWindow(g_app.hSpeedVal, sx, y1 + 4, svw, bh - 8, TRUE);
    sx -= 6 + tbw;
    MoveWindow(g_app.hSpeed, sx, y1 + 2, tbw, bh - 4, TRUE);
    sx -= 52;
    MoveWindow(g_app.hSpeedTag, sx, y1 + 4, 48, bh - 8, TRUE);

    /* ---- row 2: tunables (collapses when the scene has none) ------------ */
    int y2 = y1 + bh + 8;
    int row2h = 0;
    if (g_app.nparams > 0) {
        row2h = 26;
        int px = margin + 4;
        MoveWindow(g_app.hParamTag, px, y2 + 4, 64, 20, TRUE); px += 70;
        for (int i = 0; i < MAX_PARAMS; i++) {
            MoveWindow(g_app.hParamN[i], px, y2 + 4, 90, 18, TRUE); px += 94;
            MoveWindow(g_app.hParamM[i], px, y2, 22, 24, TRUE); px += 26;
            MoveWindow(g_app.hParamV[i], px, y2 + 3, 56, 18, TRUE); px += 62;
            MoveWindow(g_app.hParamP[i], px, y2, 22, 24, TRUE); px += 30;
        }
    } else {
        MoveWindow(g_app.hParamTag, 0, 0, 0, 0, TRUE);
    }

    /* ---- panels --------------------------------------------------------- */
    int top = y2 + row2h + 8;
    int gap = 12;
    int panelW = (W - 2 * margin - gap) / 2;
    int headerH = 22, statH = 34;
    int statusH = 22;
    int availH = H - top - statusH - 6;
    int viewH = availH - headerH - statH;
    if (viewH < 40) viewH = 40;

    for (int i = 0; i < 2; i++) {
        int qx = margin + i * (panelW + gap);
        MoveWindow(g_app.hTag[i], qx, top, 30, headerH, TRUE);
        MoveWindow(g_app.hEng[i], qx + 34, top, 180, headerH + 150, TRUE);
        MoveWindow(g_app.hCap[i], qx + 220, top + 3, panelW - 220, headerH - 6, TRUE);
        MoveWindow(g_app.hView[i], qx, top + headerH, panelW, viewH, TRUE);
        int sy = top + headerH + viewH + 2;
        MoveWindow(g_app.hStat[i][0], qx + 4, sy, panelW - 8, 16, TRUE);
        MoveWindow(g_app.hStat[i][1], qx + 4, sy + 16, panelW - 8, 16, TRUE);
    }

    MoveWindow(g_app.hStatus, 0, H - statusH, W, statusH, TRUE);
}

static void layout_all(void)
{
    layout(g_app.hMain);
}

static LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)l;
        mmi->ptMinTrackSize.x = 980;
        mmi->ptMinTrackSize.y = 620;
        return 0;
    }
    case WM_CREATE:
        create_controls(h);
        refresh_scene_ui();
        update_stats();
        return 0;

    case WM_SIZE:
        layout_all();
        return 0;

    case WM_HSCROLL:
        /* speed trackbar: any scroll notification -> read position */
        if ((HWND)l == g_app.hSpeed || !l) {
            int pos = (int)SendMessageA(g_app.hSpeed, TBM_GETPOS, 0, 0);
            if (pos >= 0 && pos < SPEED_STEPS && pos != g_app.speed_sel) {
                g_app.speed_sel = pos;
                g_app.acc[0] = g_app.acc[1] = 0.0;
                char vb[32];
                snprintf(vb, sizeof vb, "%.2fx", g_speed_mult[pos]);
                SetWindowTextA(g_app.hSpeedVal, vb);
            }
        }
        return 0;

    case WM_TIMER:
        if (w == TIMER_ID) {
            if (!g_app.paused) {
                step_panels();
                InvalidateRect(g_app.hView[0], NULL, FALSE);
                InvalidateRect(g_app.hView[1], NULL, FALSE);
            }
            update_stats();
            g_app.frames++;
            if (g_app.opt->max_frames > 0 && g_app.frames >= g_app.opt->max_frames)
                PostQuitMessage(0);
        }
        return 0;

    case WM_COMMAND:
        if (HIWORD(w) == CBN_SELCHANGE) {
            int id = LOWORD(w);
            if (id == ID_SCENARIO) {
                int sel = (int)SendMessageA(g_app.hScenario, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel != g_app.scenario_idx) {
                    g_app.scenario_idx = sel;
                    if (g_app.opt->on_rebuild)
                        g_app.opt->on_rebuild(g_app.scene_idx, sel,
                                              g_app.opt->rebuild_ud);
                    refresh_scene_ui();
                    InvalidateRect(g_app.hView[0], NULL, FALSE);
                    InvalidateRect(g_app.hView[1], NULL, FALSE);
                }
                return 0;
            }
            int idx = (id == ID_ENGL) ? 0 : (id == ID_ENGR) ? 1 : -1;
            if (idx >= 0) {
                int sel = (int)SendMessageA(g_app.hEng[idx], CB_GETCURSEL, 0, 0);
                const ScenePlugin *p = cur_scene();
                if (sel >= 0 && p && sel < p->strategy_count()) {
                    sim_set_strategy(g_app.sim[idx], p->strategy(sel)->name);
                    update_stats();
                    InvalidateRect(g_app.hView[idx], NULL, FALSE);
                }
            }
            return 0;
        }
        /* param steppers */
        {
            int base = LOWORD(w);
            for (int i = 0; i < MAX_PARAMS; i++) {
                if (base == ID_PARAMM + i * 4) { param_bump(i, -1); return 0; }
                if (base == ID_PARAMP + i * 4) { param_bump(i, +1); return 0; }
            }
        }
        switch (LOWORD(w)) {
        case ID_START: g_app.paused = 0; break;
        case ID_STOP:  g_app.paused = 1; break;
        case ID_RESET:
            if (g_app.opt->on_reset) g_app.opt->on_reset(g_app.opt->reset_ud);
            InvalidateRect(g_app.hView[0], NULL, FALSE);
            InvalidateRect(g_app.hView[1], NULL, FALSE);
            break;
        default: break;
        }
        return 0;

    case WM_MOUSEWHEEL:
        app_switch_scene(g_app.scene_idx +
                         (GET_WHEEL_DELTA_WPARAM(w) > 0 ? -1 : 1));
        return 0;

    case WM_KEYDOWN:
        if (w == VK_ESCAPE)     DestroyWindow(h);
        else if (w == VK_SPACE) g_app.paused = !g_app.paused;
        else if (w >= '1' && w <= '9')
            app_switch_scene((int)(w - '1'));
        return 0;

    case WM_DESTROY:
        KillTimer(h, TIMER_ID);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

int gui_run(Sim *left, Sim *right, const GuiOptions *opt)
{
    memset(&g_app, 0, sizeof g_app);
    g_app.sim[0] = left;
    g_app.sim[1] = right;
    g_app.opt    = opt;
    g_app.scene_idx = opt->scene_idx;
    g_app.scenario_idx = opt->scenario_idx;
    g_app.speed_sel = 3;   /* 1.0x */

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof icc;
    icc.dwICC  = ICC_BAR_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    HINSTANCE inst = GetModuleHandleA(NULL);

    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc   = MainProc;
    wc.hInstance     = inst;
    wc.lpszClassName = "VersusMainWnd";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    if (!RegisterClassA(&wc)) return 1;

    WNDCLASSA vc;
    memset(&vc, 0, sizeof vc);
    vc.style         = CS_HREDRAW | CS_VREDRAW;
    vc.lpfnWndProc   = ViewProc;
    vc.hInstance     = inst;
    vc.lpszClassName = "VersusView";
    vc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    vc.hbrBackground = NULL;
    if (!RegisterClassA(&vc)) return 1;

    RECT r = { 0, 0, 1100, 700 };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);

    HWND h = CreateWindowExA(0, "VersusMainWnd",
        "Versus - Structure Arena",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
        NULL, NULL, inst, NULL);
    if (!h) return 1;

    ShowWindow(h, SW_SHOW);
    UpdateWindow(h);
    SetTimer(h, TIMER_ID, 15, NULL);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    vbuf_free(&g_vbuf[0]);
    vbuf_free(&g_vbuf[1]);
    return 0;
}

#endif /* _WIN32 */
