/* Translations. [Game] Language= in the ini (en, the default, changes nothing). For another language tools/lang.py
   builds Data\<lang>\{Roman,Celt,Shared,Outdoor}.dat (the scenario files with the translated text) and
   lang\<lang>.lng (the texts of the exe, Windows-1252, one per line):
     S<id>\t<text>               string table entry (the game reads them with LoadStringA)
     D<dialog>.<item>\t<text>    dialog item (the game reads them with GetDlgItemTextA while measuring a template)
     M<command>\t<text>[\t<accelerator>]   menu item
     P<English>\t<text>          menu popup
     X<address>\t<text>\t<references>   string in .data: its 4-byte references (hex addresses, from the
                                 relocation table) are pointed at the translation
     A<typed>\t<english>         typed riddle answer starting with <typed>: replaced by the English word
     B<n>\t<text>                label of the talk window's button n (0..8: Look Name Job Buy Sell Record Done
                                 Go Back Ask About...)
   The game opens the scenario files with the C library (CreateFileA): those of the language are opened instead. */
#include "common.h"
#include <stdlib.h>
#include <string.h>

typedef struct { char kind; unsigned id; const char *key; const char *text; const char *refs; } Entry;

static char g_lang[16] = "en";
static Entry *g_entries;
static int g_count;
static char *g_buf;
static int g_template[8], g_depth;      /* dialog templates being created (nested calls) */

static HANDLE (WINAPI *real_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static int (WINAPI *real_LoadStringA)(HINSTANCE, UINT, LPSTR, int);
static UINT (WINAPI *real_GetDlgItemTextA)(HWND, int, LPSTR, int);
static HWND (WINAPI *real_CreateDialogParamA)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
static INT_PTR (WINAPI *real_DialogBoxParamA)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);

const char *lang_code(void) { return g_lang; }

static const Entry *find(char kind, unsigned id, const char *key)
{
    for (int i = 0; i < g_count; i++)
        if (g_entries[i].kind == kind && (key ? !strcmp(g_entries[i].key, key) : g_entries[i].id == id))
            return &g_entries[i];
    return NULL;
}

static BOOL load(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    DWORD size = GetFileSize(f, NULL), got = 0;
    g_buf = malloc(size + 1);
    ReadFile(f, g_buf, size, &got, NULL);
    CloseHandle(f);
    g_buf[got] = 0;
    int lines = 0;
    for (DWORD i = 0; i < got; i++) lines += g_buf[i] == '\n';
    g_entries = calloc(lines + 1, sizeof(Entry));
    for (char *p = g_buf, *next; *p; p = next) {
        char *eol = strchr(p, '\n');
        next = eol ? eol + 1 : p + strlen(p);
        if (eol) *eol = 0;
        if (eol > p && eol[-1] == '\r') eol[-1] = 0;
        char *tab = strchr(p, '\t');
        if (!tab || g_count > lines) continue;
        *tab = 0;
        Entry *e = &g_entries[g_count++];
        e->kind = p[0];
        e->text = tab + 1;
        if (e->kind == 'P' || e->kind == 'A') e->key = p + 1;
        else if (e->kind == 'D') {
            char *dot;
            unsigned dlg = (unsigned)strtoul(p + 1, &dot, 10);
            e->id = dlg << 16 | (unsigned)strtoul(dot + 1, NULL, 10);
        }
        else e->id = (unsigned)strtoul(p + 1, NULL, e->kind == 'X' ? 16 : 10);
        char *extra = strchr(e->text, '\t');    /* M: "text<TAB>accelerator" stays one menu string */
        if (extra && e->kind != 'M') {
            *extra = 0;
            e->refs = extra + 1;
        }
    }
    return TRUE;
}

/* Points the exe's references to its .data strings at the translations (the texts stay in g_buf for good). */
static void patch_data_strings(HMODULE exe)
{
    ULONG_PTR delta = (ULONG_PTR)exe - 0x400000;
    int patched = 0, wrong = 0;
    for (int i = 0; i < g_count; i++) {
        const Entry *e = &g_entries[i];
        if (e->kind != 'X' || !e->refs) continue;
        for (const char *r = e->refs; *r; ) {
            char *end;
            DWORD *ref = (DWORD *)(strtoul(r, &end, 16) + delta);
            if (end == r) break;
            r = *end == ',' ? end + 1 : end;
            DWORD old;
            if (*ref != e->id + delta || !VirtualProtect(ref, 4, PAGE_READWRITE, &old)) {
                wrong++;
                continue;
            }
            *ref = (DWORD)(ULONG_PTR)e->text;
            VirtualProtect(ref, 4, old, &old);
            patched++;
        }
    }
    log_line("exe strings: %d references translated, %d did not match", patched, wrong);
}

/* The talk window's buttons: a table of 9 entries at 0x4cd000, label[16] then the RECT of the button in the talk
   window. The game draws the labels (mov eax, 0x4cd000 at 0x438441), hit-tests the rects and makes talk keys of the
   first 4 letters of Look/Name/Job, so the table keeps its English labels: only the drawing reads our copy with the
   B lines, and the rects are laid out again for the new widths (Arial bold 14, the game's font for them). */
static void patch_talk_buttons(HMODULE exe)
{
    static const char *english[9] = { "Look", "Name", "Job", "Buy", "Sell", "Record", "Done", "Go Back", "Ask About..." };
    static const int order[9] = { 0, 1, 2, 8, 3, 4, 5, 7, 6 };     /* left to right, as in the English layout */
    static char labels[9][32];
    ULONG_PTR delta = (ULONG_PTR)exe - 0x400000;
    BYTE *table = (BYTE *)exe + (0x4cd000 - 0x400000), *code = (BYTE *)exe + (0x438441 - 0x400000);
    int found = 0;
    for (int i = 0; i < 9; i++) {
        const Entry *e = find('B', (unsigned)i, NULL);
        found += e != NULL;
        lstrcpynA(labels[i], e ? e->text : english[i], 16);
        if (strcmp((char *)table + i * 32, english[i])) {
            log_line("talk buttons: unexpected table at 0x4cd000, not translated");
            return;
        }
    }
    if (!found) return;
    DWORD old;
    if (code[0] != 0xb8 || *(DWORD *)(code + 1) != 0x4cd000 + delta
        || !VirtualProtect(code + 1, 4, PAGE_EXECUTE_READWRITE, &old)) {
        log_line("talk buttons: unexpected code at 0x438441, not translated");
        return;
    }
    *(DWORD *)(code + 1) = (DWORD)(ULONG_PTR)labels;
    VirtualProtect(code + 1, 4, old, &old);

    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = CreateFontA(14, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, "Arial"), was = SelectObject(dc, font);
    int width[9], sum = 0;
    for (int i = 0; i < 9; i++) {
        SIZE sz;
        GetTextExtentPoint32A(dc, labels[i], lstrlenA(labels[i]), &sz);
        width[i] = sz.cx;
        sum += sz.cx;
    }
    SelectObject(dc, was);
    DeleteObject(font);
    DeleteDC(dc);
    RECT *r0 = (RECT *)(table + 16), *done = (RECT *)(table + 6 * 32 + 16);
    int left = r0->left, gap = (done->right - left - sum) / 8;
    if (gap > 12) gap = 12;
    if (gap < 2) log_line("talk buttons: the labels are %d pixels too wide", 2 * 8 - (done->right - left - sum));
    if (!VirtualProtect(table, 9 * 32, PAGE_READWRITE, &old)) return;
    for (int n = 0; n < 9; n++) {
        RECT *r = (RECT *)(table + order[n] * 32 + 16);
        r->left = left;
        r->right = left + width[order[n]] + (gap < 2 ? 2 : gap);
        left = r->right;
    }
    VirtualProtect(table, 9 * 32, old, &old);
    log_line("talk buttons: %d labels translated, gap %d", found, gap);
}

/* The talk window lights up the words of a reply whose first 4 letters are a talk key (FUN_00437fe0): letters,
   digits and the apostrophe make up a word, so "dell'Occhio" would be one word starting with "dell". With a
   translation the apostrophe separates words: the immediate 0x27 of the two "cmp byte ptr [ebp - x], 0x27" becomes
   0, which never occurs inside a text. */
static void patch_apostrophe(HMODULE exe)
{
    static const struct { DWORD at; BYTE code[7]; } sites[] = {
        {0x4385ec, {0x80, 0xbd, 0xe4, 0xf8, 0xff, 0xff, 0x27}},
        {0x438bfc, {0x80, 0xbd, 0x24, 0xf9, 0xff, 0xff, 0x27}},
    };
    for (int i = 0; i < 2; i++) {
        BYTE *p = (BYTE *)exe + (sites[i].at - 0x400000);
        DWORD old;
        if (memcmp(p, sites[i].code, 7) || !VirtualProtect(p + 6, 1, PAGE_EXECUTE_READWRITE, &old)) {
            log_line("talk words: unexpected code at 0x%lx, not patched", sites[i].at);
            continue;
        }
        p[6] = 0;
        VirtualProtect(p + 6, 1, old, &old);
    }
}

/* Riddles answered in a text box: the special cases of FUN_0044d620 call the box (FUN_0042eb80, which lowercases
   the text) and compare the first letters with English words fixed in the exe (shie, helm, glov, bone, none, exil,
   rave, gryp, smil...). Those calls go through riddle_box, which replaces an answer of the translation (A lines)
   by the English word. Left alone: the A-L-E-T code (0x44ead1), the generic text node (0x44b5bb, it compares with
   scenario strings, which are translated) and Ask About (0x412210, talk keys). */
typedef void (__cdecl *TextBox)(int dialog, char *text, int flag);
static TextBox real_text_box;

static void __cdecl riddle_box(int dialog, char *text, int flag)
{
    real_text_box(dialog, text, flag);
    for (int i = 0; i < g_count; i++) {
        const Entry *e = &g_entries[i];
        if (e->kind != 'A' || strncmp(text, e->key, strlen(e->key))) continue;
        log_line("riddle answer '%s' -> '%s'", text, e->text);
        lstrcpyA(text, e->text);      /* the buffers hold 256 bytes, the English words are short */
        return;
    }
    log_debug("riddle answer '%s'", text);
}

static void patch_riddles(HMODULE exe)
{
    static const DWORD sites[] = { 0x44e224, 0x44e284, 0x44e2e4, 0x44e80e, 0x44e88e, 0x44e91e, 0x44ecfe, 0x44ed53,
                                   0x44f375, 0x44f4a1 };
    BYTE *base = (BYTE *)exe;
    real_text_box = (TextBox)(base + (0x42eb80 - 0x400000));
    int patched = 0;
    for (int i = 0; i < (int)(sizeof sites / sizeof *sites); i++) {
        BYTE *p = base + (sites[i] - 0x400000);
        DWORD old;
        /* push 0x369 ; call 0x42eb80 */
        if (memcmp(p - 5, "\x68\x69\x03\x00\x00\xe8", 6) || p + 5 + *(LONG *)(p + 1) != (BYTE *)real_text_box
            || !VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old)) {
            log_line("riddles: unexpected code at 0x%lx, not patched", sites[i]);
            continue;
        }
        *(LONG *)(p + 1) = (LONG)((BYTE *)riddle_box - (p + 5));
        VirtualProtect(p + 1, 4, old, &old);
        patched++;
    }
    log_line("riddles: %d answer boxes hooked", patched);
}

/* ------------------------------------------------------------------ scenario files */

static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                    DWORD flags, HANDLE tmpl)
{
    static const char *const files[] = { "Roman.dat", "Celt.dat", "Shared.dat", "Outdoor.dat" };
    const char *slash = name ? strrchr(name, '\\') : NULL;
    if (slash && !(access & GENERIC_WRITE)) {
        for (int i = 0; i < 4; i++) {
            if (lstrcmpiA(slash + 1, files[i])) continue;
            char path[MAX_PATH];
            int dir = (int)(slash - name) + 1;  /* with the backslash (wsprintfA has no %.*s) */
            if (dir + lstrlenA(g_lang) + 1 + lstrlenA(files[i]) >= MAX_PATH) break;
            lstrcpynA(path, name, dir + 1);
            wsprintfA(path + dir, "%s\\%s", g_lang, files[i]);
            HANDLE h = real_CreateFileA(path, access, share, sa, disp, flags, tmpl);
            if (h != INVALID_HANDLE_VALUE) {
                log_debug("scenario file %s", path);
                return h;
            }
            log_line("%s is missing: English text", path);
        }
    }
    return real_CreateFileA(name, access, share, sa, disp, flags, tmpl);
}

/* ------------------------------------------------------------------ exe texts */

static int copy_text(const char *text, LPSTR buf, int size)
{
    if (!buf || size <= 0) return 0;
    lstrcpynA(buf, text, size);
    return lstrlenA(buf);
}

static int WINAPI my_LoadStringA(HINSTANCE inst, UINT id, LPSTR buf, int size)
{
    const Entry *e = find('S', id, NULL);
    log_debug("text: string %u%s", id, e ? "" : " (English)");
    return e ? copy_text(e->text, buf, size) : real_LoadStringA(inst, id, buf, size);
}

static UINT WINAPI my_GetDlgItemTextA(HWND dlg, int item, LPSTR buf, int size)
{
    const Entry *e = g_depth ? find('D', (unsigned)g_template[g_depth - 1] << 16 | (unsigned)item, NULL) : NULL;
    log_debug("text: dialog %d item %d%s", g_depth ? g_template[g_depth - 1] : -1, item, e ? "" : " (English)");
    return e ? (UINT)copy_text(e->text, buf, size) : real_GetDlgItemTextA(dlg, item, buf, size);
}

static HWND WINAPI my_CreateDialogParamA(HINSTANCE inst, LPCSTR tmpl, HWND parent, DLGPROC proc, LPARAM lp)
{
    if (g_depth == 8) return real_CreateDialogParamA(inst, tmpl, parent, proc, lp);
    g_template[g_depth++] = IS_INTRESOURCE(tmpl) ? (int)(ULONG_PTR)tmpl : -1;
    HWND h = real_CreateDialogParamA(inst, tmpl, parent, proc, lp);
    g_depth--;
    return h;
}

static INT_PTR WINAPI my_DialogBoxParamA(HINSTANCE inst, LPCSTR tmpl, HWND parent, DLGPROC proc, LPARAM lp)
{
    if (g_depth == 8) return real_DialogBoxParamA(inst, tmpl, parent, proc, lp);
    g_template[g_depth++] = IS_INTRESOURCE(tmpl) ? (int)(ULONG_PTR)tmpl : -1;
    INT_PTR r = real_DialogBoxParamA(inst, tmpl, parent, proc, lp);
    g_depth--;
    return r;
}

static int translate_menu(HMENU menu)
{
    int done = 0;
    int n = GetMenuItemCount(menu);
    for (int i = 0; i < n; i++) {
        char text[128];
        MENUITEMINFOA mi = { sizeof mi, MIIM_ID | MIIM_SUBMENU | MIIM_FTYPE };
        if (!GetMenuItemInfoA(menu, i, TRUE, &mi) || (mi.fType & MFT_SEPARATOR)) continue;
        const Entry *e = NULL;
        if (mi.hSubMenu) {
            GetMenuStringA(menu, i, text, sizeof text, MF_BYPOSITION);
            e = find('P', 0, text);
            done += translate_menu(mi.hSubMenu);
        } else {
            e = find('M', mi.wID, NULL);
        }
        if (!e) continue;
        MENUITEMINFOA set = { sizeof set, MIIM_STRING };
        set.dwTypeData = (char *)e->text;
        done += SetMenuItemInfoA(menu, i, TRUE, &set) != 0;
    }
    return done;
}

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    HWND hwnd = real_CreateWindowExA(ex, cls, title, style, x, y, w, h, parent, menu, inst, param);
    if (hwnd && !IS_INTRESOURCE(cls) && !lstrcmpA(cls, "Nethergate") && GetMenu(hwnd)) {
        log_line("menu: %d items translated", translate_menu(GetMenu(hwnd)));
        DrawMenuBar(hwnd);
    }
    return hwnd;
}

void lang_install_hooks(HMODULE exe)
{
    GetPrivateProfileStringA("Game", "Language", "en", g_lang, sizeof g_lang, g_ini);
    if (!g_lang[0] || !lstrcmpiA(g_lang, "en")) {
        lstrcpyA(g_lang, "en");
        return;
    }
    char path[MAX_PATH], name[40];
    wsprintfA(name, "lang\\%s.lng", g_lang);
    game_path(path, name);
    if (!load(path)) {
        log_line("language %s: %s is missing, English text", g_lang, path);
        lstrcpyA(g_lang, "en");
        return;
    }
    log_line("language %s: %d texts", g_lang, g_count);
    patch_data_strings(exe);
    patch_apostrophe(exe);
    patch_talk_buttons(exe);
    patch_riddles(exe);
    hook_iat(exe, "kernel32.dll", "CreateFileA", my_CreateFileA, (void **)&real_CreateFileA);
    hook_iat(exe, "user32.dll", "LoadStringA", my_LoadStringA, (void **)&real_LoadStringA);
    hook_iat(exe, "user32.dll", "GetDlgItemTextA", my_GetDlgItemTextA, (void **)&real_GetDlgItemTextA);
    hook_iat(exe, "user32.dll", "CreateDialogParamA", my_CreateDialogParamA, (void **)&real_CreateDialogParamA);
    hook_iat(exe, "user32.dll", "DialogBoxParamA", my_DialogBoxParamA, (void **)&real_DialogBoxParamA);
    hook_iat(exe, "user32.dll", "CreateWindowExA", my_CreateWindowExA, (void **)&real_CreateWindowExA);
}
