/* Nethergate Revived: our ddraw.dll, loaded by the unchanged Nethergate.exe (full v1.0.2) from the game folder. */
#pragma once
#include <windows.h>

/* log.c: nethergate_log.txt next to the game. [Debug] Log= in the ini or NETHERGATE_LOG_LEVEL: 0 off,
   1 (default) important, 2 debug. */
extern int g_log_level;
void log_open(void);
void log_line(const char *fmt, ...);
#define log_debug(...) do { if (g_log_level >= 2) log_line(__VA_ARGS__); } while (0)

/* main.c */
extern char g_dir[MAX_PATH];            /* game folder, with a trailing backslash */
extern char g_ini[MAX_PATH];            /* nethergate.ini in the game folder */
void hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig);
void game_path(char *out, const char *name);  /* name relative to the game folder -> full path */

/* display.c */
void display_config(void);
void display_install_hooks(HMODULE exe);
void display_poll(void);                /* from busy waits: shows what the game drew meanwhile */

/* help.c: WinHelp -> help\index.html in the browser */
void help_install_hooks(HMODULE exe);

/* lang.c: [Game] Language= (en, it): translated scenario files and exe texts */
void lang_install_hooks(HMODULE exe);
const char *lang_code(void);
