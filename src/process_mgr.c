#include "process_mgr.h"
#include "detector.h"
#include "resource.h"
#include <commctrl.h>
#include <tlhelp32.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef LVS_EX_DOUBLEBUFFER
#define LVS_EX_DOUBLEBUFFER 0x00010000
#endif

enum {
    VIEW_WINDOWED = 0,
    VIEW_ALL_RUNNING = 1,
    VIEW_SAVED_LISTS = 2,
};

typedef struct {
    char name[MAX_PROCESS_NAME];
    char title[256];
    bool has_window;
} ProcEntry;

typedef struct {
    DWORD pid;
    char  name[MAX_PROCESS_NAME];
    char  title[256];
    bool  has_window;
} RawPidEntry;

typedef struct {
    RawPidEntry *items;
    int count;
    DWORD self_pid;
} EnumWinCtx;

static HWND g_dlg = NULL;
static bool g_comctl_inited = false;
static ProcessMgrConfig g_cfg;
static char g_last_detected[MAX_PROCESS_NAME];

static ProcEntry *g_entries = NULL;
static int g_entry_count = 0;

static void copy_str(char *dst, size_t dst_size, const char *src) {
    if (!dst || dst_size == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    while (src[i] && i < dst_size - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int str_icmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool str_icontains(const char *haystack, const char *needle) {
    if (!needle || !*needle) return true;
    if (!haystack || !*haystack) return false;

    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static int cmp_proc_entry(const void *a, const void *b) {
    const ProcEntry *pa = (const ProcEntry *)a;
    const ProcEntry *pb = (const ProcEntry *)b;
    return str_icmp(pa->name, pb->name);
}

static const char *status_to_label(ProcessListStatus st) {
    switch (st) {
        case PROC_STATUS_WHITELIST:      return "Whitelist";
        case PROC_STATUS_BLACKLIST:      return "Blacklist";
        case PROC_STATUS_BUILTIN_GAME:   return "Built-in game";
        case PROC_STATUS_BUILTIN_IGNORE: return "Built-in ignore";
        default:                         return "-";
    }
}

static bool is_internal_process(const char *name) {
    if (!name || !*name) return true;
    if (str_icmp(name, "gamemode_active.exe") == 0) return true;
    if (str_icmp(name, "[System Process]") == 0) return true;
    if (str_icmp(name, "System") == 0) return true;
    if (str_icmp(name, "Registry") == 0) return true;
    if (str_icmp(name, "MemCompression") == 0) return true;
    return false;
}

static BOOL CALLBACK enum_windows_cb(HWND hwnd, LPARAM lParam) {
    EnumWinCtx *ctx = (EnumWinCtx *)lParam;
    if (!IsWindowVisible(hwnd))
        return TRUE;

    RECT wr;
    if (!GetWindowRect(hwnd, &wr) || wr.right <= wr.left || wr.bottom <= wr.top)
        return TRUE;

    char title[256];
    int len = GetWindowTextA(hwnd, title, sizeof(title));
    if (len <= 0)
        return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == ctx->self_pid)
        return TRUE;

    for (int i = 0; i < ctx->count; i++) {
        if (ctx->items[i].pid == pid) {
            ctx->items[i].has_window = true;
            if ((int)strlen(title) > (int)strlen(ctx->items[i].title)) {
                copy_str(ctx->items[i].title, sizeof(ctx->items[i].title), title);
            }
            break;
        }
    }
    return TRUE;
}

static void free_entries(void) {
    free(g_entries);
    g_entries = NULL;
    g_entry_count = 0;
}

static void scan_running_processes(void) {
    free_entries();

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;

    int raw_cap = 256;
    int raw_count = 0;
    RawPidEntry *raw = (RawPidEntry *)malloc((size_t)raw_cap * sizeof(RawPidEntry));
    if (!raw) {
        CloseHandle(snap);
        return;
    }

    DWORD self_pid = GetCurrentProcessId();
    PROCESSENTRY32 pe;
    ZeroMemory(&pe, sizeof(pe));
    pe.dwSize = sizeof(pe);

    if (Process32First(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == self_pid)
                continue;
            if (is_internal_process(pe.szExeFile))
                continue;

            if (raw_count >= raw_cap) {
                int next_cap = raw_cap * 2;
                RawPidEntry *grown = (RawPidEntry *)realloc(raw, (size_t)next_cap * sizeof(RawPidEntry));
                if (!grown) break;
                raw = grown;
                raw_cap = next_cap;
            }

            RawPidEntry *item = &raw[raw_count++];
            ZeroMemory(item, sizeof(*item));
            item->pid = pe.th32ProcessID;
            copy_str(item->name, sizeof(item->name), pe.szExeFile);
        } while (Process32Next(snap, &pe));
    }
    CloseHandle(snap);

    EnumWinCtx ctx;
    ctx.items = raw;
    ctx.count = raw_count;
    ctx.self_pid = self_pid;
    EnumWindows(enum_windows_cb, (LPARAM)&ctx);

    /* Deduplicate by process name (case-insensitive) */
    g_entries = (ProcEntry *)malloc((size_t)(raw_count > 0 ? raw_count : 1) * sizeof(ProcEntry));
    if (!g_entries) {
        free(raw);
        return;
    }

    for (int i = 0; i < raw_count; i++) {
        int found = -1;
        for (int j = 0; j < g_entry_count; j++) {
            if (str_icmp(g_entries[j].name, raw[i].name) == 0) {
                found = j;
                break;
            }
        }
        if (found >= 0) {
            if (raw[i].has_window)
                g_entries[found].has_window = true;
            if (strlen(raw[i].title) > strlen(g_entries[found].title)) {
                copy_str(g_entries[found].title, sizeof(g_entries[found].title), raw[i].title);
            }
        } else {
            ProcEntry *dst = &g_entries[g_entry_count++];
            ZeroMemory(dst, sizeof(*dst));
            copy_str(dst->name, sizeof(dst->name), raw[i].name);
            copy_str(dst->title, sizeof(dst->title), raw[i].title);
            dst->has_window = raw[i].has_window;
        }
    }

    free(raw);

    if (g_entry_count > 1) {
        qsort(g_entries, (size_t)g_entry_count, sizeof(ProcEntry), cmp_proc_entry);
    }
}

static bool get_selected_process(HWND hwnd, char *out_name, size_t out_size) {
    HWND hList = GetDlgItem(hwnd, IDC_PM_LIST);
    int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    if (sel < 0) return false;

    out_name[0] = '\0';
    ListView_GetItemText(hList, sel, 0, out_name, (int)out_size);
    return out_name[0] != '\0';
}

static void update_buttons(HWND hwnd) {
    char proc[MAX_PROCESS_NAME];
    if (!get_selected_process(hwnd, proc, sizeof(proc))) {
        EnableWindow(GetDlgItem(hwnd, IDC_PM_ADD_BLACK), FALSE);
        EnableWindow(GetDlgItem(hwnd, IDC_PM_ADD_WHITE), FALSE);
        EnableWindow(GetDlgItem(hwnd, IDC_PM_REMOVE), FALSE);
        return;
    }

    bool in_white = is_user_whitelisted(proc);
    bool in_black = is_user_blacklisted(proc);

    EnableWindow(GetDlgItem(hwnd, IDC_PM_ADD_BLACK), !in_black);
    EnableWindow(GetDlgItem(hwnd, IDC_PM_ADD_WHITE), !in_white);
    EnableWindow(GetDlgItem(hwnd, IDC_PM_REMOVE), in_white || in_black);
}

static void add_listview_row(HWND hList, int row,
                             const char *proc, const char *title,
                             ProcessListStatus status) {
    LVITEMA item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_TEXT;
    item.iItem = row;
    item.iSubItem = 0;
    item.pszText = (LPSTR)proc;
    ListView_InsertItem(hList, &item);

    ListView_SetItemText(hList, row, 1, (LPSTR)(title ? title : ""));
    ListView_SetItemText(hList, row, 2, (LPSTR)status_to_label(status));
}

static void populate_listview(HWND hwnd, const char *select_proc) {
    HWND hList = GetDlgItem(hwnd, IDC_PM_LIST);
    HWND hView = GetDlgItem(hwnd, IDC_PM_VIEW);

    char filter[128];
    GetDlgItemTextA(hwnd, IDC_PM_FILTER, filter, sizeof(filter));

    int view = (int)SendMessageA(hView, CB_GETCURSEL, 0, 0);
    if (view == CB_ERR) view = VIEW_WINDOWED;

    SendMessageA(hList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(hList);

    int row = 0;
    int select_idx = -1;

    if (view == VIEW_SAVED_LISTS) {
        int wc = whitelist_get_count();
        int bc = blacklist_get_count();
        int total = wc + bc;
        if (total > 0) {
            ProcEntry *saved = (ProcEntry *)calloc((size_t)total, sizeof(ProcEntry));
            if (saved) {
                int sc = 0;
                for (int i = 0; i < wc; i++) {
                    const char *e = whitelist_get_entry(i);
                    if (e) {
                        copy_str(saved[sc].name, sizeof(saved[sc].name), e);
                        sc++;
                    }
                }
                for (int i = 0; i < bc; i++) {
                    const char *e = blacklist_get_entry(i);
                    if (!e) continue;
                    bool dup = false;
                    for (int j = 0; j < sc; j++) {
                        if (str_icmp(saved[j].name, e) == 0) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup) {
                        copy_str(saved[sc].name, sizeof(saved[sc].name), e);
                        sc++;
                    }
                }
                if (sc > 1) {
                    qsort(saved, (size_t)sc, sizeof(ProcEntry), cmp_proc_entry);
                }
                for (int i = 0; i < sc; i++) {
                    /* Match running window title if available */
                    const char *title = "";
                    for (int k = 0; k < g_entry_count; k++) {
                        if (str_icmp(g_entries[k].name, saved[i].name) == 0) {
                            title = g_entries[k].title;
                            break;
                        }
                    }
                    if (filter[0] &&
                        !str_icontains(saved[i].name, filter) &&
                        !str_icontains(title, filter)) {
                        continue;
                    }
                    ProcessListStatus st = detector_get_process_status(saved[i].name);
                    add_listview_row(hList, row, saved[i].name, title, st);
                    if (select_proc && str_icmp(saved[i].name, select_proc) == 0)
                        select_idx = row;
                    row++;
                }
                free(saved);
            }
        }
    } else {
        for (int i = 0; i < g_entry_count; i++) {
            if (view == VIEW_WINDOWED && !g_entries[i].has_window)
                continue;

            if (filter[0] &&
                !str_icontains(g_entries[i].name, filter) &&
                !str_icontains(g_entries[i].title, filter)) {
                continue;
            }

            ProcessListStatus st = detector_get_process_status(g_entries[i].name);
            add_listview_row(hList, row, g_entries[i].name, g_entries[i].title, st);
            if (select_proc && str_icmp(g_entries[i].name, select_proc) == 0)
                select_idx = row;
            row++;
        }
    }

    if (select_idx >= 0) {
        ListView_SetItemState(hList, select_idx, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(hList, select_idx, FALSE);
    }

    SendMessageA(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, NULL, TRUE);
    update_buttons(hwnd);
}

static void init_listview_columns(HWND hList) {
    RECT rc;
    GetClientRect(hList, &rc);
    int usable = (rc.right - rc.left) - GetSystemMetrics(SM_CXVSCROLL) - 4;
    if (usable < 300) usable = 500;

    int w_proc   = (usable * 34) / 100;
    int w_status = (usable * 22) / 100;
    int w_title  = usable - w_proc - w_status;

    LVCOLUMNA col;
    ZeroMemory(&col, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;

    col.iSubItem = 0;
    col.pszText = "Process";
    col.cx = w_proc;
    ListView_InsertColumn(hList, 0, &col);

    col.iSubItem = 1;
    col.pszText = "Window Title";
    col.cx = w_title;
    ListView_InsertColumn(hList, 1, &col);

    col.iSubItem = 2;
    col.pszText = "List";
    col.cx = w_status;
    ListView_InsertColumn(hList, 2, &col);
}

static void handle_list_action(HWND hwnd, int action_id) {
    char proc[MAX_PROCESS_NAME];
    if (!get_selected_process(hwnd, proc, sizeof(proc)))
        return;

    char status_msg[384];
    bool ok = false;

    if (action_id == IDC_PM_ADD_BLACK) {
        if (is_user_whitelisted(proc)) {
            list_remove_entry(g_cfg.whitelist_path, proc);
        }
        ok = list_add_entry(g_cfg.blacklist_path, proc, false);
        if (ok) {
            snprintf(status_msg, sizeof(status_msg),
                     "Added \"%s\" to Blacklist and reloaded.", proc);
        } else {
            snprintf(status_msg, sizeof(status_msg),
                     "Failed to update blacklist file for \"%s\".", proc);
        }
    } else if (action_id == IDC_PM_ADD_WHITE) {
        if (is_user_blacklisted(proc)) {
            list_remove_entry(g_cfg.blacklist_path, proc);
        }
        ok = list_add_entry(g_cfg.whitelist_path, proc, true);
        if (ok) {
            snprintf(status_msg, sizeof(status_msg),
                     "Added \"%s\" to Whitelist and reloaded.", proc);
        } else {
            snprintf(status_msg, sizeof(status_msg),
                     "Failed to update whitelist file for \"%s\".", proc);
        }
    } else if (action_id == IDC_PM_REMOVE) {
        bool r1 = list_remove_entry(g_cfg.whitelist_path, proc);
        bool r2 = list_remove_entry(g_cfg.blacklist_path, proc);
        ok = r1 || r2;
        if (ok) {
            snprintf(status_msg, sizeof(status_msg),
                     "Removed \"%s\" from custom lists and reloaded.", proc);
        } else {
            snprintf(status_msg, sizeof(status_msg),
                     "\"%s\" was not found in custom list files.", proc);
        }
    }

    if (ok && g_cfg.on_lists_changed) {
        g_cfg.on_lists_changed();
    }

    SetDlgItemTextA(hwnd, IDC_PM_STATUS, status_msg);
    populate_listview(hwnd, proc);
}

static INT_PTR CALLBACK proc_mgr_dlg_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_INITDIALOG: {
            HICON hIcon = LoadIconA(g_cfg.hInst, MAKEINTRESOURCEA(IDI_APP));
            if (hIcon) {
                SendMessageA(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
                SendMessageA(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            }

            HWND hView = GetDlgItem(hwnd, IDC_PM_VIEW);
            SendMessageA(hView, CB_ADDSTRING, 0, (LPARAM)"Running apps (with windows)");
            SendMessageA(hView, CB_ADDSTRING, 0, (LPARAM)"All running processes");
            SendMessageA(hView, CB_ADDSTRING, 0, (LPARAM)"Saved lists (Whitelist / Blacklist)");
            SendMessageA(hView, CB_SETCURSEL, VIEW_WINDOWED, 0);

            HWND hList = GetDlgItem(hwnd, IDC_PM_LIST);
            ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            init_listview_columns(hList);

            scan_running_processes();
            populate_listview(hwnd, g_last_detected[0] ? g_last_detected : NULL);

            if (g_last_detected[0]) {
                char msg_buf[384];
                snprintf(msg_buf, sizeof(msg_buf),
                         "Last detected game: %s  |  Select a process to add or remove.",
                         g_last_detected);
                SetDlgItemTextA(hwnd, IDC_PM_STATUS, msg_buf);
            } else {
                SetDlgItemTextA(hwnd, IDC_PM_STATUS,
                                "Select a process to add it to your Blacklist or Whitelist.");
            }
            return TRUE;
        }

        case WM_COMMAND: {
            WORD id = LOWORD(wParam);
            WORD code = HIWORD(wParam);

            if (id == IDC_PM_FILTER && code == EN_CHANGE) {
                char sel[MAX_PROCESS_NAME];
                bool has_sel = get_selected_process(hwnd, sel, sizeof(sel));
                populate_listview(hwnd, has_sel ? sel : NULL);
                return TRUE;
            }
            if (id == IDC_PM_VIEW && code == CBN_SELCHANGE) {
                char sel[MAX_PROCESS_NAME];
                bool has_sel = get_selected_process(hwnd, sel, sizeof(sel));
                populate_listview(hwnd, has_sel ? sel : NULL);
                return TRUE;
            }
            if (id == IDC_PM_REFRESH) {
                char sel[MAX_PROCESS_NAME];
                bool has_sel = get_selected_process(hwnd, sel, sizeof(sel));
                if (g_cfg.on_lists_changed)
                    g_cfg.on_lists_changed();
                scan_running_processes();
                populate_listview(hwnd, has_sel ? sel : NULL);
                SetDlgItemTextA(hwnd, IDC_PM_STATUS, "Process list and rules refreshed.");
                return TRUE;
            }
            if (id == IDC_PM_ADD_BLACK || id == IDC_PM_ADD_WHITE || id == IDC_PM_REMOVE) {
                handle_list_action(hwnd, id);
                return TRUE;
            }
            if (id == IDCANCEL || id == IDOK) {
                DestroyWindow(hwnd);
                return TRUE;
            }
            break;
        }

        case WM_NOTIFY: {
            NMHDR *nm = (NMHDR *)lParam;
            if (nm && nm->idFrom == IDC_PM_LIST && nm->code == LVN_ITEMCHANGED) {
                update_buttons(hwnd);
                return TRUE;
            }
            break;
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return TRUE;

        case WM_DESTROY:
            free_entries();
            g_dlg = NULL;
            /* Trim working set so idle tray memory stays minimal */
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            return TRUE;
    }
    return FALSE;
}

void process_mgr_open(const ProcessMgrConfig *cfg) {
    if (!cfg) return;
    g_cfg = *cfg;

    if (cfg->last_detected && cfg->last_detected[0]) {
        copy_str(g_last_detected, sizeof(g_last_detected), cfg->last_detected);
    } else {
        g_last_detected[0] = '\0';
    }

    if (g_dlg && IsWindow(g_dlg)) {
        ShowWindow(g_dlg, SW_RESTORE);
        SetForegroundWindow(g_dlg);
        process_mgr_refresh();
        return;
    }

    if (!g_comctl_inited) {
        INITCOMMONCONTROLSEX icc;
        icc.dwSize = sizeof(icc);
        icc.dwICC = ICC_LISTVIEW_CLASSES;
        InitCommonControlsEx(&icc);
        g_comctl_inited = true;
    }

    g_dlg = CreateDialogA(g_cfg.hInst, MAKEINTRESOURCEA(IDD_PROC_MGR),
                          g_cfg.hwndParent, proc_mgr_dlg_proc);
    if (g_dlg) {
        ShowWindow(g_dlg, SW_SHOW);
        SetForegroundWindow(g_dlg);
    }
}

void process_mgr_refresh(void) {
    if (!g_dlg || !IsWindow(g_dlg)) return;
    char sel[MAX_PROCESS_NAME];
    bool has_sel = get_selected_process(g_dlg, sel, sizeof(sel));
    scan_running_processes();
    populate_listview(g_dlg, has_sel ? sel : NULL);
}

void process_mgr_close(void) {
    if (g_dlg && IsWindow(g_dlg)) {
        DestroyWindow(g_dlg);
    }
}

HWND process_mgr_get_hwnd(void) {
    return g_dlg;
}
