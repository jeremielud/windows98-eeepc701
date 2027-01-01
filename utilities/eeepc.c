// SPDX-License-Identifier: GPL-2.0-or-later
// EEEPC.EXE: screen, processor and the other hardware of an Eee PC 701.
#include "common.h"
enum { ModeId = 100, LightId, SpeedId, AlwaysId, ApplyId, WifiId, CameraId, VolumeId, RecorderId, OffId, CloseId = 2 };
static H modes, light, speed, always, apply, now_line, heat_line, off;
static char answer[4000];
static LINK host = {"C:\\WINDOWS\\EEEPC98.REQ", "C:\\WINDOWS\\EEEPC98.REP", answer, sizeof answer, 0, 0};
// One request at a time: what a control wants waits here for its turn.
enum { Idle, Status, Speed, Light, Keep, Mode, Off };
static I pending, want_speed, want_light = -1, want_keep = -1, want_mode, want_off, known, current_speed, silent, light_known;
static U status_at, light_at;
static short widths[24], heights[24];
static const B speeds[] = {70, 75, 80, 85, 90, 95, 100};
#define CPU_MULTIPLIER 9

static void line(H w, const char *s)
{
    char now[200];
    GetWindowTextA(w, now, sizeof now);
    if (!same(now, s)) SetWindowTextA(w, s);
}
static void fill_modes(void)
{
    DEVMODE d;
    I count = 0;
    const I cx = GetSystemMetrics(0), cy = GetSystemMetrics(1);
    for (U i = 0; count < 24; ++i)
    {
        memset(&d, 0, sizeof d);
        d.size = sizeof d;
        if (!EnumDisplaySettingsA(0, i, &d)) break;
        if (d.width < 640 || d.bits < 16) continue;
        I k = 0;
        while (k < count && !(widths[k] == (short)d.width && heights[k] == (short)d.height)) ++k;
        if (k < count) continue;
        for (k = count++; k > 0 && widths[k - 1] * 10000 + heights[k - 1] > (I)(d.width * 10000 + d.height); --k) { widths[k] = widths[k - 1]; heights[k] = heights[k - 1]; }
        widths[k] = (short)d.width; heights[k] = (short)d.height;
    }
    for (I k = 0; k < count; ++k)
    {
        char s[80];
        char *p = add_number(add(add_number(s, (U)widths[k]), " x "), (U)heights[k]);
        if (widths[k] == 800 && heights[k] == 480) add(add(p, "  "), text[TNative]);
        SendMessageA(modes, 0x143, 0, (I)s); // CB_ADDSTRING
        if (widths[k] == cx && heights[k] == cy) SendMessageA(modes, 0x14e, (U)k, 0); // CB_SETCURSEL
    }
}
static void set_mode(void)
{
    const I k = SendMessageA(modes, 0x147, 0, 0); // CB_GETCURSEL
    if (k < 0 || (widths[k] == GetSystemMetrics(0) && heights[k] == GetSystemMetrics(1))) return;
    DEVMODE d;
    memset(&d, 0, sizeof d);
    d.size = sizeof d; d.fields = 0x180000; d.width = (U)widths[k]; d.height = (U)heights[k];
    if (ChangeDisplaySettingsA(&d, 1)) { MessageBoxA(window, text[TModeFailed], text[TSettingsTitle], 0x30); return; } // CDS_UPDATEREGISTRY
    want_mode = k + 1;
    RECT r;
    GetWindowRect(window, &r);
    SetWindowPos(window, 0, (widths[k] - (r.right - r.left)) / 2, heights[k] > r.bottom - r.top ? (heights[k] - (r.bottom - r.top)) / 2 : 0, 0, 0, 5);
}
static void got_status(char *p)
{
    char now[160], heat[160], kept[16];
    I fsb = 0, temperature = 0, fan = -1, bright = -1, is_701 = 0, keep = 0;
    char *n;
    kept[0] = 0;
    for (char *end; *p; p = end)
    {
        end = next_line(p);
        if (starts(p, "MODEL 701")) is_701 = 1;
        else if (starts(p, "FSB ")) fsb = number(p + 4);
        else if (starts(p, "TEMPERATURE ")) temperature = number(p + 12);
        else if (starts(p, "FAN ")) fan = number(p + 4);
        else if (starts(p, "BRIGHTNESS ")) bright = number(p + 11);
        else if (starts(p, "KEPT ")) keep = number(p + 5);
    }
    if (bright >= 0 && want_light < 0 && GetTickCount() - light_at > 1500) SendMessageA(light, 0x405, 1, bright / 5); // TBM_SETPOS
    if (!light_known) { light_known = 1; EnableWindow(light, bright >= 0); }
    if (!is_701) line(now_line, text[TNot701]);
    else if (!fsb) line(now_line, text[TNoClock]);
    else
    {
        n = add_number(add(now, text[TNow]), (U)(fsb * CPU_MULTIPLIER));
        add(add_number(add(add(n, " MHz, "), text[TBus]), (U)fsb), " MHz");
        line(now_line, now);
    }
    heat[0] = 0;
    n = heat;
    if (temperature) n = add(add_number(add(n, text[TTemperature]), (U)temperature), " \260C");
    if (fan >= 0) add(add_number(add(add(n, "     "), text[TFan]), (U)fan), text[TRPM]);
    line(heat_line, heat);
    if (!known)
    {
        known = 1;
        EnableWindow(speed, fsb != 0);
        EnableWindow(always, fsb != 0);
        SendMessageA(always, 0xf1, keep != 0, 0); // BM_SETCHECK
    }
    if (fsb && fsb != current_speed)
    {
        I best = 0;
        for (U i = 0; i < sizeof speeds; ++i) if (speeds[i] <= fsb) best = (I)i;
        SendMessageA(speed, 0x14e, (U)best, 0);
        current_speed = fsb;
    }
}
static void error_box(I what, const char *p)
{
    char s[400], *q = add(add(s, text[what]), "\r\n");
    U n = 0;
    while (*p && *p != '\n' && n < 200) q[n++] = *p++;
    q[n] = 0;
    MessageBoxA(window, s, text[TSettingsTitle], 0x30);
}
static void send(I what, const char *command, I a, I b)
{
    char x[12], y[12];
    add_number(x, (U)a); add_number(y, (U)b);
    link_send(&host, command, a < 0 ? 0 : x, b < 0 ? 0 : y);
    pending = what;
}
static void tick(void)
{
    const U now = GetTickCount();
    if (pending)
    {
        const I what = pending;
        char *p = link_received(&host);
        if (!p)
        {
            if (now - host.at > 12000) { pending = Idle; if (++silent) line(now_line, text[TNoHost]); }
            return;
        }
        pending = Idle;
        silent = 0;
        if (what == Status) got_status(p);
        else if (what == Speed)
        {
            EnableWindow(apply, 1);
            status_at = now - 5000; current_speed = 0;
            if (starts(p, "ERROR ")) { want_keep = -1; error_box(TSpeedFailed, p + 6); }
        }
        if (pending) return;
    }
    if (want_light >= 0) { send(Light, "BRIGHTNESS", want_light, -1); want_light = -1; light_at = now; }
    else if (want_speed) { send(Speed, "FSB", want_speed, -1); want_speed = 0; }
    else if (want_keep >= 0) { send(Keep, want_keep ? "KEEP" : "FORGET", -1, -1); want_keep = -1; }
    else if (want_mode) { send(Mode, "MODE", widths[want_mode - 1], heights[want_mode - 1]); want_mode = 0; }
    else if (want_off) { send(Off, "OFF", -1, -1); want_off = 0; }
    else if (now - status_at > 2000) { status_at = now; send(Status, "HW", -1, -1); }
}
static void apply_all(void)
{
    if (known && current_speed)
    {
        const I k = SendMessageA(speed, 0x147, 0, 0), keep = SendMessageA(always, 0xf0, 0, 0) != 0;
        if (k >= 0 && speeds[k] != current_speed)
        {
            if (MessageBoxA(window, text[TSpeedAsk], text[TSettingsTitle], 0x124) != 6) return; // question, No first
            want_speed = speeds[k];
            EnableWindow(apply, 0);
        }
        want_keep = keep;
    }
    set_mode();
}
static I __stdcall procedure(H w, U message, U a, I b)
{
    switch (message)
    {
    case 0x113: tick(); return 0;
    case 0x114: if ((H)b == light) { want_light = SendMessageA(light, 0x400, 0, 0) * 5; } return 0; // WM_HSCROLL, TBM_GETPOS
    case 0x111:
        switch (a & 0xffff)
        {
        case 1: case ApplyId: apply_all(); return 0;
        case WifiId: WinExec("C:\\WINDOWS\\WIFI.EXE", 1); return 0;
        case CameraId: WinExec("C:\\WINDOWS\\CAMERA.EXE", 1); return 0;
        case VolumeId: WinExec("C:\\WINDOWS\\SNDVOL32.EXE", 1); return 0;
        case RecorderId: WinExec("C:\\WINDOWS\\SNDREC32.EXE", 1); return 0;
        case OffId: if (MessageBoxA(w, text[TOffAsk], text[TSettingsTitle], 0x124) == 6) want_off = 1; return 0;
        case CloseId: DestroyWindow(w); return 0;
        }
        return 0;
    case 0x10: DestroyWindow(w); return 0;
    case 2: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(w, message, a, b);
}
void start(void)
{
    choose_language();
    main_window("EeePC98", text[TSettingsTitle], procedure, 400, 316);
    control("BUTTON", text[TScreen], 7, 0, 10, 6, 380, 84, 0); // group box
    control("STATIC", text[TResolution], 0, 0, 22, 28, 92, 16, 0);
    modes = control("COMBOBOX", "", 0x00210003, 0, 118, 24, 260, 200, ModeId);
    control("STATIC", text[TBrightness], 0, 0, 22, 60, 92, 16, 0);
    light = control("msctls_trackbar32", "", 0x00010001, 0, 112, 54, 270, 30, LightId);
    SendMessageA(light, 0x406, 1, 1 | 20 << 16); // TBM_SETRANGE
    SendMessageA(light, 0x414, 2, 0);
    EnableWindow(light, 0);
    control("BUTTON", text[TProcessor], 7, 0, 10, 96, 380, 118, 0);
    control("STATIC", text[TSpeed], 0, 0, 22, 118, 92, 16, 0);
    speed = control("COMBOBOX", "", 0x00210003, 0, 118, 114, 260, 200, SpeedId);
    for (U i = 0; i < sizeof speeds; ++i)
    {
        char s[100], *p = add(add_number(s, speeds[i] * CPU_MULTIPLIER), " MHz  (");
        p = add(add_number(add(p, text[TBus]), speeds[i]), " MHz");
        if (speeds[i] == 70) p = add(add(p, ", "), text[TSaving]);
        if (speeds[i] == 100) p = add(add(p, ", "), text[TFull]);
        add(p, ")");
        SendMessageA(speed, 0x143, 0, (I)s);
    }
    always = control("BUTTON", text[TAlways], 0x00010003, 0, 118, 140, 260, 18, AlwaysId);
    now_line = control("STATIC", text[TStarting], 0x80, 0, 22, 166, 356, 16, 0);
    heat_line = control("STATIC", "", 0x80, 0, 22, 188, 356, 16, 0);
    EnableWindow(speed, 0); EnableWindow(always, 0);
    control("BUTTON", text[TWifiButton], 0x00010000, 0, 10, 224, 90, 26, WifiId);
    control("BUTTON", text[TCameraButton], 0x00010000, 0, 106, 224, 90, 26, CameraId);
    control("BUTTON", text[TVolumeButton], 0x00010000, 0, 204, 224, 90, 26, VolumeId);
    control("BUTTON", text[TRecorderButton], 0x00010000, 0, 300, 224, 90, 26, RecorderId);
    off = control("BUTTON", text[TOffButton], 0x00010000, 0, 10, 278, 90, 26, OffId);
    apply = control("BUTTON", text[TApply], 0x00010001, 0, 204, 278, 90, 26, ApplyId);
    control("BUTTON", text[TClose], 0x00010000, 0, 300, 278, 90, 26, CloseId);
    fill_modes();
    link_open(&host);
    status_at = GetTickCount() - 5000;
    ShowWindow(window, 1);
    SetFocus(modes);
    SetTimer(window, 1, 150, 0);
    run();
}
