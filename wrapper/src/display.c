/* Nethergate draws everything with GDI for a 640 x 480 screen: a main window and its own dialog windows
   (class "Nethergate Dialogs", the automap dialog), plus a few real controls (three scroll bars, a text box).
   We give it a virtual screen of 640 x 480 mapped onto the main window's picture: every game window gets a
   memory picture of its client (GetDC, BeginPaint) and virtual geometry (GetWindowRect, GetClientRect,
   MoveWindow, ScreenToClient, GetCursorPos), and is shown scaled, the main window with Direct3D 11, dialogs
   with GDI. Real controls are moved and sized to their scaled place; Windows draws them. Mouse messages are
   mapped back to virtual coordinates. */
#include "common.h"
#include "gpu.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define VW 640
#define VH 480

enum { FILTER_SHARP, FILTER_NEAREST, FILTER_SMOOTH };
enum { FIT_ASPECT, FIT_INTEGER, FIT_STRETCH };
enum { K_MAIN = 1, K_DIALOG, K_CHILD };

static struct {
    BOOL fullscreen;
    double scale;       /* window size in multiples of 640 x 480; 0 = biggest that fits */
    int filter;
    int fit;
    BOOL gpu;           /* Direct3D 11 for the main window, else GDI */
    BOOL scale_cursors;
} cfg;

typedef struct Win {
    HWND h;
    int kind;
    HWND parent;        /* K_CHILD: the managed window it is in */
    RECT v;             /* K_MAIN: 0,0,VW,VH; K_DIALOG: outer rect on the virtual screen; K_CHILD: in the parent's virtual client */
    RECT frame;         /* K_DIALOG: frame widths at 96 dpi (left, top, right, bottom) */
    /* top-level windows: the picture of the client, in a section so that every game DC can map it */
    HANDLE section;
    HDC dc;
    HBITMAP dib;
    DWORD *bits, *shown;
    BOOL shown_valid;
    int cw, ch;
    HDC mid_dc;         /* sharp GDI filter: the picture at a whole multiple before the last step */
    HBITMAP mid;
    int mid_k;
    WNDPROC proc;
} Win;

static Win *g_wins[128];
static int g_nwins;
static Win *g_mainw;
static HWND g_main;

/* game DCs handed out: each maps the picture of its window */
static struct { HDC dc; HBITMAP bmp; HGDIOBJ old; Win *w; } g_dcs[64];
static int g_ndcs;

static RECT g_dst;                      /* main picture inside the main window's real client */
static double g_sx = 1, g_sy = 1;       /* real pixels per virtual pixel */
static POINT g_o;                       /* screen position of virtual (0, 0) */
static BOOL g_placing;
static DWORD g_last_poll;

static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static HWND (WINAPI *real_CreateDialogParamA)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
static BOOL (WINAPI *real_DestroyWindow)(HWND);
static BOOL (WINAPI *real_MoveWindow)(HWND, int, int, int, int, BOOL);
static BOOL (WINAPI *real_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);
static BOOL (WINAPI *real_GetWindowRect)(HWND, RECT *);
static BOOL (WINAPI *real_GetClientRect)(HWND, RECT *);
static BOOL (WINAPI *real_ScreenToClient)(HWND, POINT *);
static BOOL (WINAPI *real_GetCursorPos)(POINT *);
static HDC (WINAPI *real_GetDC)(HWND);
static int (WINAPI *real_ReleaseDC)(HWND, HDC);
static HDC (WINAPI *real_BeginPaint)(HWND, PAINTSTRUCT *);
static BOOL (WINAPI *real_EndPaint)(HWND, const PAINTSTRUCT *);
static BOOL (WINAPI *real_InvalidateRect)(HWND, const RECT *, BOOL);
static BOOL (WINAPI *real_PeekMessageA)(MSG *, HWND, UINT, UINT, UINT);
static BOOL (WINAPI *real_GetMessageA)(MSG *, HWND, UINT, UINT);
static DWORD (WINAPI *real_GetTickCount)(void);
static HCURSOR (WINAPI *real_LoadCursorA)(HINSTANCE, LPCSTR);
static HCURSOR (WINAPI *real_SetCursor)(HCURSOR);

/* Our windows are per-monitor DPI aware (we scale them ourselves); the game's thread stays DPI unaware, so the
   measuring dialogs it reads its layouts from keep their 96 dpi sizes. */
static DPI_AWARENESS_CONTEXT dpi_enter(void)
{
    return SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}
static void dpi_leave(DPI_AWARENESS_CONTEXT old)
{
    if (old) SetThreadDpiAwarenessContext(old);
}

/* Windows switches a thread to a window's DPI awareness while its procedure runs: the game's code goes back
   to the unaware context it was written for. */
static LRESULT call_game(WNDPROC proc, HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    LRESULT r = CallWindowProcA(proc, h, msg, wp, lp);
    dpi_leave(old);
    return r;
}

/* The frame the game reckons with when it sizes its dialog windows (content + 4 wide, + 24 high): the
   virtual client is what is left inside it. */
static const RECT k_dialog_frame = { 2, 22, 2, 2 };

void display_config(void)
{
    char buf[32];
    GetPrivateProfileStringA("Display", "Mode", "window", buf, sizeof buf, g_ini);
    cfg.fullscreen = !lstrcmpiA(buf, "fullscreen");
    GetPrivateProfileStringA("Display", "Scale", "0", buf, sizeof buf, g_ini);
    cfg.scale = atof(buf);
    GetPrivateProfileStringA("Display", "Filter", "sharp", buf, sizeof buf, g_ini);
    cfg.filter = !lstrcmpiA(buf, "nearest") ? FILTER_NEAREST : !lstrcmpiA(buf, "smooth") ? FILTER_SMOOTH : FILTER_SHARP;
    GetPrivateProfileStringA("Display", "Fit", "aspect", buf, sizeof buf, g_ini);
    cfg.fit = !lstrcmpiA(buf, "integer") ? FIT_INTEGER : !lstrcmpiA(buf, "stretch") ? FIT_STRETCH : FIT_ASPECT;
    GetPrivateProfileStringA("Display", "Renderer", "d3d11", buf, sizeof buf, g_ini);
    cfg.gpu = lstrcmpiA(buf, "gdi") != 0;
    GetPrivateProfileStringA("Display", "Cursor", "scaled", buf, sizeof buf, g_ini);
    cfg.scale_cursors = lstrcmpiA(buf, "original") != 0;
    log_line("display: %s, %s, scale %.2f, filter %d, fit %d", cfg.fullscreen ? "fullscreen" : "window",
             cfg.gpu ? "d3d11" : "gdi", cfg.scale, cfg.filter, cfg.fit);
}

/* ---- windows we manage ---- */

static Win *find(HWND h)
{
    if (!h) return NULL;
    for (int i = 0; i < g_nwins; i++) if (g_wins[i]->h == h) return g_wins[i];
    return NULL;
}

static Win *add_win(HWND h, int kind)
{
    if (g_nwins == ARRAYSIZE(g_wins)) {
        log_line("too many windows: %p not managed", h);
        return NULL;
    }
    Win *w = calloc(1, sizeof *w);
    w->h = h;
    w->kind = kind;
    g_wins[g_nwins++] = w;
    return w;
}

static void free_picture(Win *w)
{
    if (w->dc) DeleteDC(w->dc);
    if (w->dib) DeleteObject(w->dib);
    if (w->section) CloseHandle(w->section);
    if (w->mid_dc) DeleteDC(w->mid_dc);
    if (w->mid) DeleteObject(w->mid);
    free(w->shown);
    w->dc = w->mid_dc = NULL;
    w->dib = w->mid = NULL;
    w->section = NULL;
    w->shown = w->bits = NULL;
    w->mid_k = 0;
}

static void remove_win(Win *w)
{
    for (int i = 0; i < g_nwins; i++) {
        if (g_wins[i] != w) continue;
        g_wins[i] = g_wins[--g_nwins];
        break;
    }
    for (int i = 0; i < g_ndcs; i++) if (g_dcs[i].w == w) g_dcs[i].w = NULL;   /* the game still holds it */
    if (w == g_mainw) {
        g_mainw = NULL;
        g_main = NULL;
    }
    free_picture(w);
    free(w);
}

static void remove_tree(HWND h)
{
    Win *w = find(h);
    if (!w) return;
    for (int i = g_nwins - 1; i >= 0; i--)
        if (i < g_nwins && g_wins[i]->kind == K_CHILD && g_wins[i]->parent == h) remove_win(g_wins[i]);
    remove_win(w);
}

static HBITMAP section_dib(Win *w, void **bits)
{
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), w->cw, -w->ch, 1, 32, BI_RGB } };
    return CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, bits, w->section, 0);
}

/* (Re)makes the client picture at w->cw x w->ch, keeping what fits of the old one. */
static void make_picture(Win *w, int cw, int ch)
{
    cw = max(1, cw);
    ch = max(1, ch);
    if (w->dc && cw == w->cw && ch == w->ch) return;
    HDC old_dc = w->dc;
    HBITMAP old_dib = w->dib;
    HANDLE old_section = w->section;
    int ow = w->cw, oh = w->ch;
    if (w->mid_dc) DeleteDC(w->mid_dc);
    if (w->mid) DeleteObject(w->mid);
    free(w->shown);
    w->mid_dc = NULL;
    w->mid = NULL;
    w->mid_k = 0;
    w->cw = cw;
    w->ch = ch;
    w->section = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, cw * ch * 4, NULL);
    w->dc = CreateCompatibleDC(NULL);
    w->dib = section_dib(w, (void **)&w->bits);
    SelectObject(w->dc, w->dib);
    HBRUSH bg = (HBRUSH)GetClassLongPtrA(w->h, GCLP_HBRBACKGROUND);
    RECT r = { 0, 0, cw, ch };
    FillRect(w->dc, &r, bg && (ULONG_PTR)bg > COLOR_MENUHILIGHT + 1 ? bg : GetStockObject(WHITE_BRUSH));
    if (old_dc) {
        BitBlt(w->dc, 0, 0, min(ow, cw), min(oh, ch), old_dc, 0, 0, SRCCOPY);
        DeleteDC(old_dc);
        DeleteObject(old_dib);
        CloseHandle(old_section);       /* game DCs still mapping it keep it alive */
    }
    w->shown = malloc((size_t)cw * ch * 4);
    w->shown_valid = FALSE;
    for (int i = 0; i < g_ndcs; i++)
        if (g_dcs[i].w == w) log_line("window %p resized to %dx%d while the game holds a DC", w->h, cw, ch);
}

/* ---- mapping between the virtual screen and the real one ---- */

static int rx(int v) { return (int)floor(v * g_sx + 0.5); }
static int ry(int v) { return (int)floor(v * g_sy + 0.5); }

static void fit_picture(void)
{
    RECT rc;
    real_GetClientRect(g_main, &rc);
    int aw = rc.right, ah = rc.bottom, w = aw, h = ah;
    int k = min(aw / VW, ah / VH);
    if (cfg.fit == FIT_INTEGER && k >= 1) {
        w = VW * k;
        h = VH * k;
    } else if (cfg.fit != FIT_STRETCH) {
        if (aw * VH > ah * VW) w = MulDiv(ah, VW, VH);
        else h = MulDiv(aw, VH, VW);
    }
    SetRect(&g_dst, (aw - w) / 2, (ah - h) / 2, (aw - w) / 2 + w, (ah - h) / 2 + h);
}

static void update_mapping(void)
{
    if (!g_main) return;
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    fit_picture();
    POINT p = { g_dst.left, g_dst.top };
    ClientToScreen(g_main, &p);
    dpi_leave(old);
    g_o = p;
    g_sx = max(1, g_dst.right - g_dst.left) / (double)VW;
    g_sy = max(1, g_dst.bottom - g_dst.top) / (double)VH;
}

/* Virtual screen position of a managed window's client origin. */
static POINT client_origin(Win *w)
{
    POINT p = { 0, 0 };
    if (w->kind == K_DIALOG) {
        p.x = w->v.left + w->frame.left;
        p.y = w->v.top + w->frame.top;
    } else if (w->kind == K_CHILD) {
        Win *pw = find(w->parent);
        if (pw) p = client_origin(pw);
        p.x += w->v.left;
        p.y += w->v.top;
    }
    return p;
}

/* Text controls (the name box, the map's buttons) use the 96 dpi system font, as the game never sets one: give
   them a TrueType font of the same size (16 px cell, bold) times the picture scale. */
static void scale_font(Win *w)
{
    static HFONT font;
    static int font_h;
    char cls[16];
    if (!GetClassNameA(w->h, cls, sizeof cls) ||
        (lstrcmpiA(cls, "Edit") && lstrcmpiA(cls, "Button") && lstrcmpiA(cls, "Static"))) return;
    int h = max(8, ry(16));
    if (h != font_h) {
        HFONT f = CreateFontA(h, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, VARIABLE_PITCH | FF_SWISS, "Arial");
        if (!f) return;
        font = f;                       /* the old one stays: controls may still use it until they are told */
        font_h = h;
    }
    if ((HFONT)SendMessageA(w->h, WM_GETFONT, 0, 0) != font) SendMessageA(w->h, WM_SETFONT, (WPARAM)font, TRUE);
}

static void place_child(Win *w)
{
    Win *pw = find(w->parent);
    if (!pw) return;
    scale_font(w);
    int ox = pw->kind == K_MAIN ? g_dst.left : 0, oy = pw->kind == K_MAIN ? g_dst.top : 0;
    int x = ox + rx(w->v.left), y = oy + ry(w->v.top);
    int cx = max(1, rx(w->v.right) - rx(w->v.left)), cy = max(1, ry(w->v.bottom) - ry(w->v.top));
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    g_placing = TRUE;
    real_SetWindowPos(w->h, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
    g_placing = FALSE;
    dpi_leave(old);
}

static void place_dialog(Win *w, HWND after, UINT flags)
{
    POINT o = client_origin(w);
    RECT r = { g_o.x + rx(o.x), g_o.y + ry(o.y), 0, 0 };
    r.right = r.left + max(1, rx(w->cw));
    r.bottom = r.top + max(1, ry(w->ch));
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    AdjustWindowRectExForDpi(&r, GetWindowLongA(w->h, GWL_STYLE), FALSE, GetWindowLongA(w->h, GWL_EXSTYLE), GetDpiForWindow(w->h));
    g_placing = TRUE;
    real_SetWindowPos(w->h, after, r.left, r.top, r.right - r.left, r.bottom - r.top,
                      (flags & ~(SWP_NOMOVE | SWP_NOSIZE)) | (after ? 0 : SWP_NOZORDER) | SWP_NOACTIVATE);
    g_placing = FALSE;
    dpi_leave(old);
    for (int i = 0; i < g_nwins; i++)
        if (g_wins[i]->kind == K_CHILD && g_wins[i]->parent == w->h) place_child(g_wins[i]);
}

static void place_all(void)
{
    update_mapping();
    for (int i = 0; i < g_nwins; i++) {
        Win *w = g_wins[i];
        if (w->kind == K_DIALOG) place_dialog(w, NULL, 0);
        else if (w->kind == K_CHILD && w->parent == g_main) place_child(w);
    }
}

/* ---- showing the pictures ---- */

static HDC make_dib_dc(int w, int h, HBITMAP *bmp)
{
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB } };
    void *p;
    HDC dc = CreateCompatibleDC(NULL);
    *bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &p, NULL, 0);
    SelectObject(dc, *bmp);
    return dc;
}

/* GDI: the picture of w into dst of dc */
static void blit_scaled(HDC dc, const RECT *dst, Win *w)
{
    int dw = dst->right - dst->left, dh = dst->bottom - dst->top;
    BOOL exact = dw % w->cw == 0 && dh % w->ch == 0 && dw / w->cw == dh / w->ch;
    if (cfg.filter == FILTER_NEAREST || exact) {
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchBlt(dc, dst->left, dst->top, dw, dh, w->dc, 0, 0, w->cw, w->ch, SRCCOPY);
    } else if (cfg.filter == FILTER_SMOOTH || dw < w->cw || dh < w->ch) {
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, dst->left, dst->top, dw, dh, w->dc, 0, 0, w->cw, w->ch, SRCCOPY);
    } else {
        /* sharp: blow the pixels up to the next whole multiple, then average down to the window size */
        int k = max((dw + w->cw - 1) / w->cw, (dh + w->ch - 1) / w->ch);
        if (k != w->mid_k) {
            if (w->mid_dc) DeleteDC(w->mid_dc);
            if (w->mid) DeleteObject(w->mid);
            w->mid_dc = make_dib_dc(w->cw * k, w->ch * k, &w->mid);
            w->mid_k = k;
        }
        StretchBlt(w->mid_dc, 0, 0, w->cw * k, w->ch * k, w->dc, 0, 0, w->cw, w->ch, SRCCOPY);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, dst->left, dst->top, dw, dh, w->mid_dc, 0, 0, w->cw * k, w->ch * k, SRCCOPY);
    }
}

static void present_main_gdi(Win *w)
{
    RECT rc;
    real_GetClientRect(w->h, &rc);
    HDC dc = real_GetDC(w->h);
    HBRUSH black = GetStockObject(BLACK_BRUSH);
    RECT bars[4] = {
        { 0, 0, rc.right, g_dst.top }, { 0, g_dst.bottom, rc.right, rc.bottom },
        { 0, g_dst.top, g_dst.left, g_dst.bottom }, { g_dst.right, g_dst.top, rc.right, g_dst.bottom },
    };
    for (int i = 0; i < 4; i++) if (!IsRectEmpty(&bars[i])) FillRect(dc, &bars[i], black);
    blit_scaled(dc, &g_dst, w);
    real_ReleaseDC(w->h, dc);
}

static void save_shot(Win *w)
{
    static DWORD every, next;
    if (!every) {
        char v[16];
        every = GetEnvironmentVariableA("NETHERGATE_SHOTS", v, sizeof v) ? max(1, atoi(v)) * 1000 : MAXDWORD;
        next = GetTickCount() + every;
    }
    if (every == MAXDWORD || GetTickCount() < next) return;
    next += every;
    char path[MAX_PATH];
    game_path(path, "shots");
    CreateDirectoryA(path, NULL);
    wsprintfA(path + lstrlenA(path), "\\%08lu.bmp", GetTickCount());
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD size = w->cw * w->ch * 4, n;
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof(BITMAPINFOHEADER) + size, 0, 0, sizeof fh + sizeof(BITMAPINFOHEADER) };
    BITMAPINFOHEADER ih = { sizeof ih, w->cw, -w->ch, 1, 32, BI_RGB };
    WriteFile(f, &fh, sizeof fh, &n, NULL);
    WriteFile(f, &ih, sizeof ih, &n, NULL);
    WriteFile(f, w->bits, size, &n, NULL);
    CloseHandle(f);
}

/* Shows a top-level window's picture if it changed (or always with force). */
static void present(Win *w, BOOL force)
{
    if (!w || w->kind == K_CHILD || !w->dc || !IsWindowVisible(w->h) || IsIconic(w->h)) return;
    GdiFlush();
    size_t size = (size_t)w->cw * w->ch * 4;
    if (!force && w->shown_valid && !memcmp(w->bits, w->shown, size)) return;
    memcpy(w->shown, w->bits, size);
    w->shown_valid = TRUE;
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    if (w->kind == K_MAIN) {
        fit_picture();
        static const int gpu_filter[] = { [FILTER_NEAREST] = 0, [FILTER_SHARP] = 1, [FILTER_SMOOTH] = 2 };
        if (!cfg.gpu || !gpu_present(w->h, w->bits, w->cw, w->ch, &g_dst, gpu_filter[cfg.filter])) present_main_gdi(w);
        save_shot(w);
    } else {
        RECT rc;
        real_GetClientRect(w->h, &rc);
        HDC dc = real_GetDC(w->h);
        blit_scaled(dc, &rc, w);
        real_ReleaseDC(w->h, dc);
    }
    dpi_leave(old);
}

static void present_changed(void)
{
    for (int i = 0; i < g_nwins; i++) present(g_wins[i], FALSE);
    g_last_poll = real_GetTickCount();
}

void display_poll(void)
{
    if (real_GetTickCount() - g_last_poll >= 15) present_changed();
}

/* ---- the game's DCs ---- */

static HDC acquire_dc(Win *w)
{
    if (g_ndcs == ARRAYSIZE(g_dcs)) {
        log_line("too many DCs held: window %p gets its own picture DC", w->h);
        return w->dc;
    }
    void *bits;
    HBITMAP bmp = section_dib(w, &bits);
    HDC dc = CreateCompatibleDC(NULL);
    g_dcs[g_ndcs].dc = dc;
    g_dcs[g_ndcs].bmp = bmp;
    g_dcs[g_ndcs].old = SelectObject(dc, bmp);
    g_dcs[g_ndcs].w = w;
    g_ndcs++;
    return dc;
}

/* TRUE when dc was one of ours */
static BOOL release_dc(HDC dc)
{
    for (int i = 0; i < g_ndcs; i++) {
        if (g_dcs[i].dc != dc) continue;
        Win *w = g_dcs[i].w;
        SelectObject(dc, g_dcs[i].old);
        DeleteDC(dc);
        DeleteObject(g_dcs[i].bmp);
        g_dcs[i] = g_dcs[--g_ndcs];
        present(w, FALSE);
        return TRUE;
    }
    return FALSE;
}

static HDC WINAPI my_GetDC(HWND h)
{
    Win *w = find(h);
    return w && w->kind != K_CHILD ? acquire_dc(w) : real_GetDC(h);
}

static int WINAPI my_ReleaseDC(HWND h, HDC dc)
{
    return release_dc(dc) ? 1 : real_ReleaseDC(h, dc);
}

static HDC WINAPI my_BeginPaint(HWND h, PAINTSTRUCT *ps)
{
    Win *w = find(h);
    if (!w || w->kind == K_CHILD) return real_BeginPaint(h, ps);
    PAINTSTRUCT real;
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    real_BeginPaint(h, &real);          /* validates the real window */
    real_EndPaint(h, &real);
    dpi_leave(old);
    memset(ps, 0, sizeof *ps);
    ps->hdc = acquire_dc(w);
    SetRect(&ps->rcPaint, 0, 0, w->cw, w->ch);
    return ps->hdc;
}

static BOOL WINAPI my_EndPaint(HWND h, const PAINTSTRUCT *ps)
{
    return release_dc(ps->hdc) ? TRUE : real_EndPaint(h, ps);
}

static BOOL WINAPI my_InvalidateRect(HWND h, const RECT *r, BOOL erase)
{
    Win *w = find(h);
    return real_InvalidateRect(h, w && w->kind != K_CHILD ? NULL : r, erase);
}

/* ---- geometry ---- */

static void set_virtual_rect(Win *w, int x, int y, int cx, int cy, UINT flags)
{
    if (!(flags & SWP_NOMOVE)) OffsetRect(&w->v, x - w->v.left, y - w->v.top);
    if (!(flags & SWP_NOSIZE)) {
        w->v.right = w->v.left + cx;
        w->v.bottom = w->v.top + cy;
    }
    if (w->kind == K_DIALOG)
        make_picture(w, (w->v.right - w->v.left) - w->frame.left - w->frame.right,
                     (w->v.bottom - w->v.top) - w->frame.top - w->frame.bottom);
}

static BOOL WINAPI my_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    Win *w = find(h);
    if (!w || (flags & (SWP_NOMOVE | SWP_NOSIZE)) == (SWP_NOMOVE | SWP_NOSIZE))
        return real_SetWindowPos(h, after, x, y, cx, cy, flags);
    if (w->kind == K_MAIN)              /* we place the main window */
        return real_SetWindowPos(h, after, x, y, cx, cy, flags | SWP_NOMOVE | SWP_NOSIZE);
    set_virtual_rect(w, x, y, cx, cy, flags);
    log_debug("SetWindowPos %p -> virtual %ld,%ld %ldx%ld", h, w->v.left, w->v.top, w->v.right - w->v.left, w->v.bottom - w->v.top);
    if (w->kind == K_DIALOG) place_dialog(w, (flags & SWP_NOZORDER) ? NULL : after, flags);
    else place_child(w);
    return TRUE;
}

static BOOL WINAPI my_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL repaint)
{
    Win *w = find(h);
    if (!w) return real_MoveWindow(h, x, y, cx, cy, repaint);
    if (w->kind == K_MAIN) return TRUE;
    return my_SetWindowPos(h, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
}

static BOOL WINAPI my_GetWindowRect(HWND h, RECT *r)
{
    if (h == GetDesktopWindow()) {        /* also before the main window exists: the game sizes it from this */
        SetRect(r, 0, 0, VW, VH);
        return TRUE;
    }
    Win *w = find(h);
    if (!w) return real_GetWindowRect(h, r);
    if (w->kind == K_CHILD) {
        Win *pw = find(w->parent);
        POINT o = pw ? client_origin(pw) : (POINT){ 0, 0 };
        *r = w->v;
        OffsetRect(r, o.x, o.y);
    } else {
        *r = w->v;
    }
    return TRUE;
}

static BOOL WINAPI my_GetClientRect(HWND h, RECT *r)
{
    Win *w = find(h);
    if (!w) return real_GetClientRect(h, r);
    if (w->kind == K_CHILD) SetRect(r, 0, 0, w->v.right - w->v.left, w->v.bottom - w->v.top);
    else SetRect(r, 0, 0, w->cw, w->ch);
    return TRUE;
}

static BOOL WINAPI my_ScreenToClient(HWND h, POINT *p)
{
    Win *w = find(h);
    if (!w) return real_ScreenToClient(h, p);
    POINT o = client_origin(w);
    p->x -= o.x;
    p->y -= o.y;
    return TRUE;
}

static BOOL WINAPI my_GetCursorPos(POINT *p)
{
    if (!g_main) return real_GetCursorPos(p);
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    BOOL ok = real_GetCursorPos(p);
    dpi_leave(old);
    p->x = (LONG)floor((p->x - g_o.x) / g_sx);
    p->y = (LONG)floor((p->y - g_o.y) / g_sy);
    return ok;
}

/* ---- message loop: show what was drawn ---- */

static BOOL WINAPI my_GetMessageA(MSG *m, HWND h, UINT mn, UINT mx)
{
    present_changed();                  /* before waiting */
    return real_GetMessageA(m, h, mn, mx);
}

static BOOL WINAPI my_PeekMessageA(MSG *m, HWND h, UINT mn, UINT mx, UINT rm)
{
    BOOL r = real_PeekMessageA(m, h, mn, mx, rm);
    if (!r) {
        present_changed();
        MsgWaitForMultipleObjects(0, NULL, FALSE, 1, QS_ALLINPUT);   /* no spinning on an empty queue */
    } else {
        display_poll();
    }
    return r;
}

/* Busy waits on the clock: show the frames drawn meanwhile and give the CPU back. */
static DWORD WINAPI my_GetTickCount(void)
{
    static DWORD last, same;
    DWORD t = real_GetTickCount();
    if (t == last) {
        if (++same > 50) {
            Sleep(1);
            same = 0;
        }
    } else {
        last = t;
        same = 0;
    }
    display_poll();
    return t;
}

/* ---- cursors ---- */

/* The game's own cursors (loaded from its resources) are 32 x 32: show them at the picture's scale, rounded to a
   whole number, with crisp pixels. */
static struct { HCURSOR orig, big; int k; } g_cursors[32];
static int g_ncursors;

static HBITMAP scale_bitmap(HBITMAP src, int k, BOOL mono)
{
    BITMAP bm;
    if (!src || !GetObjectA(src, sizeof bm, &bm)) return NULL;
    HDC screen = GetDC(NULL), a = CreateCompatibleDC(screen), b = CreateCompatibleDC(screen);
    HBITMAP dst = mono ? CreateBitmap(bm.bmWidth * k, bm.bmHeight * k, 1, 1, NULL)
                       : CreateCompatibleBitmap(screen, bm.bmWidth * k, bm.bmHeight * k);
    HGDIOBJ oa = SelectObject(a, src), ob = SelectObject(b, dst);
    SetStretchBltMode(b, COLORONCOLOR);
    StretchBlt(b, 0, 0, bm.bmWidth * k, bm.bmHeight * k, a, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
    SelectObject(a, oa);
    SelectObject(b, ob);
    DeleteDC(a);
    DeleteDC(b);
    ReleaseDC(NULL, screen);
    return dst;
}

static HCURSOR scaled_cursor(HCURSOR h)
{
    int k = (int)floor(g_sx + 0.5);
    if (!cfg.scale_cursors || k < 2) return h;
    for (int i = 0; i < g_ncursors; i++) {
        if (g_cursors[i].orig != h) continue;
        if (g_cursors[i].k == k) return g_cursors[i].big;
        ICONINFO ii;
        if (!GetIconInfo(h, &ii)) return h;
        ICONINFO big = { FALSE, ii.xHotspot * k + k / 2, ii.yHotspot * k + k / 2,
                         scale_bitmap(ii.hbmMask, k, TRUE), scale_bitmap(ii.hbmColor, k, FALSE) };
        HCURSOR c = CreateIconIndirect(&big);
        DeleteObject(ii.hbmMask);
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        DeleteObject(big.hbmMask);
        if (big.hbmColor) DeleteObject(big.hbmColor);
        if (!c) return h;
        if (g_cursors[i].big) DestroyCursor(g_cursors[i].big);
        g_cursors[i].big = c;
        g_cursors[i].k = k;
        log_debug("cursor %p scaled %dx", h, k);
        return c;
    }
    return h;
}

static HCURSOR WINAPI my_LoadCursorA(HINSTANCE inst, LPCSTR name)
{
    HCURSOR h = real_LoadCursorA(inst, name);
    if (h && inst && g_ncursors < ARRAYSIZE(g_cursors)) g_cursors[g_ncursors++].orig = h;
    return h;
}

static HCURSOR WINAPI my_SetCursor(HCURSOR h)
{
    return real_SetCursor(h ? scaled_cursor(h) : h);
}

/* ---- the main window ---- */

static void place_window(void)
{
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoA(MonitorFromWindow(g_main, MONITOR_DEFAULTTOPRIMARY), &mi);
    BOOL visible = IsWindowVisible(g_main);
    g_placing = TRUE;
    if (cfg.fullscreen) {
        RECT m = mi.rcMonitor;
        SetWindowLongA(g_main, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN | (visible ? WS_VISIBLE : 0));
        real_SetWindowPos(g_main, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
    } else {
        DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | (visible ? WS_VISIBLE : 0);
        UINT dpi = GetDpiForWindow(g_main);
        RECT work = mi.rcWork, frame = { 0, 0, 0, 0 };
        AdjustWindowRectExForDpi(&frame, style, GetMenu(g_main) != NULL, 0, dpi);
        int fw = frame.right - frame.left, fh = frame.bottom - frame.top;
        /* auto: the biggest whole multiple that fits, unless it wastes much of the screen; then a fraction
           (the sharp filter keeps it crisp) */
        double k = cfg.scale;
        if (k <= 0) {
            double fit = min((double)(work.right - work.left - fw) / VW, (double)(work.bottom - work.top - fh) / VH);
            k = floor(fit) >= 1 && floor(fit) / fit >= 0.85 ? floor(fit) : max(1.0, fit * 0.95);
        }
        int w = (int)(VW * k + 0.5) + fw, h = (int)(VH * k + 0.5) + fh;
        SetWindowLongA(g_main, GWL_STYLE, style);
        real_SetWindowPos(g_main, HWND_NOTOPMOST, work.left + max(0, (work.right - work.left - w) / 2),
                          work.top + max(0, (work.bottom - work.top - h) / 2), w, h, SWP_FRAMECHANGED);
        log_line("window: scale %.2f, %dx%d at %u dpi", k, w, h, dpi);
    }
    g_placing = FALSE;
    dpi_leave(old);
    place_all();
    if (visible) present(g_mainw, TRUE);
}

static void toggle_fullscreen(void)
{
    cfg.fullscreen = !cfg.fullscreen;
    WritePrivateProfileStringA("Display", "Mode", cfg.fullscreen ? "fullscreen" : "window", g_ini);
    place_window();
    real_InvalidateRect(g_main, NULL, FALSE);
}

static LPARAM to_virtual(Win *w, LPARAM lp)
{
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    if (w->kind == K_MAIN) {
        x -= g_dst.left;
        y -= g_dst.top;
    }
    int vx = (int)floor(x / g_sx), vy = (int)floor(y / g_sy);
    vx = max(0, min(w->cw - 1, vx));
    vy = max(0, min(w->ch - 1, vy));
    return MAKELPARAM(vx, vy);
}

static LRESULT CALLBACK win_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    Win *w = find(h);
    if (!w) return DefWindowProcA(h, msg, wp, lp);
    WNDPROC proc = w->proc;
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;                       /* our picture covers the whole client */
    case WM_PAINT: {
        LRESULT r = call_game(proc, h, msg, wp, lp);
        if ((w = find(h)) != NULL) {
            present(w, TRUE);
            DPI_AWARENESS_CONTEXT old = dpi_enter();
            ValidateRect(h, NULL);
            dpi_leave(old);
        }
        return r;
    }
    case WM_SIZE:
        if (w->kind == K_MAIN && wp != SIZE_MINIMIZED && !g_placing) {
            place_all();
            present(w, TRUE);
        }
        lp = MAKELPARAM(w->cw, w->ch);
        break;
    case WM_MOVE:
        if (w->kind == K_MAIN && !g_placing) place_all();
        break;
    case WM_WINDOWPOSCHANGED: {
        const WINDOWPOS *wpos = (const WINDOWPOS *)lp;
        if (w->kind == K_DIALOG && !g_placing && !(wpos->flags & SWP_NOMOVE)) {
            /* the player dragged it: follow on the virtual screen */
            POINT o = { 0, 0 };
            DPI_AWARENESS_CONTEXT old = dpi_enter();
            ClientToScreen(h, &o);
            dpi_leave(old);
            int vx = (int)floor((o.x - g_o.x) / g_sx + 0.5) - w->frame.left;
            int vy = (int)floor((o.y - g_o.y) / g_sy + 0.5) - w->frame.top;
            OffsetRect(&w->v, vx - w->v.left, vy - w->v.top);
        }
        if (wpos->flags & SWP_SHOWWINDOW) w->shown_valid = FALSE;
        break;
    }
    case WM_SHOWWINDOW:
        w->shown_valid = FALSE;
        break;
    case WM_NCDESTROY: {
        LRESULT r = call_game(proc, h, msg, wp, lp);
        remove_tree(h);
        return r;
    }
    case WM_SYSKEYDOWN:
        if (w->kind == K_MAIN && wp == VK_RETURN && (lp & (1 << 29))) {
            toggle_fullscreen();
            return 0;
        }
        break;
    case WM_SYSCHAR:
        if (wp == VK_RETURN) return 0;  /* no beep for Alt+Enter */
        break;
    case WM_KEYDOWN:
        if (w->kind == K_MAIN && wp == VK_F11) {
            toggle_fullscreen();
            return 0;
        }
        break;
    case WM_GETMINMAXINFO:
        if (w->kind == K_MAIN) {
            MINMAXINFO *mm = (MINMAXINFO *)lp;
            RECT r = { 0, 0, VW / 2, VH / 2 };
            AdjustWindowRectExForDpi(&r, GetWindowLongA(h, GWL_STYLE), GetMenu(h) != NULL, 0, GetDpiForWindow(h));
            mm->ptMinTrackSize.x = r.right - r.left;
            mm->ptMinTrackSize.y = r.bottom - r.top;
            return 0;
        }
        break;
    case WM_DPICHANGED:
        if (w->kind == K_MAIN) {
            const RECT *r = (const RECT *)lp;
            if (!cfg.fullscreen)
                real_SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        } else {
            place_dialog(w, NULL, 0);
        }
        return 0;
    default:
        if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL) {
            LPARAM v = to_virtual(w, lp);
            if (msg != WM_MOUSEMOVE)
                log_debug("mouse 0x%x on %p at %d,%d -> %d,%d", msg, h, (short)LOWORD(lp), (short)HIWORD(lp),
                          (short)LOWORD(v), (short)HIWORD(v));
            lp = v;
        }
        break;
    }
    return call_game(proc, h, msg, wp, lp);
}

static void subclass(Win *w)
{
    w->proc = (WNDPROC)SetWindowLongPtrA(w->h, GWLP_WNDPROC, (LONG_PTR)win_proc);
}

static BOOL is_class(LPCSTR cls, const char *name)
{
    return cls && !IS_INTRESOURCE(cls) && !lstrcmpiA(cls, name);
}

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int cx, int cy,
                                      HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    Win *pw = (style & WS_CHILD) ? find(parent) : NULL;
    DPI_AWARENESS_CONTEXT old;
    HWND h;

    if (!g_main && !(style & WS_CHILD) && is_class(cls, "Nethergate")) {
        old = dpi_enter();
        h = real_CreateWindowExA(ex, cls, title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                 VW, VH, parent, menu, inst, param);
        dpi_leave(old);
        if (!h) return NULL;
        Win *w = add_win(h, K_MAIN);
        if (!w) return h;
        g_main = h;
        g_mainw = w;
        SetRect(&w->v, 0, 0, VW, VH);
        make_picture(w, VW, VH);
        subclass(w);
        place_window();
        if (style & WS_VISIBLE) ShowWindow(h, SW_SHOW);
        log_line("main window %p: game style 0x%lx %dx%d -> virtual screen %dx%d", h, style, cx, cy, VW, VH);
        return h;
    }
    if (g_main && !(style & WS_CHILD) && is_class(cls, "Nethergate Dialogs")) {
        old = dpi_enter();
        h = real_CreateWindowExA(ex, cls, title, style | WS_CLIPCHILDREN, 0, 0, cx, cy, parent ? parent : g_main, menu, inst, param);
        dpi_leave(old);
        if (!h) return NULL;
        Win *w = add_win(h, K_DIALOG);
        if (!w) return h;
        w->frame = k_dialog_frame;
        SetRect(&w->v, x, y, x + cx, y + cy);
        set_virtual_rect(w, x, y, cx, cy, 0);
        subclass(w);
        place_dialog(w, NULL, 0);
        log_debug("dialog window %p: style 0x%lx %d,%d %dx%d, frame %ld,%ld,%ld,%ld", h, style, x, y, cx, cy,
                  w->frame.left, w->frame.top, w->frame.right, w->frame.bottom);
        return h;
    }
    if (pw && pw->kind != K_CHILD) {
        old = dpi_enter();
        h = real_CreateWindowExA(ex, cls, title, style, 0, 0, max(1, cx), max(1, cy), parent, menu, inst, param);
        dpi_leave(old);
        if (!h) return NULL;
        Win *w = add_win(h, K_CHILD);
        if (!w) return h;
        w->parent = parent;
        SetRect(&w->v, x, y, x + cx, y + cy);
        place_child(w);
        log_debug("control %p (%s) in %p: %d,%d %dx%d", h, IS_INTRESOURCE(cls) ? "#" : cls, parent, x, y, cx, cy);
        return h;
    }
    return real_CreateWindowExA(ex, cls, title, style, x, y, cx, cy, parent, menu, inst, param);
}

/* The automap (dialog 1046, modeless, owned by the main window) is a real dialog the game draws in: it becomes
   one of our dialog windows as soon as it exists (WM_INITDIALOG, where the game already places it). */
static DLGPROC g_map_proc;

static BOOL CALLBACK adopt_child(HWND c, LPARAM lp)
{
    HWND d = (HWND)lp;
    if (GetParent(c) != d || find(c)) return TRUE;
    double f = GetDpiForWindow(d) / 96.0;
    RECT r;
    real_GetWindowRect(c, &r);
    MapWindowPoints(NULL, d, (POINT *)&r, 2);
    Win *w = add_win(c, K_CHILD);
    if (!w) return FALSE;
    w->parent = d;
    SetRect(&w->v, (int)floor(r.left / f + 0.5), (int)floor(r.top / f + 0.5), (int)floor(r.right / f + 0.5), (int)floor(r.bottom / f + 0.5));
    return TRUE;
}

static INT_PTR CALLBACK map_proc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_INITDIALOG && !find(d)) {
        DPI_AWARENESS_CONTEXT old = dpi_enter();
        double f = GetDpiForWindow(d) / 96.0;
        RECT wr, cr;
        real_GetWindowRect(d, &wr);
        real_GetClientRect(d, &cr);
        Win *w = add_win(d, K_DIALOG);
        if (w) {
            SetWindowLongA(d, GWL_STYLE, GetWindowLongA(d, GWL_STYLE) | WS_CLIPCHILDREN);
            w->frame = k_dialog_frame;
            int cw = (int)floor(cr.right / f + 0.5), ch = (int)floor(cr.bottom / f + 0.5);
            SetRect(&w->v, 0, 0, cw + w->frame.left + w->frame.right, ch + w->frame.top + w->frame.bottom);
            set_virtual_rect(w, 0, 0, w->v.right, w->v.bottom, 0);
            EnumChildWindows(d, adopt_child, (LPARAM)d);
            subclass(w);
            place_dialog(w, NULL, 0);
            log_line("map dialog %p adopted: client %dx%d (real %ldx%ld at %.2fx dpi)", d, cw, ch, cr.right, cr.bottom, f);
        }
        dpi_leave(old);
    }
    if (!g_map_proc) return FALSE;
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    INT_PTR r = g_map_proc(d, msg, wp, lp);
    dpi_leave(old);
    return r;
}

static HWND WINAPI my_CreateDialogParamA(HINSTANCE inst, LPCSTR tmpl, HWND parent, DLGPROC proc, LPARAM lp)
{
    if (!g_main || parent != g_main || tmpl != MAKEINTRESOURCEA(1046))
        return real_CreateDialogParamA(inst, tmpl, parent, proc, lp);
    g_map_proc = proc;
    DPI_AWARENESS_CONTEXT old = dpi_enter();
    HWND h = real_CreateDialogParamA(inst, tmpl, parent, map_proc, lp);
    dpi_leave(old);
    return h;
}

static BOOL WINAPI my_DestroyWindow(HWND h)
{
    BOOL r = real_DestroyWindow(h);
    if (r) remove_tree(h);              /* controls are not subclassed: forget them here */
    return r;
}

void display_install_hooks(HMODULE exe)
{
    hook_iat(exe, "user32.dll", "CreateWindowExA", my_CreateWindowExA, (void **)&real_CreateWindowExA);
    hook_iat(exe, "user32.dll", "CreateDialogParamA", my_CreateDialogParamA, (void **)&real_CreateDialogParamA);
    hook_iat(exe, "user32.dll", "DestroyWindow", my_DestroyWindow, (void **)&real_DestroyWindow);
    hook_iat(exe, "user32.dll", "MoveWindow", my_MoveWindow, (void **)&real_MoveWindow);
    hook_iat(exe, "user32.dll", "SetWindowPos", my_SetWindowPos, (void **)&real_SetWindowPos);
    hook_iat(exe, "user32.dll", "GetWindowRect", my_GetWindowRect, (void **)&real_GetWindowRect);
    hook_iat(exe, "user32.dll", "GetClientRect", my_GetClientRect, (void **)&real_GetClientRect);
    hook_iat(exe, "user32.dll", "ScreenToClient", my_ScreenToClient, (void **)&real_ScreenToClient);
    hook_iat(exe, "user32.dll", "GetCursorPos", my_GetCursorPos, (void **)&real_GetCursorPos);
    hook_iat(exe, "user32.dll", "GetDC", my_GetDC, (void **)&real_GetDC);
    hook_iat(exe, "user32.dll", "ReleaseDC", my_ReleaseDC, (void **)&real_ReleaseDC);
    hook_iat(exe, "user32.dll", "BeginPaint", my_BeginPaint, (void **)&real_BeginPaint);
    hook_iat(exe, "user32.dll", "EndPaint", my_EndPaint, (void **)&real_EndPaint);
    hook_iat(exe, "user32.dll", "InvalidateRect", my_InvalidateRect, (void **)&real_InvalidateRect);
    hook_iat(exe, "user32.dll", "PeekMessageA", my_PeekMessageA, (void **)&real_PeekMessageA);
    hook_iat(exe, "user32.dll", "GetMessageA", my_GetMessageA, (void **)&real_GetMessageA);
    hook_iat(exe, "user32.dll", "LoadCursorA", my_LoadCursorA, (void **)&real_LoadCursorA);
    hook_iat(exe, "user32.dll", "SetCursor", my_SetCursor, (void **)&real_SetCursor);
    hook_iat(exe, "kernel32.dll", "GetTickCount", my_GetTickCount, (void **)&real_GetTickCount);
    /* our own calls must reach the system even when the game's import was not found */
    if (!real_GetTickCount) real_GetTickCount = GetTickCount;
}
