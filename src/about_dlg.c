#include "about_dlg.h"
#include "resource.h"
#include <shellapi.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define TIMER_WATER_ANIM  42
#define ABOUT_REPO_URL    "https://github.com/marcelofrau/rainmeter-gamemode-activator"
#define CANVAS_CLASS_NAME "GameModeAboutWaterCanvas"

typedef struct {
    int       w;
    int       h;
    HBITMAP   hBmpOut;
    uint32_t *out_pixels;
    uint32_t *base_pixels;
    float    *wave_prev;
    float    *wave_curr;
    int       frame;
    int       last_mx;
    int       last_my;
    bool      mouse_inside;
    HINSTANCE hInst;
} WaterState;

static bool g_canvas_registered = false;
static const char *g_about_version = "0.0.0";
static HINSTANCE g_about_hinst = NULL;

static inline int clamp_i(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline uint8_t clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static void water_drop(WaterState *st, float cx, float cy, float radius, float strength) {
    if (!st || !st->wave_prev) return;
    int r = (int)ceilf(radius);
    int x0 = clamp_i((int)cx - r, 1, st->w - 2);
    int x1 = clamp_i((int)cx + r, 1, st->w - 2);
    int y0 = clamp_i((int)cy - r, 1, st->h - 2);
    int y1 = clamp_i((int)cy + r, 1, st->h - 2);
    float r2 = radius * radius;

    for (int y = y0; y <= y1; y++) {
        float dy = (float)y - cy;
        for (int x = x0; x <= x1; x++) {
            float dx = (float)x - cx;
            float d2 = dx * dx + dy * dy;
            if (d2 < r2) {
                float t = 1.0f - sqrtf(d2) / radius;
                /* Smooth cosine bell */
                float val = strength * (0.5f - 0.5f * cosf(t * 3.14159265f));
                st->wave_prev[y * st->w + x] += val;
            }
        }
    }
}

static void render_base_artwork(WaterState *st) {
    int w = st->w;
    int h = st->h;

    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; /* top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t *bits = NULL;
    HBITMAP hBmpBase = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (!hBmpBase || !bits) {
        if (hBmpBase) DeleteObject(hBmpBase);
        DeleteDC(hdcMem);
        ReleaseDC(NULL, hdcScreen);
        return;
    }

    HGDIOBJ oldBmp = SelectObject(hdcMem, hBmpBase);

    /* 1. Rich deep ocean / cyber-slate background with radial cyan-teal aura behind icon */
    float icon_cx = (float)h * 0.56f;
    float icon_cy = (float)h * 0.50f;
    float glow_r  = (float)h * 0.95f;
    float glow2_cx = (float)w * 0.78f;
    float glow2_cy = (float)h * 0.25f;
    float glow2_r  = (float)w * 0.55f;

    for (int y = 0; y < h; y++) {
        float ny = (float)y / (float)(h > 1 ? h - 1 : 1);
        for (int x = 0; x < w; x++) {
            float nx = (float)x / (float)(w > 1 ? w - 1 : 1);

            /* Base diagonal gradient: midnight navy -> deep ocean teal */
            float r = 7.0f  + ny * 6.0f  + nx * 4.0f;
            float g = 16.0f + ny * 22.0f + nx * 8.0f;
            float b = 32.0f + ny * 26.0f + nx * 16.0f;

            /* Subtle glowing aura behind icon */
            float dx = (float)x - icon_cx;
            float dy = (float)y - icon_cy;
            float dist = sqrtf(dx * dx + dy * dy);
            if (dist < glow_r) {
                float k = 1.0f - dist / glow_r;
                k = k * k;
                r += k * 8.0f;
                g += k * 76.0f;
                b += k * 96.0f;
            }

            /* Secondary soft aqua mist on upper-right */
            float dx2 = (float)x - glow2_cx;
            float dy2 = (float)y - glow2_cy;
            float dist2 = sqrtf(dx2 * dx2 + dy2 * dy2);
            if (dist2 < glow2_r) {
                float k2 = 1.0f - dist2 / glow2_r;
                k2 = k2 * k2 * 0.5f;
                r += k2 * 6.0f;
                g += k2 * 48.0f;
                b += k2 * 64.0f;
            }

            /* Subtle concentric water-ring texture centered on the icon */
            float ring = sinf(dist * 0.24f) * 0.5f + 0.5f;
            float ring_fade = (dist < glow_r * 1.4f) ? (1.0f - dist / (glow_r * 1.4f)) : 0.0f;
            if (ring_fade > 0.0f) {
                float rf = ring * ring * ring_fade * 10.0f;
                g += rf * 0.75f;
                b += rf;
            }

            /* Subtle fine grid lines */
            if ((x % 24 == 0) || (y % 24 == 0)) {
                r += 3.0f;
                g += 7.0f;
                b += 10.0f;
            }

            /* Accent cyan bar along very bottom edge */
            if (y >= h - 2) {
                float edge = 0.55f + 0.45f * sinf(nx * 3.14159265f);
                r = 12.0f + 24.0f * edge;
                g = 150.0f + 85.0f * edge;
                b = 195.0f + 60.0f * edge;
            }

            uint8_t rb = clamp_u8((int)r);
            uint8_t gb = clamp_u8((int)g);
            uint8_t bb = clamp_u8((int)b);
            bits[y * w + x] = ((uint32_t)rb << 16) | ((uint32_t)gb << 8) | (uint32_t)bb;
        }
    }

    /* 2. Draw high-res app icon on the left */
    int icon_sz = (int)((float)h * 0.66f);
    if (icon_sz < 48) icon_sz = 48;
    if (icon_sz > 112) icon_sz = 112;
    int icon_x = (int)(icon_cx - (float)icon_sz * 0.5f);
    int icon_y = (int)(icon_cy - (float)icon_sz * 0.5f);

    HICON hIcon = (HICON)LoadImageA(st->hInst, MAKEINTRESOURCEA(IDI_APP),
                                    IMAGE_ICON, icon_sz, icon_sz, LR_DEFAULTCOLOR);
    if (hIcon) {
        DrawIconEx(hdcMem, icon_x, icon_y, hIcon, icon_sz, icon_sz, 0, NULL, DI_NORMAL);
        DestroyIcon(hIcon);
    }

    /* 3. Draw crisp logo typography to the right of the icon */
    SetBkMode(hdcMem, TRANSPARENT);
    int text_x = icon_x + icon_sz + (int)((float)h * 0.16f);
    int title_size = (int)((float)h * 0.245f);
    int sub_size   = (int)((float)h * 0.195f);
    int tag_size   = (int)((float)h * 0.115f);
    if (title_size < 20) title_size = 20;
    if (sub_size < 16)   sub_size = 16;
    if (tag_size < 11)   tag_size = 11;

    HFONT fTitle = CreateFontA(-title_size, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
    HFONT fSub   = CreateFontA(-sub_size, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
    HFONT fTag   = CreateFontA(-tag_size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");

    int ty = (int)((float)h * 0.20f);

    HGDIOBJ oldFont = SelectObject(hdcMem, fTitle);
    /* Soft drop shadow */
    SetTextColor(hdcMem, RGB(4, 14, 24));
    TextOutA(hdcMem, text_x + 1, ty + 1, "GAME MODE", 9);
    SetTextColor(hdcMem, RGB(242, 250, 255));
    TextOutA(hdcMem, text_x, ty, "GAME MODE", 9);

    SelectObject(hdcMem, fSub);
    int sy = ty + title_size - 1;
    SetTextColor(hdcMem, RGB(4, 18, 28));
    TextOutA(hdcMem, text_x + 1, sy + 1, "ACTIVATOR", 9);
    SetTextColor(hdcMem, RGB(56, 240, 255));
    TextOutA(hdcMem, text_x, sy, "ACTIVATOR", 9);

    SelectObject(hdcMem, fTag);
    int by = sy + sub_size + (int)((float)h * 0.06f);
    wchar_t tagline[96];
    swprintf(tagline, 96, L"RAINMETER COMPANION  \u2022  v%hs", g_about_version);
    SetTextColor(hdcMem, RGB(145, 198, 224));
    TextOutW(hdcMem, text_x + 1, by, tagline, (int)wcslen(tagline));

    SelectObject(hdcMem, oldFont);
    DeleteObject(fTitle);
    DeleteObject(fSub);
    DeleteObject(fTag);

    GdiFlush();
    memcpy(st->base_pixels, bits, (size_t)w * (size_t)h * sizeof(uint32_t));

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hBmpBase);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
}

static void water_step_and_shade(WaterState *st) {
    if (!st || !st->out_pixels || !st->base_pixels) return;

    int w = st->w;
    int h = st->h;
    st->frame++;

    /* Continuous graceful liquid wake sweeping across the logo */
    int cycle = st->frame % 230;
    if (cycle >= 10 && cycle <= 165) {
        float u = (float)(cycle - 10) / 155.0f;
        float tx = -12.0f + u * ((float)w + 24.0f);
        float ty = (float)h * 0.50f + sinf(u * 6.283185f + (float)(st->frame / 230) * 1.3f) * ((float)h * 0.24f);
        water_drop(st, tx, ty, 11.0f, 19.0f);
    }

    /* Occasional gentle raindrop ripple over the artwork */
    if (st->frame % 95 == 40) {
        unsigned int seed = (unsigned int)(st->frame * 2654435761u);
        float rx = (float)(20 + (seed % (unsigned int)(w > 40 ? w - 40 : 1)));
        float ry = (float)(16 + ((seed >> 8) % (unsigned int)(h > 32 ? h - 32 : 1)));
        water_drop(st, rx, ry, 10.0f, 24.0f);
    }

    /* 2D damped wave equation */
    float *prev = st->wave_prev;
    float *curr = st->wave_curr;
    const float damping = 0.964f;

    for (int y = 1; y < h - 1; y++) {
        int row = y * w;
        for (int x = 1; x < w - 1; x++) {
            int idx = row + x;
            float avg = (prev[idx - 1] + prev[idx + 1] +
                         prev[idx - w] + prev[idx + w]) * 0.5f;
            float val = (avg - curr[idx]) * damping;
            if (val > 80.0f)  val = 80.0f;
            if (val < -80.0f) val = -80.0f;
            curr[idx] = val;
        }
    }

    /* Swap buffers so wave_prev holds newest state for rendering */
    st->wave_prev = curr;
    st->wave_curr = prev;
    float *wave = st->wave_prev;

    /* Optical refraction + aqua caustic specular highlight */
    const uint32_t *src = st->base_pixels;
    uint32_t *dst = st->out_pixels;

    /* Copy top and bottom border rows */
    memcpy(dst, src, (size_t)w * sizeof(uint32_t));
    memcpy(dst + (h - 1) * w, src + (h - 1) * w, (size_t)w * sizeof(uint32_t));

    for (int y = 1; y < h - 1; y++) {
        int row = y * w;
        dst[row] = src[row];
        dst[row + w - 1] = src[row + w - 1];

        for (int x = 1; x < w - 1; x++) {
            int idx = row + x;
            float dx = wave[idx + 1] - wave[idx - 1];
            float dy = wave[idx + w] - wave[idx - w];

            /* Fast path for completely calm pixels */
            if (dx > -0.02f && dx < 0.02f && dy > -0.02f && dy < 0.02f) {
                dst[idx] = src[idx];
                continue;
            }

            /* Refracted sample coordinates */
            int sx = clamp_i(x + (int)(dx * 0.45f), 0, w - 1);
            int sy = clamp_i(y + (int)(dy * 0.45f), 0, h - 1);
            uint32_t px = src[sy * w + sx];

            int r = (int)((px >> 16) & 0xFF);
            int g = (int)((px >> 8)  & 0xFF);
            int b = (int)(px & 0xFF);

            /* Directional lighting from top-left for liquid sheen & caustic glint */
            float light = (dx + dy) * 2.1f;
            if (light > 0.0f) {
                float spec = light + (light * light) * 0.035f;
                r += (int)(spec * 0.55f);
                g += (int)(spec * 0.92f);
                b += (int)(spec * 1.15f);
            } else {
                int shade = (int)(light * 0.55f);
                r += shade;
                g += shade;
                b += (int)(shade * 0.85f);
            }

            dst[idx] = ((uint32_t)clamp_u8(r) << 16) |
                       ((uint32_t)clamp_u8(g) << 8)  |
                       (uint32_t)clamp_u8(b);
        }
    }
}

static WaterState *water_create(HWND hwnd, HINSTANCE hInst) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w < 64) w = 420;
    if (h < 32) h = 130;

    WaterState *st = (WaterState *)calloc(1, sizeof(WaterState));
    if (!st) return NULL;

    st->w = w;
    st->h = h;
    st->hInst = hInst;
    st->last_mx = -1;
    st->last_my = -1;

    size_t count = (size_t)w * (size_t)h;
    st->base_pixels = (uint32_t *)calloc(count, sizeof(uint32_t));
    st->wave_prev   = (float *)calloc(count, sizeof(float));
    st->wave_curr   = (float *)calloc(count, sizeof(float));

    HDC hdcScreen = GetDC(NULL);
    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    st->hBmpOut = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS,
                                   (void **)&st->out_pixels, NULL, 0);
    ReleaseDC(NULL, hdcScreen);

    if (!st->base_pixels || !st->wave_prev || !st->wave_curr || !st->hBmpOut || !st->out_pixels) {
        if (st->hBmpOut) DeleteObject(st->hBmpOut);
        free(st->base_pixels);
        free(st->wave_prev);
        free(st->wave_curr);
        free(st);
        return NULL;
    }

    render_base_artwork(st);
    memcpy(st->out_pixels, st->base_pixels, count * sizeof(uint32_t));

    /* Kick off with a nice initial ripple over the icon */
    water_drop(st, (float)h * 0.56f, (float)h * 0.50f, 15.0f, 34.0f);
    return st;
}

static void water_destroy(WaterState *st) {
    if (!st) return;
    if (st->hBmpOut) DeleteObject(st->hBmpOut);
    free(st->base_pixels);
    free(st->wave_prev);
    free(st->wave_curr);
    free(st);
}

static LRESULT CALLBACK canvas_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WaterState *st = (WaterState *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            st = water_create(hwnd, g_about_hinst);
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            SetTimer(hwnd, TIMER_WATER_ANIM, 16, NULL);
            return 0;
        }

        case WM_TIMER: {
            if (wParam == TIMER_WATER_ANIM && st) {
                water_step_and_shade(st);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (st) {
                int mx = (int)(short)LOWORD(lParam);
                int my = (int)(short)HIWORD(lParam);
                if (!st->mouse_inside) {
                    TRACKMOUSEEVENT tme;
                    ZeroMemory(&tme, sizeof(tme));
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    TrackMouseEvent(&tme);
                    st->mouse_inside = true;
                }
                if (st->last_mx < 0 || abs(mx - st->last_mx) + abs(my - st->last_my) >= 3) {
                    water_drop(st, (float)mx, (float)my, 9.0f, 20.0f);
                    st->last_mx = mx;
                    st->last_my = my;
                }
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            if (st) {
                int mx = (int)(short)LOWORD(lParam);
                int my = (int)(short)HIWORD(lParam);
                water_drop(st, (float)mx, (float)my, 16.0f, 45.0f);
            }
            return 0;
        }

        case WM_MOUSELEAVE: {
            if (st) {
                st->mouse_inside = false;
                st->last_mx = -1;
                st->last_my = -1;
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1; /* Avoid flicker */

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st && st->hBmpOut) {
                HDC hdcMem = CreateCompatibleDC(hdc);
                HGDIOBJ old = SelectObject(hdcMem, st->hBmpOut);
                BitBlt(hdc, 0, 0, st->w, st->h, hdcMem, 0, 0, SRCCOPY);
                SelectObject(hdcMem, old);
                DeleteDC(hdcMem);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DESTROY: {
            KillTimer(hwnd, TIMER_WATER_ANIM);
            water_destroy(st);
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, 0);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void ensure_canvas_class(HINSTANCE hInst) {
    if (g_canvas_registered) return;
    WNDCLASSEXA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = canvas_wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorA(NULL, IDC_HAND);
    wc.lpszClassName = CANVAS_CLASS_NAME;
    if (RegisterClassExA(&wc)) {
        g_canvas_registered = true;
    }
}

typedef struct {
    HFONT hBoldFont;
    HFONT hItalicFont;
} AboutFonts;

static INT_PTR CALLBACK about_dlg_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    (void)lParam;
    AboutFonts *fonts = (AboutFonts *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_INITDIALOG: {
            HICON hIcon = LoadIconA(g_about_hinst, MAKEINTRESOURCEA(IDI_APP));
            if (hIcon) {
                SendMessageA(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
                SendMessageA(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            }

            /* Create bold & subtle hint fonts derived from the dialog's Segoe UI font */
            HFONT hDlgFont = (HFONT)SendMessageA(hwnd, WM_GETFONT, 0, 0);
            LOGFONTA lf;
            if (hDlgFont && GetObjectA(hDlgFont, sizeof(lf), &lf)) {
                fonts = (AboutFonts *)calloc(1, sizeof(AboutFonts));
                if (fonts) {
                    LOGFONTA lfBold = lf;
                    lfBold.lfWeight = FW_BOLD;
                    lfBold.lfHeight = (LONG)(lf.lfHeight * 115 / 100);
                    fonts->hBoldFont = CreateFontIndirectA(&lfBold);

                    LOGFONTA lfHint = lf;
                    lfHint.lfItalic = TRUE;
                    lfHint.lfHeight = (LONG)(lf.lfHeight * 90 / 100);
                    fonts->hItalicFont = CreateFontIndirectA(&lfHint);

                    SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)fonts);

                    if (fonts->hBoldFont)
                        SendDlgItemMessageA(hwnd, IDC_ABOUT_NAME, WM_SETFONT, (WPARAM)fonts->hBoldFont, TRUE);
                    if (fonts->hItalicFont)
                        SendDlgItemMessageA(hwnd, IDC_ABOUT_HINT, WM_SETFONT, (WPARAM)fonts->hItalicFont, TRUE);
                }
            }

            char title[96];
            snprintf(title, sizeof(title), "Game Mode Activator  v%s", g_about_version);
            SetDlgItemTextA(hwnd, IDC_ABOUT_NAME, title);
            SetDlgItemTextA(hwnd, IDC_ABOUT_DESC,
                            "Ultra-lightweight Windows tray utility that detects active games "
                            "and signals Rainmeter using a zero-CPU marker process.");
            SetDlgItemTextA(hwnd, IDC_ABOUT_AUTHOR, "Created by Marcelo Frau");
            SetDlgItemTextW(hwnd, IDC_ABOUT_LIC, L"GNU GPLv3 License  \u2022  Copyright \u00A9 2026 Marcelo Frau");
            SetDlgItemTextW(hwnd, IDC_ABOUT_STACK, L"Pure C11 / Win32 API  \u2022  Zero External Dependencies");
            SetDlgItemTextA(hwnd, IDC_ABOUT_HINT, "Tip: move or click over the banner above for interactive water ripples.");
            return TRUE;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            HWND hCtrl = (HWND)lParam;
            int id = GetDlgCtrlID(hCtrl);
            if (id == IDC_ABOUT_HINT || id == IDC_ABOUT_STACK) {
                SetTextColor(hdc, RGB(105, 118, 132));
                SetBkMode(hdc, TRANSPARENT);
                return (INT_PTR)GetSysColorBrush(COLOR_3DFACE);
            }
            if (id == IDC_ABOUT_AUTHOR) {
                SetTextColor(hdc, RGB(15, 95, 135));
                SetBkMode(hdc, TRANSPARENT);
                return (INT_PTR)GetSysColorBrush(COLOR_3DFACE);
            }
            break;
        }

        case WM_COMMAND: {
            WORD id = LOWORD(wParam);
            if (id == IDC_ABOUT_GITHUB) {
                ShellExecuteA(NULL, "open", ABOUT_REPO_URL, NULL, NULL, SW_SHOWNORMAL);
                return TRUE;
            }
            if (id == IDOK || id == IDCANCEL) {
                EndDialog(hwnd, id);
                return TRUE;
            }
            break;
        }

        case WM_DESTROY: {
            if (fonts) {
                if (fonts->hBoldFont)   DeleteObject(fonts->hBoldFont);
                if (fonts->hItalicFont) DeleteObject(fonts->hItalicFont);
                free(fonts);
                SetWindowLongPtrA(hwnd, GWLP_USERDATA, 0);
            }
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            return TRUE;
        }
    }
    return FALSE;
}

void about_dlg_show(HINSTANCE hInst, HWND hwndParent, const char *version) {
    g_about_hinst = hInst;
    g_about_version = (version && *version) ? version : "0.0.0";
    ensure_canvas_class(hInst);
    DialogBoxA(hInst, MAKEINTRESOURCEA(IDD_ABOUT), hwndParent, about_dlg_proc);
}
