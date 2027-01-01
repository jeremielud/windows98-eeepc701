// SPDX-License-Identifier: GPL-2.0-or-later
// EEEMENU.EXE: put the utilities into a group of Program Manager, or into
// the Start menu, and end. Both shells take the same DDE commands. The front
// end starts this once for each Windows; EEEMENU.INI says that it is done.
#include "common.h"
API(W) GlobalAddAtomA(const char *); API(H) GlobalAlloc(U, U); API(void *) GlobalLock(H); API(I) GlobalUnlock(H);
API(I) PostMessageA(H, U, U, I); API(I) SendMessageTimeoutA(H, U, U, I, U, U, U *);
static H shell;
static I step;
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
    if (message == 0x113) finish(0);
    return DefWindowProcA(w, message, wp, lp);
}
void start(void)
{
    U unused;
    choose_language();
    main_window("EeeMenu98", "Eee PC", procedure, 10, 10);
    SetTimer(window, 1, 15000, 0);
    const U atoms = GlobalAddAtomA("Progman") | (U)GlobalAddAtomA("Progman") << 16;
    SendMessageTimeoutA((H)0xffff, 0x3e0, (U)window, (I)atoms, 2, 2000, &unused);
    if (!shell) finish(0);
    H block = GlobalAlloc(0x2002, 700); // movable, DDE share
    char *p = GlobalLock(block);
    p = add(p, "[CreateGroup(Eee PC)]");
    p = item(p, "EEEPC.EXE", text[TSettingsTitle]);
    p = item(p, "WIFI.EXE", text[TWifiTitle]);
    item(p, "CAMERA.EXE", text[TCameraTitle]);
    GlobalUnlock(block);
    step = 2;
    PostMessageA(shell, 0x3e8, (U)window, (I)block); // WM_DDE_EXECUTE
    run();
}
