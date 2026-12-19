#ifndef DETECTOR_H
#define DETECTOR_H

#include <windows.h>
#include <stdbool.h>

#define MAX_PROCESS_NAME 260

typedef enum {
    GAME_FLAG_FULLSCREEN  = 1 << 0,
    GAME_FLAG_TOPMOST     = 1 << 1,
    GAME_FLAG_DX_LOADED   = 1 << 2,
    GAME_FLAG_NO_CAPTION  = 1 << 3,
    GAME_FLAG_HAS_GINPUT  = 1 << 4,
    GAME_FLAG_GAME_ENGINE = 1 << 5,
} GameFlags;

typedef enum {
    PROC_STATUS_NONE = 0,
    PROC_STATUS_WHITELIST,
    PROC_STATUS_BLACKLIST,
    PROC_STATUS_BUILTIN_GAME,
    PROC_STATUS_BUILTIN_IGNORE,
} ProcessListStatus;

typedef struct {
    DWORD  pid;
    char   processName[MAX_PROCESS_NAME];
    HWND   hwnd;
    char   windowTitle[256];
    int    flags;
} GameInfo;

typedef struct {
    const char *processName;
    const char *windowTitle;
    int         flags;
    int         winWidth;
    int         winHeight;
    int         monWidth;
    int         monHeight;
    bool        isToolWindow;
    bool        isMinimized;
    bool        modulesChecked;
} DetectContext;

bool detect_game(GameInfo *info);
bool detector_classify(const DetectContext *ctx);

int  whitelist_load(const char *path);
int  blacklist_load(const char *path);

int  whitelist_get_count(void);
const char *whitelist_get_entry(int index);
int  blacklist_get_count(void);
const char *blacklist_get_entry(int index);

bool is_user_whitelisted(const char *name);
bool is_user_blacklisted(const char *name);
bool is_known_game(const char *name);
bool is_known_non_game(const char *name);
ProcessListStatus detector_get_process_status(const char *name);

bool list_ensure_file(const char *path, bool is_whitelist);
bool list_add_entry(const char *path, const char *proc_name, bool is_whitelist);
bool list_remove_entry(const char *path, const char *proc_name);

#endif
