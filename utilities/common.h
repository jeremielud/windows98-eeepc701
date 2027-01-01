// SPDX-License-Identifier: GPL-2.0-or-later
// What the utilities for the Eee PC share. They are ordinary small Windows
// programs; for the hardware they ask host98.c on NetBSD, through files in
// C:\WINDOWS. Freestanding: no C library and no Windows headers are needed.
#pragma once
typedef unsigned int U; typedef unsigned short W; typedef unsigned char B; typedef int I; typedef void *H;
#define API(r) __declspec(dllimport) r __stdcall
typedef I(__stdcall *PROC)(H, U, U, I);
typedef struct { U style; PROC proc; I a, b; H instance, icon, cursor, brush; const char *menu, *name; } CLASS;
typedef struct { H window; U message, w; I l; U time; I x, y; } MSG;
typedef struct { I left, top, right, bottom; } RECT;
typedef struct { U mask; I item, sub; U state, state_mask; char *text; I length, image; I param; } LVITEM;
typedef struct { U mask; I format, width; char *text; I length, sub; } LVCOLUMN;
typedef struct { H from; U id; I code; } NMHDR;
typedef struct { B name[32]; W version, driver, size, extra; U fields; short unused[13]; B form[32]; W pixels; U bits, width, height, flags, hertz; } DEVMODE;
typedef struct { U size; I width, height; W planes, bits; U compression, bytes; I x, y; U used, important; } BITMAPINFO;
typedef struct { W tag, channels; U rate, bytes; W align, bits, extra; } WAVEFORMAT;
typedef struct { char *data; U length, recorded, user, flags, loops; void *next; U reserved; } WAVEHDR;
API(H) GetModuleHandleA(const char *); API(void) ExitProcess(U); API(H) CreateFileA(const char *, U, U, void *, U, U, H);
API(I) ReadFile(H, void *, U, U *, void *); API(I) WriteFile(H, const void *, U, U *, void *); API(I) CloseHandle(H);
API(U) SetFilePointer(H, I, I *, U); API(U) WinExec(const char *, U); API(U) GetFileAttributesA(const char *);
API(H) LoadLibraryA(const char *); API(H) FindResourceExA(H, const char *, const char *, W); API(void *) GetProcAddress(H, const char *);
API(U) GetTickCount(void); API(U) GetUserDefaultLangID(void); API(char *) GetCommandLineA(void);
API(W) RegisterClassA(const CLASS *); API(H) CreateWindowExA(U, const char *, const char *, U, I, I, I, I, H, H, H, void *);
API(I) DefWindowProcA(H, U, U, I); API(I) GetMessageA(MSG *, H, U, U); API(I) TranslateMessage(const MSG *); API(I) DispatchMessageA(const MSG *);
API(I) IsDialogMessageA(H, MSG *); API(void) PostQuitMessage(I); API(I) SendMessageA(H, U, U, I); API(I) SetWindowTextA(H, const char *);
API(I) GetWindowTextA(H, char *, I); API(I) EnableWindow(H, I); API(H) SetFocus(H); API(U) SetTimer(H, U, U, void *); API(I) ShowWindow(H, I);
API(H) LoadIconA(H, const char *); API(H) LoadCursorA(H, const char *); API(H) SetCursor(H); API(I) MessageBoxA(H, const char *, const char *, U);
API(H) GetDC(H); API(I) ReleaseDC(H, H); API(I) AdjustWindowRect(RECT *, U, I); API(I) GetSystemMetrics(I); API(I) InvalidateRect(H, void *, I);
API(H) FindWindowA(const char *, const char *); API(I) SetForegroundWindow(H); API(I) DestroyWindow(H); API(I) FillRect(H, const RECT *, H);
API(I) EnumDisplaySettingsA(const char *, U, DEVMODE *); API(I) ChangeDisplaySettingsA(DEVMODE *, U); API(I) GetWindowRect(H, RECT *);
API(I) SetWindowPos(H, H, I, I, I, I, U); API(H) GetFocus(void);
API(H) GetStockObject(I); API(H) CreateCompatibleDC(H); API(H) CreateCompatibleBitmap(H, I, I); API(H) SelectObject(H, H);
API(I) DeleteObject(H); API(I) DeleteDC(H); API(H) CreateSolidBrush(U); API(I) GetDeviceCaps(H, I);
API(I) SetDIBitsToDevice(H, I, I, U, U, I, I, U, U, const void *, const void *, U);
API(void) InitCommonControls(void); API(H) ImageList_Create(I, I, U, I, I); API(I) ImageList_AddMasked(H, H, U);

void *memset(void *to, int c, U n) { B *p = to; while (n--) *p++ = (B)c; return to; }
void *memcpy(void *to, const void *from, U n) { B *p = to; const B *q = from; while (n--) *p++ = *q++; return to; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
static U length(const char *s) { U n = 0; while (s[n]) ++n; return n; }
static I same(const char *a, const char *b) { while (*a && *a == *b) ++a, ++b; return *a == *b; }
static char *add(char *to, const char *s) { while ((*to = *s)) ++to, ++s; return to; }
static char *add_number(char *to, U n) { char b[12]; I i = 11; b[11] = 0; do b[--i] = (char)('0' + n % 10); while (n /= 10); return add(to, b + i); }
static I number(const char *s) { I n = 0, minus = *s == '-'; if (minus) ++s; while (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0'; return minus ? -n : n; }
static I starts(const char *s, const char *with) { while (*with) if (*s++ != *with++) return 0; return 1; }
static char *next_line(char *p) { while (*p && *p != '\n') ++p; if (*p) *p++ = 0; return p; }

#include "texts.h"
static const char *const *text = texts[0];
// The language of Windows. Without a finished setup the registry says
// English: then the one of SHELL32, by its version resource.
static void choose_language(void)
{
    static const W languages[] = {0x409, 0x40c, 0x407, 0x40a, 0x410, 0x80a, 0xc0a, 0x807, 0xc07, 0x80c, 0xc0c, 0x100c};
    static const B which[] = {0, 1, 2, 3, 4, 3, 3, 2, 2, 1, 1, 1};
    static const char *const options[] = {" /en", " /fr", " /de", " /es", " /it"};
    const U user = GetUserDefaultLangID() & 0x3ff;
    I found = user == 0x0c ? 1 : user == 0x07 ? 2 : user == 0x0a ? 3 : user == 0x10 ? 4 : 0;
    if (!found)
    {
        H shell = LoadLibraryA("SHELL32.DLL");
        for (U i = 0; i < sizeof which; ++i)
            if (FindResourceExA(shell, (const char *)16, (const char *)1, languages[i])) { found = which[i]; break; }
    }
    for (const char *line = GetCommandLineA(); *line; ++line)
        for (I i = 0; i < 5; ++i) if (starts(line, options[i])) found = i;
    text = texts[found];
}

// One conversation with host98.c: NAME.REQ there, NAME.REP back.
typedef struct { const char *request, *reply; char *answer; U size; I sent; U at; } LINK;
static void link_open(LINK *l) { l->sent = (I)(GetTickCount() & 0xffffff); } // an old answer must not look like ours
static void link_send(LINK *l, const char *command, const char *argument, const char *second)
{
    static char line[700];
    U done;
    char *p = add_number(line, (U)++l->sent);
    p = add(add(p, " "), command);
    if (argument) p = add(add(p, " "), argument);
    if (second) p = add(add(p, " "), second);
    p = add(p, "\r\nEND\r\n");
    H f = CreateFileA(l->request, 0x40000000, 3, 0, 2, 0, 0);
    if (f != (H)-1) { WriteFile(f, line, (U)(p - line), &done, 0); CloseHandle(f); }
    memset(line, 0, sizeof line);
    l->at = GetTickCount();
}
// The lines of the answer to the last request, or 0.
static char *link_received(LINK *l)
{
    U n = 0;
    H f = CreateFileA(l->reply, 0x80000000, 3, 0, 3, 0, 0);
    if (f == (H)-1) return 0;
    ReadFile(f, l->answer, l->size - 1, &n, 0);
    CloseHandle(f);
    l->answer[n] = 0;
    if (n < 5 || !starts(l->answer + n - 4, "END\n") || number(l->answer) != l->sent) return 0;
    char *p = l->answer;
    while (*p != '\n') ++p;
    return p + 1;
}

static H window;
static H control(const char *name, const char *title, U style, U ex, I x, I y, I w, I h, I id)
{
    H c = CreateWindowExA(ex, name, title, 0x50000000 | style, x, y, w, h, window, (H)id, GetModuleHandleA(0), 0);
    SendMessageA(c, 0x30, (U)GetStockObject(17), 0); // DEFAULT_GUI_FONT
    return c;
}
// A window of a fixed size in the middle; a second copy of the program only
// brings the first one to the front.
static void main_window(const char *name, const char *title, PROC procedure, I width, I height)
{
    H self = GetModuleHandleA(0);
    if ((window = FindWindowA(name, 0))) { ShowWindow(window, 9); SetForegroundWindow(window); ExitProcess(0); }
    InitCommonControls();
    CLASS c;
    memset(&c, 0, sizeof c);
    c.proc = procedure; c.instance = self; c.icon = LoadIconA(self, (const char *)1);
    c.cursor = LoadCursorA(0, (const char *)32512); c.brush = (H)16; c.name = name; // COLOR_BTNFACE
    RegisterClassA(&c);
    const U style = 0x00ca0000; // caption, system menu, minimize
    RECT r = {0, 0, width, height};
    AdjustWindowRect(&r, style, 0);
    const I y = (GetSystemMetrics(1) - r.bottom + r.top) / 2;
    window = CreateWindowExA(0x10000, name, title, style, (GetSystemMetrics(0) - r.right + r.left) / 2, y < 0 ? 0 : y,
                             r.right - r.left, r.bottom - r.top, 0, 0, self, 0);
}
static void run(void)
{
    MSG m;
    while (GetMessageA(&m, 0, 0, 0) > 0)
        if (!IsDialogMessageA(window, &m)) { TranslateMessage(&m); DispatchMessageA(&m); }
    ExitProcess(0);
}
#pragma clang diagnostic pop
