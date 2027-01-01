// SPDX-License-Identifier: GPL-2.0-or-later
// EEEMENU.EXE: put the utilities into a group of Program Manager, or into
// the Start menu, turn slow effects off, and end. Both shells take the same DDE commands. The front
// end starts this once for each Windows; EEEMENU.INI says that it is done.
#include "common.h"
API(W) GlobalAddAtomA(const char *); API(H) GlobalAlloc(U, U); API(void *) GlobalLock(H); API(I) GlobalUnlock(H);
API(I) PostMessageA(H, U, U, I); API(I) SendMessageTimeoutA(H, U, U, I, U, U, U *);
API(I) IsWindowVisible(H); API(H) GetMenu(H); API(I) KillTimer(H, U); API(I) SystemParametersInfoA(U, U, void *, U);
static H shell;
static I step, turns;
static void ask(void);
// At the first start of a complete Windows, other programs (GRPCONV.EXE) take the same commands while the shell
// is not there yet, and what they make is lost. So wait for the taskbar, or for Program Manager with its menu:
// the desktop of Explorer has the same class, without one.
static I shell_ready(void)
{
    H bar = FindWindowA("Shell_TrayWnd", 0), manager;
    if (bar) return IsWindowVisible(bar);
    manager = FindWindowA("Progman", 0);
    return manager && GetMenu(manager);
}
static void finish(I done)
{
    U n;
    if (done)
    {
        H f = CreateFileA("C:\\WINDOWS\\EEEMENU.INI", 0x40000000, 0, 0, 2, 0, 0);
        if (f != (H)-1) { WriteFile(f, "[Group]\r\nMade=1\r\n", 17, &n, 0); CloseHandle(f); }
    }
    if (shell) PostMessageA(shell, 0x3e1, (U)window, 0); // WM_DDE_TERMINATE
    ExitProcess(!done);
}
static char *item(char *p, const char *program, const char *title)
{
    return add(add(add(add(add(p, "[AddItem(C:\\WINDOWS\\"), program), ","), title), ")]");
}
static I __stdcall procedure(H w, U message, U wp, I lp)
{
    if (message == 0x3e4) // WM_DDE_ACK: first of the conversation, then of the commands
    {
        if (!step) { shell = (H)wp; step = 1; }
        else if (step == 2) finish((lp & 0x8000) != 0 || lp > 0xffff || lp < 0);
        return 0;
    }
    if (message == 0x113)
    {
        if (wp == 2 || ++turns > 1800) finish(0); // no answer in 15 s; no shell in an hour
        if (!step && shell_ready()) ask();
        return 0;
    }
    return DefWindowProcA(w, message, wp, lp);
}
// What a slow processor only loses time with: menus, lists and windows that slide, the wait before a submenu, and the
// contents of a window that is dragged. The tab Effects of the display properties brings them back.
static void no_effects(void)
{
    U animation[2] = {8, 0};
    SystemParametersInfoA(0x1003, 0, 0, 3); // menus
    SystemParametersInfoA(0x1005, 0, 0, 3); // combo boxes
    SystemParametersInfoA(0x1007, 0, 0, 3); // lists
    SystemParametersInfoA(0x49, 8, animation, 3); // minimize and restore
    SystemParametersInfoA(0x25, 0, 0, 3); // full windows while dragging
    SystemParametersInfoA(0x6b, 60, 0, 3); // submenus after 60 ms, not 400
}
static void ask(void)
{
    U unused;
    no_effects();
    const U atoms = GlobalAddAtomA("Progman") | (U)GlobalAddAtomA("Progman") << 16;
    SendMessageTimeoutA((H)0xffff, 0x3e0, (U)window, (I)atoms, 2, 2000, &unused);
    if (!shell) return; // again at the next turn
    KillTimer(window, 1);
    SetTimer(window, 2, 15000, 0);
    H block = GlobalAlloc(0x2002, 700); // movable, DDE share
    char *p = GlobalLock(block);
    p = add(p, "[CreateGroup(Eee PC)]");
    p = item(p, "EEEPC.EXE", text[TSettingsTitle]);
    p = item(p, "WIFI.EXE", text[TWifiTitle]);
    item(p, "CAMERA.EXE", text[TCameraTitle]);
    GlobalUnlock(block);
    step = 2;
    PostMessageA(shell, 0x3e8, (U)window, (I)block); // WM_DDE_EXECUTE
}
void start(void)
{
    choose_language();
    main_window("EeeMenu98", "Eee PC", procedure, 10, 10);
    SetTimer(window, 1, 2000, 0);
    run();
}
