#ifndef PROCESS_MGR_H
#define PROCESS_MGR_H

#include <windows.h>

typedef void (*ProcessMgrChangedCallback)(void);

typedef struct {
    HINSTANCE hInst;
    HWND      hwndParent;
    const char *whitelist_path;
    const char *blacklist_path;
    const char *last_detected;
    ProcessMgrChangedCallback on_lists_changed;
} ProcessMgrConfig;

void process_mgr_open(const ProcessMgrConfig *cfg);
void process_mgr_refresh(void);
void process_mgr_close(void);
HWND process_mgr_get_hwnd(void);

#endif
