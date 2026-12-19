#include "detector.h"
#include <psapi.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static void to_lower_copy(char *dst, size_t dst_size, const char *src) {
    if (!dst || dst_size == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    while (src[i] && i < dst_size - 1) {
        dst[i] = (char)tolower((unsigned char)src[i]);
        i++;
    }
    dst[i] = '\0';
}

static bool str_contains_any_lower(const char *str, const char *substrings[], int count) {
    char lower[256];
    to_lower_copy(lower, sizeof(lower), str);

    for (int j = 0; j < count; j++) {
        if (strstr(lower, substrings[j]))
            return true;
    }
    return false;
}

static bool check_process_modules(HANDLE hProcess, int *flags) {
    HMODULE modules[1024];
    DWORD cbNeeded = 0;

    if (!EnumProcessModulesEx(hProcess, modules, sizeof(modules), &cbNeeded, LIST_MODULES_ALL)) {
        if (!EnumProcessModules(hProcess, modules, sizeof(modules), &cbNeeded))
            return false;
    }

    static const char *gfx_dlls[] = {
        "ddraw", "d3d9", "d3d10", "d3d10core", "d3d11", "d3d12",
        "opengl32", "vulkan-1",
    };
    static const char *game_input_dlls[] = {
        "xinput1_3", "xinput1_4", "xinput9_1_0", "xinputuap",
        "dinput8",
    };
    static const char *game_engine_dlls[] = {
        "unityplayer",
        "lwjgl",
        "steam_api",
        "eossdk",
        "fmodstudio", "fmod.dll", "fmod64.dll", "fmodex",
        "bink2w",
        "physx",
        "sdl2.dll", "sdl3.dll",
        "openal32", "soft_oal",
    };

    DWORD maxBytes = cbNeeded < sizeof(modules) ? cbNeeded : (DWORD)sizeof(modules);
    int count = (int)(maxBytes / sizeof(HMODULE));
    for (int i = 0; i < count; i++) {
        char name[MAX_PATH];
        if (!GetModuleBaseNameA(hProcess, modules[i], name, sizeof(name)))
            continue;

        if (str_contains_any_lower(name, gfx_dlls, sizeof(gfx_dlls) / sizeof(gfx_dlls[0])))
            *flags |= GAME_FLAG_DX_LOADED;

        if (str_contains_any_lower(name, game_input_dlls, sizeof(game_input_dlls) / sizeof(game_input_dlls[0])))
            *flags |= GAME_FLAG_HAS_GINPUT;

        if (str_contains_any_lower(name, game_engine_dlls, sizeof(game_engine_dlls) / sizeof(game_engine_dlls[0])))
            *flags |= GAME_FLAG_GAME_ENGINE;
    }
    return true;
}

bool is_known_non_game(const char *name) {
    if (!name || !*name) return false;
    char lower[MAX_PROCESS_NAME];
    to_lower_copy(lower, sizeof(lower), name);

    static const char *list[] = {
        /* Browsers */
        "firefox.exe", "chrome.exe", "msedge.exe", "opera.exe", "brave.exe",
        "vivaldi.exe", "arc.exe", "zen.exe", "waterfox.exe", "librewolf.exe", "floorp.exe",

        /* Media & audio players (often borderless / skinnable / topmost / DX-accelerated) */
        "wacup.exe", "winamp.exe", "aimp.exe", "aimp64.exe", "foobar2000.exe", "musicbee.exe", "qmmp.exe",
        "spotify.exe", "tidal.exe", "deezer.exe", "itunes.exe", "audacity.exe", "handbrake.exe",
        "vlc.exe", "mpv.exe", "mpc-hc.exe", "mpc-hc64.exe", "mpc-be.exe", "mpc-be64.exe",
        "potplayer.exe", "potplayer64.exe", "potplayermini64.exe", "potplayermini.exe", "wmplayer.exe",

        /* Terminals & editors / IDEs */
        "code.exe", "codep.exe", "cursor.exe", "windsurf.exe", "zed.exe",
        "windowsterminal.exe", "cmd.exe", "powershell.exe", "pwsh.exe",
        "alacritty.exe", "wezterm-gui.exe", "kitty.exe", "warp.exe",
        "devenv.exe", "idea64.exe", "rider64.exe", "clion64.exe",
        "sublime_text.exe", "notepad++.exe",

        /* Windows shell & system utilities */
        "explorer.exe", "mstsc.exe",
        "searchhost.exe", "searchapp.exe",
        "startmenuexperiencehost.exe",
        "shellexperiencehost.exe", "sihost.exe",
        "textinputhost.exe", "runtimebroker.exe",
        "taskhostw.exe", "applicationframehost.exe",
        "systemsettings.exe", "settingsapp.exe",
        "taskmgr.exe", "procexp64.exe", "processhacker.exe", "systeminformer.exe",

        /* Desktop customization & utilities */
        "rainmeter.exe",
        "wallpaper64.exe", "wallpaper32.exe", "wallpaperui.exe",
        "onedrive.exe",
        "powertoys.exe", "translucenttb.exe", "windhawk.exe",
        "everything.exe", "flow.launcher.exe",
        "sharex.exe", "greenshot.exe", "flameshot.exe",
        "xnviewmp.exe", "onecommander.exe", "totalcmd64.exe", "dopus.exe", "files.exe",
        "7zfm.exe", "winrar.exe",

        /* Communication & productivity */
        "discord.exe", "teams.exe", "zoom.exe", "slack.exe",
        "telegram.exe", "whatsapp.exe", "signal.exe", "element.exe",
        "obsidian.exe", "notion.exe", "onenote.exe",
        "winword.exe", "excel.exe", "powerpnt.exe", "outlook.exe", "thunderbird.exe", "soffice.bin",

        /* Game launchers (launchers are not games themselves) */
        "steam.exe", "epicgameslauncher.exe", "battle.net.exe",
        "galaxyclient.exe", "gog galaxy.exe",
        "eadesktop.exe", "ubisoftconnect.exe", "upc.exe",
        "riotclientux.exe", "riotclientservices.exe",
        "minecraftlauncher.exe", "prismlauncher.exe", "modrinth app.exe", "curseforge.exe",
        "hytalelauncher.exe", "hytale-launcher.exe",
        "playnite.desktopapp.exe",

        /* Streaming, creative & hardware utilities */
        "obs64.exe", "obs32.exe",
        "blender.exe", "photoshop.exe", "gimp-2.10.exe", "gimp-3.exe",
        "krita.exe", "paintdotnet.exe", "aseprite.exe", "figma.exe",
        "postman.exe", "insomnia.exe", "dbeaver.exe", "gitkraken.exe", "fork.exe",
        "msiafterburner.exe", "rtss.exe", "hwinfo64.exe", "cpuz.exe", "gpuz.exe",
        "lghub.exe", "icue.exe", "razercentral.exe",
        "nvcontainer.exe", "nvidia app.exe", "nvidia overlay.exe",
        NULL
    };

    for (int j = 0; list[j]; j++) {
        if (strcmp(lower, list[j]) == 0)
            return true;
    }
    return false;
}

bool is_known_game(const char *name) {
    if (!name || !*name) return false;
    char lower[MAX_PROCESS_NAME];
    to_lower_copy(lower, sizeof(lower), name);

    static const char *list[] = {
        "hytale.exe", "hytaleclient.exe",
        "minecraft.exe", "minecraft.windows.exe",
        "robloxplayerbeta.exe",
        "osu!.exe",
        "terraria.exe", "stardew valley.exe",
        "factorio.exe", "rimworldwin64.exe",
        "ck3.exe", "eu4.exe", "hoi4.exe", "stellaris.exe",
        "pcsx2.exe", "pcsx2-qt.exe", "dolphin.exe", "rpcs3.exe",
        "yuzu.exe", "ryujinx.exe", "citra.exe", "cemu.exe", "retroarch.exe",
        "cs2.exe", "dota2.exe",
        "league of legends.exe", "valorant-win64-shipping.exe",
        "retrobat.exe",
        "emulationstation.exe",
        NULL
    };

    for (int j = 0; list[j]; j++) {
        if (strcmp(lower, list[j]) == 0)
            return true;
    }
    return false;
}

static bool is_known_game_window(const char *proc_name, const char *window_title) {
    if (!proc_name || !*proc_name || !window_title || !*window_title)
        return false;

    char lower_proc[MAX_PROCESS_NAME];
    to_lower_copy(lower_proc, sizeof(lower_proc), proc_name);

    /* Minecraft Java Edition runs inside javaw.exe / java.exe */
    if (strcmp(lower_proc, "javaw.exe") == 0 || strcmp(lower_proc, "java.exe") == 0) {
        char lower_title[256];
        to_lower_copy(lower_title, sizeof(lower_title), window_title);
        if (strstr(lower_title, "minecraft") != NULL)
            return true;
    }

    return false;
}

/* ── User Lists (Blacklist / Whitelist) ─────────────────────────────── */

#define MAX_LIST_ENTRIES 256

static char user_blacklist[MAX_LIST_ENTRIES][MAX_PROCESS_NAME];
static int  user_blacklist_count = 0;

static char user_whitelist[MAX_LIST_ENTRIES][MAX_PROCESS_NAME];
static int  user_whitelist_count = 0;

static int load_list_file(const char *path,
                          char dst_list[][MAX_PROCESS_NAME],
                          int max_entries) {
    int count = 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;

    char line[512];
    while (fgets(line, sizeof(line), f) && count < max_entries) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;

        if (*p == '#' || *p == '\n' || *p == '\r' || *p == '\0')
            continue;

        char *end = p + strlen(p) - 1;
        while (end >= p && (*end == '\n' || *end == '\r' || *end == ' ' || *end == '\t'))
            *end-- = '\0';

        if (*p == '\0') continue;

        char lower[MAX_PROCESS_NAME];
        to_lower_copy(lower, sizeof(lower), p);

        /* Skip duplicate entries in file */
        bool dup = false;
        for (int j = 0; j < count; j++) {
            if (strcmp(dst_list[j], lower) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;

        strcpy(dst_list[count], lower);
        count++;
    }
    fclose(f);
    return count;
}

int blacklist_load(const char *path) {
    user_blacklist_count = load_list_file(path, user_blacklist, MAX_LIST_ENTRIES);
    return user_blacklist_count;
}

int whitelist_load(const char *path) {
    user_whitelist_count = load_list_file(path, user_whitelist, MAX_LIST_ENTRIES);
    return user_whitelist_count;
}

int blacklist_get_count(void) {
    return user_blacklist_count;
}

const char *blacklist_get_entry(int index) {
    if (index < 0 || index >= user_blacklist_count) return NULL;
    return user_blacklist[index];
}

int whitelist_get_count(void) {
    return user_whitelist_count;
}

const char *whitelist_get_entry(int index) {
    if (index < 0 || index >= user_whitelist_count) return NULL;
    return user_whitelist[index];
}

bool is_user_blacklisted(const char *name) {
    if (!name || !*name || user_blacklist_count == 0)
        return false;
    char lower[MAX_PROCESS_NAME];
    to_lower_copy(lower, sizeof(lower), name);
    for (int j = 0; j < user_blacklist_count; j++) {
        if (strcmp(lower, user_blacklist[j]) == 0)
            return true;
    }
    return false;
}

bool is_user_whitelisted(const char *name) {
    if (!name || !*name || user_whitelist_count == 0)
        return false;
    char lower[MAX_PROCESS_NAME];
    to_lower_copy(lower, sizeof(lower), name);
    for (int j = 0; j < user_whitelist_count; j++) {
        if (strcmp(lower, user_whitelist[j]) == 0)
            return true;
    }
    return false;
}

ProcessListStatus detector_get_process_status(const char *name) {
    if (!name || !*name) return PROC_STATUS_NONE;
    if (is_user_whitelisted(name)) return PROC_STATUS_WHITELIST;
    if (is_user_blacklisted(name)) return PROC_STATUS_BLACKLIST;
    if (is_known_game(name))       return PROC_STATUS_BUILTIN_GAME;
    if (is_known_non_game(name))   return PROC_STATUS_BUILTIN_IGNORE;
    return PROC_STATUS_NONE;
}

bool list_ensure_file(const char *path, bool is_whitelist) {
    if (!path || !*path) return false;
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
        return true;

    FILE *f = fopen(path, "w");
    if (!f) return false;

    if (is_whitelist) {
        fprintf(f,
            "# Optional whitelist - place this file next to the .exe to use it.\n"
            "# Process names listed here will always trigger game mode.\n"
            "# One per line, case-insensitive. Lines starting with # are ignored.\n"
            "#\n"
            "# Example:\n"
            "# minecraft.exe\n"
            "# pcsx2.exe\n");
    } else {
        fprintf(f,
            "# Optional blacklist - place this file next to the .exe to use it.\n"
            "# Process names listed here will never trigger game mode.\n"
            "# One per line, case-insensitive. Lines starting with # are ignored.\n"
            "#\n"
            "# Example:\n"
            "# wallpaper64.exe\n"
            "# spotify.exe\n");
    }
    fclose(f);
    return true;
}

bool list_add_entry(const char *path, const char *proc_name, bool is_whitelist) {
    if (!path || !*path || !proc_name || !*proc_name)
        return false;

    char target[MAX_PROCESS_NAME];
    to_lower_copy(target, sizeof(target), proc_name);
    if (!target[0]) return false;

    if (!list_ensure_file(path, is_whitelist))
        return false;

    /* Check if already present and whether file ends with newline */
    bool needs_newline = false;
    FILE *rf = fopen(path, "rb");
    if (rf) {
        char line[512];
        while (fgets(line, sizeof(line), rf)) {
            char *p = line;
            while (*p == ' ' || *p == '\t') p++;
            if (*p != '#' && *p != '\n' && *p != '\r' && *p != '\0') {
                char *end = p + strlen(p) - 1;
                while (end >= p && (*end == '\n' || *end == '\r' || *end == ' ' || *end == '\t'))
                    *end-- = '\0';
                char existing[MAX_PROCESS_NAME];
                to_lower_copy(existing, sizeof(existing), p);
                if (strcmp(existing, target) == 0) {
                    fclose(rf);
                    return true;
                }
            }
        }
        if (fseek(rf, -1, SEEK_END) == 0) {
            int last = fgetc(rf);
            if (last != '\n' && last != EOF)
                needs_newline = true;
        }
        fclose(rf);
    }

    FILE *af = fopen(path, "a");
    if (!af) return false;
    if (needs_newline) fputc('\n', af);
    fprintf(af, "%s\n", target);
    fclose(af);
    return true;
}

bool list_remove_entry(const char *path, const char *proc_name) {
    if (!path || !*path || !proc_name || !*proc_name)
        return false;

    FILE *rf = fopen(path, "rb");
    if (!rf) return false;

    char target[MAX_PROCESS_NAME];
    to_lower_copy(target, sizeof(target), proc_name);

    char tmp_path[MAX_PATH * 2 + 8];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    FILE *wf = fopen(tmp_path, "wb");
    if (!wf) {
        fclose(rf);
        return false;
    }

    bool removed = false;
    char line[512];
    while (fgets(line, sizeof(line), rf)) {
        char copy[512];
        strncpy(copy, line, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';

        char *p = copy;
        while (*p == ' ' || *p == '\t') p++;
        bool match = false;
        if (*p != '#' && *p != '\n' && *p != '\r' && *p != '\0') {
            char *end = p + strlen(p) - 1;
            while (end >= p && (*end == '\n' || *end == '\r' || *end == ' ' || *end == '\t'))
                *end-- = '\0';
            char entry[MAX_PROCESS_NAME];
            to_lower_copy(entry, sizeof(entry), p);
            if (strcmp(entry, target) == 0)
                match = true;
        }

        if (match) {
            removed = true;
        } else {
            fputs(line, wf);
        }
    }

    fclose(rf);
    fclose(wf);

    if (removed) {
        if (!MoveFileExA(tmp_path, path, MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileA(tmp_path);
            return false;
        }
    } else {
        DeleteFileA(tmp_path);
    }
    return removed;
}

bool detector_classify(const DetectContext *ctx) {
    if (!ctx || !ctx->processName || !ctx->processName[0])
        return false;

    if (ctx->isMinimized)
        return false;

    /* User lists take priority over built-in lists and heuristics.
     * Whitelist takes priority over blacklist. */
    if (is_user_whitelisted(ctx->processName))
        return true;

    if (is_user_blacklisted(ctx->processName))
        return false;

    /* Known games (including windowed games like Hytale & Minecraft) */
    if (is_known_game(ctx->processName))
        return true;

    if (is_known_game_window(ctx->processName, ctx->windowTitle))
        return true;

    if (is_known_non_game(ctx->processName))
        return false;

    /* Tool windows (mini-players like WACUP, floating widgets, overlays)
     * should not trigger game mode heuristically. */
    if (ctx->isToolWindow)
        return false;

    bool fullscreen      = (ctx->flags & GAME_FLAG_FULLSCREEN) != 0;
    bool no_caption      = (ctx->flags & GAME_FLAG_NO_CAPTION) != 0;
    bool has_dx          = (ctx->flags & GAME_FLAG_DX_LOADED) != 0;
    bool has_game_signal = (ctx->flags & (GAME_FLAG_HAS_GINPUT | GAME_FLAG_GAME_ENGINE)) != 0;

    bool reasonable_size = (ctx->winWidth >= 480 && ctx->winHeight >= 360);
    bool near_fullscreen = (ctx->monWidth > 0 && ctx->monHeight > 0 &&
                            ctx->winWidth >= (ctx->monWidth * 85) / 100 &&
                            ctx->winHeight >= (ctx->monHeight * 85) / 100);

    /* Fullscreen borderless/exclusive game.
     * If module inspection failed (e.g. kernel anti-cheat), trust fullscreen+borderless. */
    if (fullscreen && no_caption && (has_dx || !ctx->modulesChecked))
        return true;

    /* Near-fullscreen borderless 3D window (e.g. borderless windowed above taskbar) */
    if (near_fullscreen && no_caption && has_dx)
        return true;

    /* Windowed game with borders: loaded dedicated game-input (XInput/DInput)
     * or game engine/runtime libs (Unity, LWJGL, Steam API, EOS, FMOD, SDL, OpenAL). */
    if (reasonable_size && has_game_signal)
        return true;

    return false;
}

bool detect_game(GameInfo *info) {
    if (!info) return false;
    memset(info, 0, sizeof(*info));

    HWND hwnd = GetForegroundWindow();
    if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd))
        return false;

    GetWindowThreadProcessId(hwnd, &info->pid);
    if (info->pid == 0)
        return false;

    GetWindowTextA(hwnd, info->windowTitle, sizeof(info->windowTitle));

    LONG style   = GetWindowLong(hwnd, GWL_STYLE);
    LONG exStyle = GetWindowLong(hwnd, GWL_EXSTYLE);

    RECT wr;
    GetWindowRect(hwnd, &wr);

    HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!hm) return false;

    MONITORINFO mi;
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfo(hm, &mi)) return false;

    int win_w = wr.right - wr.left;
    int win_h = wr.bottom - wr.top;
    int mon_w = mi.rcMonitor.right - mi.rcMonitor.left;
    int mon_h = mi.rcMonitor.bottom - mi.rcMonitor.top;

    bool fullscreen =
        wr.left   <= mi.rcMonitor.left   &&
        wr.top    <= mi.rcMonitor.top    &&
        wr.right  >= mi.rcMonitor.right  &&
        wr.bottom >= mi.rcMonitor.bottom;

    bool no_caption  = !(style & WS_CAPTION) && !(style & WS_THICKFRAME);
    bool topmost     = (exStyle & WS_EX_TOPMOST) != 0;
    bool tool_window = (exStyle & WS_EX_TOOLWINDOW) != 0;

    /* ── Process info ──────────────────────────────────────────
     * Try limited rights first (works even for elevated/system processes).
     * The full path is checked so that ANY process under C:\Windows\ is
     * rejected outright – this catches Start Menu / Search / etc. even
     * if their process names change between Windows builds. */

    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, info->pid);

    if (hProcess) {
        char path[MAX_PATH];
        DWORD sz = sizeof(path);
        if (QueryFullProcessImageNameA(hProcess, 0, path, &sz)) {
            /* Extract filename for the blacklist */
            char *name = strrchr(path, '\\');
            if (name) {
                strcpy(info->processName, name + 1);
                *name = '\0';    /* truncate to directory for system check */
            } else {
                strcpy(info->processName, path);
            }

            /* Reject anything living under C:\Windows\ (system components) */
            for (int i = 0; path[i]; i++)
                path[i] = (char)tolower((unsigned char)path[i]);
            if (strncmp(path, "c:\\windows\\", 11) == 0) {
                strcpy(info->processName, "system");
                CloseHandle(hProcess);
                return false;
            }
        }
        CloseHandle(hProcess);
    }

    /* Fallback: classic GetModuleBaseNameA */
    if (!info->processName[0]) {
        hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                               FALSE, info->pid);
        if (hProcess) {
            GetModuleBaseNameA(hProcess, NULL, info->processName,
                               sizeof(info->processName));
            CloseHandle(hProcess);
        }
    }

    /* Module enumeration (may fail for protected/anti-cheat processes). */
    bool modules_checked = false;
    hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                           FALSE, info->pid);
    if (hProcess) {
        modules_checked = check_process_modules(hProcess, &info->flags);
        CloseHandle(hProcess);
    }

    if (!info->processName[0])
        strcpy(info->processName, "unknown");

    if (fullscreen) info->flags |= GAME_FLAG_FULLSCREEN;
    if (no_caption) info->flags |= GAME_FLAG_NO_CAPTION;
    if (topmost)    info->flags |= GAME_FLAG_TOPMOST;

    info->hwnd = hwnd;

    DetectContext ctx;
    ctx.processName    = info->processName;
    ctx.windowTitle    = info->windowTitle;
    ctx.flags          = info->flags;
    ctx.winWidth       = win_w;
    ctx.winHeight      = win_h;
    ctx.monWidth       = mon_w;
    ctx.monHeight      = mon_h;
    ctx.isToolWindow   = tool_window;
    ctx.isMinimized    = false;
    ctx.modulesChecked = modules_checked;

    return detector_classify(&ctx);
}
