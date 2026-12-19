#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "detector.h"
#include "logger.h"
#include "process_mgr.h"
#include "about_dlg.h"
#include "resource.h"

#ifndef VERSION
#define VERSION "0.0.0"
#endif

#define WM_TRAYICON       (WM_APP + 1)
#define ID_TRAY_TOGGLE    1001
#define ID_TRAY_PROC_MGR  1002
#define ID_TRAY_EDIT_BLK  1003
#define ID_TRAY_EDIT_WHT  1004
#define ID_TRAY_RELOAD    1005
#define ID_TRAY_ABOUT     1006
#define ID_TRAY_QUIT      1007
#define TIMER_POLL        1

static Logger log;
static NOTIFYICONDATAA nid;
static HINSTANCE hInst;
static HWND main_hwnd = NULL;
static HICON hIconSleep = NULL;
static HICON hIconGame = NULL;
static bool game_active = false;
static GameInfo current_info;
static char last_detected_proc[MAX_PROCESS_NAME];
static int poll_interval = 2000;
static char logfile_path[MAX_PATH] = "gamemode.log";
static char marker_path[MAX_PATH * 2];
static char whitelist_path[MAX_PATH * 2];
static char blacklist_path[MAX_PATH * 2];
static HANDLE hMarkerProcess = NULL;
static bool verbose = false;
static bool manual_override = false;

static const char *flags_to_string(int flags) {
    static char buf[128];
    buf[0] = '\0';

    if (flags & GAME_FLAG_FULLSCREEN)  strcat(buf, "fullscreen ");
    if (flags & GAME_FLAG_TOPMOST)     strcat(buf, "topmost ");
    if (flags & GAME_FLAG_DX_LOADED)   strcat(buf, "dx ");
    if (flags & GAME_FLAG_NO_CAPTION)  strcat(buf, "borderless ");
    if (flags & GAME_FLAG_HAS_GINPUT)  strcat(buf, "input ");
    if (flags & GAME_FLAG_GAME_ENGINE) strcat(buf, "engine ");

    size_t len = strlen(buf);
    if (len > 0) buf[len - 1] = '\0';
    return buf;
}

static void update_tray_icon(HWND hwnd, bool active) {
    (void)hwnd;
    nid.hIcon = active ? hIconGame : hIconSleep;
    if (active && game_active && current_info.processName[0]) {
        snprintf(nid.szTip, sizeof(nid.szTip),
                 "Game Mode: %.100s", current_info.processName);
    } else if (active && manual_override) {
        strcpy(nid.szTip, "Game Mode (Manual)");
    } else {
        strcpy(nid.szTip, "Game Mode Activator");
    }
    Shell_NotifyIconA(NIM_MODIFY, &nid);
}

static void spawn_marker(void) {
    if (hMarkerProcess) return;

    STARTUPINFOA si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;

    if (CreateProcessA(NULL, marker_path, NULL, NULL, FALSE,
                       CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        hMarkerProcess = pi.hProcess;
        logger_log(&log, ">> Spawned marker process (PID: %lu)",
                   (unsigned long)pi.dwProcessId);
    } else {
        logger_log(&log, "!! Failed to spawn marker process (error %lu)",
                   (unsigned long)GetLastError());
    }
}

static void kill_marker(void) {
    if (!hMarkerProcess) return;
    TerminateProcess(hMarkerProcess, 0);
    WaitForSingleObject(hMarkerProcess, 100);
    CloseHandle(hMarkerProcess);
    hMarkerProcess = NULL;
    logger_log(&log, "<< Terminated marker process");
}

static void evaluate_game_state(HWND hwnd) {
    GameInfo info;
    bool detected = detect_game(&info);

    if (detected && info.processName[0]) {
        strncpy(last_detected_proc, info.processName, sizeof(last_detected_proc) - 1);
        last_detected_proc[sizeof(last_detected_proc) - 1] = '\0';
    }

    if (manual_override) {
        if (detected) {
            game_active = true;
            current_info = info;
        } else {
            game_active = false;
        }
        update_tray_icon(hwnd, true);
        return;
    }

    if (detected && !game_active) {
        game_active = true;
        current_info = info;
        update_tray_icon(hwnd, true);
        spawn_marker();
        logger_log(&log, ">> GAME STARTED: %s (PID: %lu, Title: \"%s\", Flags: %s)",
                   info.processName, (unsigned long)info.pid,
                   info.windowTitle, flags_to_string(info.flags));
    } else if (!detected && game_active) {
        game_active = false;
        update_tray_icon(hwnd, false);
        kill_marker();
        logger_log(&log, "<< GAME STOPPED: %s (PID: %lu)",
                   current_info.processName, (unsigned long)current_info.pid);
    } else if (detected && game_active && info.pid != current_info.pid) {
        kill_marker();
        logger_log(&log, "<< GAME STOPPED: %s (PID: %lu)",
                   current_info.processName, (unsigned long)current_info.pid);
        current_info = info;
        update_tray_icon(hwnd, true);
        spawn_marker();
        logger_log(&log, ">> GAME STARTED: %s (PID: %lu, Title: \"%s\", Flags: %s)",
                   info.processName, (unsigned long)info.pid,
                   info.windowTitle, flags_to_string(info.flags));
    }
}

static void reload_lists(HWND hwnd) {
    int wc = whitelist_load(whitelist_path);
    int bc = blacklist_load(blacklist_path);
    logger_log(&log, "Reloaded lists (whitelist: %d, blacklist: %d)", wc, bc);
    if (hwnd) {
        evaluate_game_state(hwnd);
    }
}

static void on_process_mgr_lists_changed(void) {
    reload_lists(main_hwnd);
}

static void open_list_in_editor(HWND hwnd, const char *path, bool is_whitelist) {
    if (!list_ensure_file(path, is_whitelist)) {
        MessageBoxA(hwnd, "Failed to create list file.", "Game Mode Activator", MB_ICONERROR);
        return;
    }

    HINSTANCE res = ShellExecuteA(NULL, "open", path, NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)res <= 32) {
        ShellExecuteA(NULL, "open", "notepad.exe", path, NULL, SW_SHOWNORMAL);
    }
    logger_log(&log, "Opened %s in editor: %s",
               is_whitelist ? "whitelist" : "blacklist", path);
}

static void show_context_menu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    bool effective = game_active || manual_override;
    AppendMenuA(menu, MF_STRING, ID_TRAY_TOGGLE,
                effective ? "Disable Game Mode" : "Enable Game Mode");
    AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, ID_TRAY_PROC_MGR, "Manage Process Lists...");
    AppendMenuA(menu, MF_STRING, ID_TRAY_EDIT_BLK, "Edit Blacklist");
    AppendMenuA(menu, MF_STRING, ID_TRAY_EDIT_WHT, "Edit Whitelist");
    AppendMenuA(menu, MF_STRING, ID_TRAY_RELOAD,   "Reload Lists");
    AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, ID_TRAY_ABOUT, "About");
    AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, ID_TRAY_QUIT, "Quit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageA(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            main_hwnd = hwnd;

            char exe_path[MAX_PATH];
            GetModuleFileNameA(NULL, exe_path, sizeof(exe_path));
            char *sep = strrchr(exe_path, '\\');
            if (sep) {
                sep[1] = '\0';
                snprintf(marker_path, sizeof(marker_path), "%sgamemode_active.exe", exe_path);
                snprintf(whitelist_path, sizeof(whitelist_path), "%sgamemode_whitelist.txt", exe_path);
                snprintf(blacklist_path, sizeof(blacklist_path), "%sgamemode_blacklist.txt", exe_path);
            } else {
                strcpy(marker_path, "gamemode_active.exe");
                strcpy(whitelist_path, "gamemode_whitelist.txt");
                strcpy(blacklist_path, "gamemode_blacklist.txt");
            }

            int wc = whitelist_load(whitelist_path);
            int bc = blacklist_load(blacklist_path);
            logger_log(&log, "Loaded lists (whitelist: %d, blacklist: %d)", wc, bc);

            hIconSleep = LoadIconA(hInst, MAKEINTRESOURCEA(IDI_SLEEP));
            hIconGame  = LoadIconA(hInst, MAKEINTRESOURCEA(IDI_GAMEMODE));

            ZeroMemory(&nid, sizeof(nid));
            nid.cbSize = sizeof(NOTIFYICONDATAA);
            nid.hWnd = hwnd;
            nid.uID = 1;
            nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
            nid.uCallbackMessage = WM_TRAYICON;
            nid.hIcon = hIconSleep;
            strcpy(nid.szTip, "Game Mode Activator");
            Shell_NotifyIconA(NIM_ADD, &nid);

            SetTimer(hwnd, TIMER_POLL, poll_interval, NULL);
            evaluate_game_state(hwnd);
            break;
        }

        case WM_TIMER: {
            if (wParam != TIMER_POLL) break;
            evaluate_game_state(hwnd);
            break;
        }

        case WM_TRAYICON: {
            if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP)
                show_context_menu(hwnd);
            break;
        }

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case ID_TRAY_TOGGLE: {
                    if (manual_override) {
                        manual_override = false;
                        if (!game_active) {
                            kill_marker();
                            update_tray_icon(hwnd, false);
                        } else {
                            update_tray_icon(hwnd, true);
                        }
                        logger_log(&log, "Manual override disabled");
                    } else {
                        manual_override = true;
                        if (!game_active) {
                            spawn_marker();
                        }
                        update_tray_icon(hwnd, true);
                        logger_log(&log, "Manual override enabled");
                    }
                    break;
                }
                case ID_TRAY_PROC_MGR: {
                    ProcessMgrConfig cfg;
                    cfg.hInst = hInst;
                    cfg.hwndParent = hwnd;
                    cfg.whitelist_path = whitelist_path;
                    cfg.blacklist_path = blacklist_path;
                    cfg.last_detected = last_detected_proc;
                    cfg.on_lists_changed = on_process_mgr_lists_changed;
                    process_mgr_open(&cfg);
                    break;
                }
                case ID_TRAY_EDIT_BLK:
                    open_list_in_editor(hwnd, blacklist_path, false);
                    break;
                case ID_TRAY_EDIT_WHT:
                    open_list_in_editor(hwnd, whitelist_path, true);
                    break;
                case ID_TRAY_RELOAD:
                    reload_lists(hwnd);
                    process_mgr_refresh();
                    break;
                case ID_TRAY_ABOUT:
                    about_dlg_show(hInst, hwnd, VERSION);
                    break;
                case ID_TRAY_QUIT:
                    DestroyWindow(hwnd);
                    break;
            }
            break;
        }

        case WM_DESTROY: {
            process_mgr_close();
            bool effective = game_active || manual_override;
            if (effective) {
                logger_log(&log, "<< Shutting down with game mode active");
            }
            kill_marker();
            KillTimer(hwnd, TIMER_POLL);
            Shell_NotifyIconA(NIM_DELETE, &nid);
            PostQuitMessage(0);
            break;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static bool match_flag(const char *p, const char *flag) {
    size_t len = strlen(flag);
    if (strncmp(p, flag, len) != 0) return false;
    char next = p[len];
    return next == '\0' || next == ' ' || next == '\t';
}

static bool parse_cmdline(LPSTR lpCmdLine) {
    bool once = false;
    char *p = lpCmdLine;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;

        if (match_flag(p, "--interval")) {
            p += 10;
            while (*p == ' ' || *p == '\t') p++;
            if (*p) {
                poll_interval = atoi(p) * 1000;
                if (poll_interval < 100) poll_interval = 100;
                while (*p && *p != ' ' && *p != '\t') p++;
            }
        } else if (match_flag(p, "--logfile")) {
            p += 9;
            while (*p == ' ' || *p == '\t') p++;
            if (*p) {
                int i = 0;
                while (*p && *p != ' ' && *p != '\t' && i < MAX_PATH - 1)
                    logfile_path[i++] = *p++;
                logfile_path[i] = '\0';
            }
        } else if (match_flag(p, "--once")) {
            once = true;
            p += 6;
        } else if (match_flag(p, "-v")) {
            verbose = true;
            p += 2;
        } else if (match_flag(p, "--verbose")) {
            verbose = true;
            p += 9;
        } else if (match_flag(p, "--version")) {
            char buf[128];
            snprintf(buf, sizeof(buf), "rainmeter-gamemode-activator v%s", VERSION);
            MessageBoxA(NULL, buf, "Version", MB_OK);
            exit(0);
        } else if (match_flag(p, "--help")) {
            MessageBoxA(NULL,
                "Usage: gamemode.exe [options]\n\n"
                "--interval N   Polling interval in seconds (default: 2)\n"
                "--logfile PATH Log file path (default: gamemode.log)\n"
                "--once         Check once and exit\n"
                "-v, --verbose  Show console window with verbose logs\n"
                "--version      Show version\n"
                "--help         Show this help",
                "Help", MB_OK);
            exit(0);
        } else {
            while (*p && *p != ' ' && *p != '\t') p++;
        }
    }
    return once;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)nCmdShow;
    hInst = hInstance;

    bool once = parse_cmdline(lpCmdLine);

    HANDLE hMutex = NULL;
    if (!once) {
        hMutex = CreateMutexA(NULL, FALSE, "Local\\RainmeterGameModeActivator");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(hMutex);
            if (verbose) {
                AllocConsole();
                freopen("CONOUT$", "w", stdout);
                printf("Another instance is already running.\n");
            }
            return 0;
        }
    }

    if (!logger_init(&log, logfile_path)) {
        MessageBoxA(NULL, "Failed to open log file.", "Error", MB_ICONERROR);
        return 1;
    }

    if (verbose) {
        AllocConsole();
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
        SetConsoleTitleA("Game Mode Activator - Verbose");
        log.console = true;
    }

    logger_log(&log, "=== Game Mode Activator started ===");
    logger_log(&log, "Logging to: %s", logfile_path);
    logger_log(&log, "Interval: %dms", poll_interval);

    if (once) {
        char exe_path[MAX_PATH];
        GetModuleFileNameA(NULL, exe_path, sizeof(exe_path));
        char *sep = strrchr(exe_path, '\\');
        if (sep) {
            sep[1] = '\0';
            snprintf(whitelist_path, sizeof(whitelist_path), "%sgamemode_whitelist.txt", exe_path);
            snprintf(blacklist_path, sizeof(blacklist_path), "%sgamemode_blacklist.txt", exe_path);
        } else {
            strcpy(whitelist_path, "gamemode_whitelist.txt");
            strcpy(blacklist_path, "gamemode_blacklist.txt");
        }
        whitelist_load(whitelist_path);
        blacklist_load(blacklist_path);

        GameInfo info;
        bool detected = detect_game(&info);
        if (detected) {
            char buf[1024];
            snprintf(buf, sizeof(buf),
                "Game active: %s (PID: %lu)\nTitle: %s\nFlags: %s",
                info.processName, (unsigned long)info.pid,
                info.windowTitle, flags_to_string(info.flags));
            MessageBoxA(NULL, buf, "Game Mode Activator", MB_OK);
            logger_log(&log, ">> GAME STARTED: %s (PID: %lu, Title: \"%s\", Flags: %s)",
                       info.processName, (unsigned long)info.pid,
                       info.windowTitle, flags_to_string(info.flags));
        } else {
            MessageBoxA(NULL, "No game detected.", "Game Mode Activator", MB_OK);
        }
        logger_log(&log, "=== Game Mode Activator stopped ===");
        logger_close(&log);
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    WNDCLASSEXA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconA(hInstance, MAKEINTRESOURCEA(IDI_APP));
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = "GameModeActivatorClass";

    if (!RegisterClassExA(&wc)) {
        logger_log(&log, "Failed to register window class");
        logger_close(&log);
        CloseHandle(hMutex);
        return 1;
    }

    HWND hwnd = CreateWindowExA(0, "GameModeActivatorClass", "Game Mode Activator",
                                 WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                 300, 200, NULL, NULL, hInstance, NULL);
    if (!hwnd) {
        logger_log(&log, "Failed to create window");
        logger_close(&log);
        CloseHandle(hMutex);
        return 1;
    }

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0)) {
        HWND hDlg = process_mgr_get_hwnd();
        if (hDlg && IsDialogMessageA(hDlg, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    logger_log(&log, "=== Game Mode Activator stopped ===");
    logger_close(&log);
    CloseHandle(hMutex);
    return (int)msg.wParam;
}
