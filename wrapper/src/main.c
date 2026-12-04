/* Entry point of our ddraw.dll. Nethergate uses DirectDraw only to switch the screen to 800 x 600: our
   DirectDrawCreate says there is no DirectDraw, so the game never touches the screen mode and draws its
   640 x 480 layout. Everything else is in display.c (the game draws with GDI). */
#include "common.h"
#include <string.h>
#include <commdlg.h>
#include <mmsystem.h>

char g_dir[MAX_PATH];
char g_ini[MAX_PATH];

/* The one build we know: the full game v1.0.2 from Spiderweb Software's installer NethFullWinInstaller.exe
   (Nethergate.exe 8,384,512 bytes, June 2000). */
#define NETHERGATE_TIMESTAMP 0x394f8e3b

void hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig)
{
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; d++) {
        if (lstrcmpiA((char *)base + d->Name, dll)) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        IMAGE_THUNK_DATA *addrs = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, addrs++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (lstrcmpA((char *)ibn->Name, fn)) continue;
            DWORD old;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), PAGE_READWRITE, &old);
            *orig = (void *)addrs->u1.Function;
            addrs->u1.Function = (ULONG_PTR)repl;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), old, &old);
            return;
        }
    }
    log_line("hook_iat: %s!%s not imported", dll, fn);
}

void game_path(char *out, const char *name)
{
    lstrcpynA(out, g_dir, MAX_PATH);
    lstrcpynA(out + lstrlenA(out), name, MAX_PATH - lstrlenA(out));
}

/* The game: LoadLibraryA("DDRAW.DLL"), then DirectDrawCreate; on failure it keeps the screen as it is and,
   since our virtual desktop is 640 wide, uses its windowed 640 x 480 layout. */
HRESULT WINAPI px_DirectDrawCreate(GUID *guid, void **dd, void *outer)
{
    (void)guid;
    (void)outer;
    if (dd) *dd = NULL;
    log_line("DirectDrawCreate: no DirectDraw (the screen mode is never changed)");
    return E_FAIL;
}

/* Saved games: the game offers "nethergate.sav" without a folder, so Windows would start in Documents. Start in
   <game>\Saves instead; once the player picks a file, the game's buffer holds that full path and the next
   dialog starts there. */
static BOOL (WINAPI *real_GetOpenFileNameA)(OPENFILENAMEA *);
static BOOL (WINAPI *real_GetSaveFileNameA)(OPENFILENAMEA *);

static void saves_folder(OPENFILENAMEA *ofn)
{
    if (!ofn->lpstrFile || strpbrk(ofn->lpstrFile, "\\/:")) return;
    char path[MAX_PATH];
    game_path(path, "Saves");
    CreateDirectoryA(path, NULL);
    if ((DWORD)(lstrlenA(path) + 1 + lstrlenA(ofn->lpstrFile) + 1) > ofn->nMaxFile) return;
    lstrcatA(path, "\\");
    lstrcatA(path, ofn->lpstrFile);
    lstrcpyA(ofn->lpstrFile, path);
}

static BOOL WINAPI my_GetOpenFileNameA(OPENFILENAMEA *ofn)
{
    saves_folder(ofn);
    BOOL r = real_GetOpenFileNameA(ofn);
    log_line("open dialog: %s", r ? ofn->lpstrFile : "cancelled");
    return r;
}

static BOOL WINAPI my_GetSaveFileNameA(OPENFILENAMEA *ofn)
{
    saves_folder(ofn);
    BOOL r = real_GetSaveFileNameA(ofn);
    log_line("save dialog: %s", r ? ofn->lpstrFile : "cancelled");
    return r;
}

/* Debug only: which sounds the game plays and whether Windows plays them. */
static BOOL (WINAPI *real_PlaySoundA)(LPCSTR, HMODULE, DWORD);

static BOOL WINAPI my_PlaySoundA(LPCSTR sound, HMODULE mod, DWORD flags)
{
    BOOL r = real_PlaySoundA(sound, mod, flags);
    log_debug("PlaySound %s flags 0x%lx -> %d", !sound ? "(stop)" : (flags & SND_MEMORY) ? "(wave in memory)"
              : IS_INTRESOURCE(sound) ? "(resource)" : sound, flags, r);
    return r;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)inst;
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;

    GetModuleFileNameA(NULL, g_dir, MAX_PATH);
    char *slash = strrchr(g_dir, '\\');
    if (slash) slash[1] = 0;
    game_path(g_ini, "nethergate.ini");
    log_open();

    HMODULE exe = GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != NETHERGATE_TIMESTAMP) {
        log_line("unknown exe (timestamp 0x%08lx): no fixes", nt->FileHeader.TimeDateStamp);
        return TRUE;
    }
    log_line("Nethergate Revived: game folder %s", g_dir);
    display_config();
    display_install_hooks(exe);
    lang_install_hooks(exe);           /* after display: its CreateWindowExA / CreateDialogParamA come first */
    help_install_hooks(exe);
    hook_iat(exe, "comdlg32.dll", "GetOpenFileNameA", my_GetOpenFileNameA, (void **)&real_GetOpenFileNameA);
    hook_iat(exe, "comdlg32.dll", "GetSaveFileNameA", my_GetSaveFileNameA, (void **)&real_GetSaveFileNameA);
    if (g_log_level >= 2) hook_iat(exe, "winmm.dll", "PlaySoundA", my_PlaySoundA, (void **)&real_PlaySoundA);
    return TRUE;
}
