// SPDX-License-Identifier: GPL-2.0-or-later
// WIFI.EXE: wireless networks, in a window of Windows 98.
#include "common.h"
enum { ListId = 100, PasswordId, ShowId, SearchId, ConnectId, CloseId = 2 };
#define Networks 64
static struct { char hex[72], shown[40]; I level, kind; } nets[Networks]; // kind: 0 open, 1 password, 2 other
static I net_count;
static H list, password, show, search, connect, state_line, address_line, wait_cursor;
// One request is under way at a time; what comes next waits in "wanted".
enum { Idle, Status, Scan, Results, Connecting, Keeping, Dropping };
static I pending, id = -1, busy, answered_once, silent, saved_failed;
static U sent_at, scan_at, connect_at, status_at;
static I scan_wanted = 1, results_left, connect_wanted, password_shown;
static char chosen[72], chosen_name[40], connected_hex[72], secret[140];
static I chosen_open;
static char answer[60000];
static LINK host = {"C:\\WINDOWS\\WIFI98.REQ", "C:\\WINDOWS\\WIFI98.REP", answer, sizeof answer, 0, 0};

static void state(const char *a, const char *b)
{
    static char now[300];
    char next[300];
    add(add(next, a), b);
    if (!same(next, now)) { add(now, next); SetWindowTextA(state_line, now); }
}
static void address(const char *a, const char *b)
{
    static char now[120];
    char next[120];
    add(add(next, a), b);
    if (!same(next, now)) { add(now, next); SetWindowTextA(address_line, now); }
}
static I hex_digit(I c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }
// A name in hexadecimal UTF-8, as Windows-1252 shows it.
static void shown_name(const char *hex, char *out, U size)
{
    U n = 0;
    while (hex[0] && hex[1] && n + 1 < size)
    {
        U c = (U)(hex_digit(hex[0]) << 4 | hex_digit(hex[1]));
        hex += 2;
        I more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc2 ? 1 : 0;
        if (more) c &= 0x3fu >> more;
        while (more-- && hex[0] && hex[1]) { c = c << 6 | ((U)(hex_digit(hex[0]) << 4 | hex_digit(hex[1])) & 0x3f); hex += 2; }
        if (c == 0x2019) c = 0x92; // the apostrophe of telephones
        out[n++] = (char)(c < 32 || c > 255 ? '?' : c);
    }
    out[n] = 0;
}
static void send(I what, const char *command, const char *argument, const char *second)
{
    link_send(&host, command, argument, second);
    pending = what;
    sent_at = host.at;
}
static void send_id(I what, const char *command) { char b[12]; add_number(b, (U)id); send(what, command, b, 0); }
static I selected(void) { return SendMessageA(list, 0x100c, (U)-1, 2); } // LVM_GETNEXTITEM, selected
static void buttons(void)
{
    const I i = selected();
    const I ready = !busy && i >= 0 && i < net_count && nets[i].kind != 2;
    EnableWindow(connect, ready);
    EnableWindow(password, !busy && !(i >= 0 && i < net_count && nets[i].kind == 0));
    EnableWindow(search, !busy);
    EnableWindow(list, !busy);
}
static void set_busy(I on) { busy = on; buttons(); SetCursor(on ? wait_cursor : LoadCursorA(0, (const char *)32512)); }

static void fill_list(void)
{
    char keep[72];
    const I was = selected();
    keep[0] = 0;
    if (was >= 0 && was < net_count) add(keep, nets[was].hex);
    // from the answer: the strongest of each name, strongest first
    net_count = 0;
    for (char *p = link_received(&host), *end; p && *p; p = end)
    {
        end = next_line(p);
        if (!starts(p, "NET ")) continue;
        p += 4;
        const I level = number(p);
        while (*p && *p != ' ') ++p;
        if (*p) ++p;
        const I kind = starts(p, "open") ? 0 : starts(p, "psk") ? 1 : 2;
        while (*p && *p != ' ') ++p;
        if (*p) ++p;
        if (!*p || length(p) > 64) continue;
        I i = 0;
        while (i < net_count && !(same(nets[i].hex, p) && nets[i].kind == kind)) ++i;
        if (i < net_count) { if (nets[i].level >= level) continue; for (--net_count; i < net_count; ++i) nets[i] = nets[i + 1]; }
        if (net_count == Networks) continue;
        for (i = net_count++; i > 0 && nets[i - 1].level < level; --i) nets[i] = nets[i - 1];
        add(nets[i].hex, p);
        shown_name(p, nets[i].shown, sizeof nets[i].shown);
        nets[i].level = level;
        nets[i].kind = kind;
    }
    SendMessageA(list, 0x0b, 0, 0);
    SendMessageA(list, 0x1009, 0, 0); // LVM_DELETEALLITEMS
    I choose = -1;
    for (I i = 0; i < net_count; ++i)
    {
        const I bars = nets[i].level >= -55 ? 3 : nets[i].level >= -67 ? 2 : nets[i].level >= -78 ? 1 : 0;
        LVITEM item;
        memset(&item, 0, sizeof item);
        item.mask = 3; // text, image
        item.item = i;
        item.text = nets[i].shown;
        item.image = bars;
        SendMessageA(list, 0x1007, 0, (I)&item); // LVM_INSERTITEM
        item.mask = 1;
        item.sub = 1;
        item.text = (char *)text[TWeak - bars];
        SendMessageA(list, 0x1006, 0, (I)&item); // LVM_SETITEM
        item.sub = 2;
        item.text = (char *)text[TOpen + nets[i].kind];
        SendMessageA(list, 0x1006, 0, (I)&item);
        if (keep[0] ? same(keep, nets[i].hex) : same(connected_hex, nets[i].hex)) choose = i;
    }
    if (choose >= 0)
    {
        LVITEM item;
        memset(&item, 0, sizeof item);
        item.state = item.state_mask = 3; // focused, selected
        SendMessageA(list, 0x102b, (U)choose, (I)&item); // LVM_SETITEMSTATE
    }
    SendMessageA(list, 0x0b, 1, 0);
    InvalidateRect(list, 0, 1);
    buttons();
}
static void fail(I why)
{
    send_id(Dropping, "DROP");
    id = -1;
    set_busy(0);
    MessageBoxA(window, text[why], text[TWifiTitle], 0x30);
    SetFocus(password);
}
static void got_status(char *p)
{
    char name[40], air[40], cable[40];
    const char *problem = 0;
    I complete = 0, refused = 0;
    name[0] = air[0] = cable[0] = 0;
    connected_hex[0] = 0;
    for (char *end; *p; p = end)
    {
        end = next_line(p);
        if (starts(p, "WIRED ") && p[6] != '-' && length(p) < 40) add(cable, p + 6);
        else if (starts(p, "ADDRESS ") && p[8] != '-' && length(p) < 40) add(air, p + 8);
        else if (starts(p, "STATE ")) complete = same(p + 6, "COMPLETED");
        else if (starts(p, "NAME ") && length(p) < 72) { add(connected_hex, p + 5); shown_name(p + 5, name, sizeof name); }
        else if (starts(p, "REFUSED")) refused = 1;
        else if (starts(p, "PROBLEM ")) problem = text[starts(p + 8, "card") ? TNoCard : starts(p + 8, "rights") ? TNoRights : TNoSupplicant];
    }
    if (!complete) connected_hex[0] = 0;
    if (problem) state(problem, "");
    else if (busy && id >= 0)
    {
        if (complete && same(connected_hex, chosen))
        {
            send_id(Keeping, "KEEP");
            id = -1;
            SetWindowTextA(password, "");
            state(text[TGettingAddress], "");
        }
        else if (refused) fail(TRefused);
        else if (GetTickCount() - connect_at > 30000) fail(TTooLong);
        return;
    }
    else if (complete) state(text[TConnected], name);
    else if (!results_left && !scan_wanted) state(text[net_count || !answered_once ? TNotConnected : TNone], "");
    if (complete) address(air[0] ? text[TAddress] : text[TNoAddress], air);
    else address(cable[0] ? text[TCable] : "", cable);
    if (problem) { scan_wanted = results_left = 0; if (net_count) { net_count = 0; SendMessageA(list, 0x1009, 0, 0); buttons(); } }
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
            if (now - sent_at > 15000) { pending = Idle; if (++silent) state(text[TNoHost], ""); if (busy) { id = -1; set_busy(0); } }
            return;
        }
        pending = Idle;
        silent = 0;
        if (what == Status) got_status(p);
        else if (what == Scan) { results_left = 4; scan_at = now; }
        else if (what == Results) { --results_left; fill_list(); answered_once = 1; }
        else if (what == Keeping) { set_busy(0); if (starts(p, "NOT-SAVED")) saved_failed = 1; }
        else if (what == Connecting)
        {
            if (starts(p, "ID ")) { id = number(p + 3); connect_at = now; }
            else { set_busy(0); MessageBoxA(window, text[TTooLong], text[TWifiTitle], 0x30); }
        }
        if (saved_failed) { saved_failed = 0; MessageBoxA(window, text[TNotSaved], text[TWifiTitle], 0x30); }
        if (pending) return;
    }
    if (connect_wanted)
    {
        connect_wanted = 0;
        send(Connecting, "CONNECT", chosen, chosen_open ? 0 : secret);
        memset(secret, 0, sizeof secret);
    }
    else if (busy && id >= 0) { if (now - status_at > 700) { status_at = now; send_id(Status, "STATUS"); } }
    else if (scan_wanted) { scan_wanted = 0; state(text[TSearching], ""); send(Scan, "SCAN", 0, 0); }
    else if (results_left && now - scan_at > 1500) { scan_at = now; send(Results, "RESULTS", 0, 0); }
    else if (now - status_at > 2000) { status_at = now; send(Status, "STATUS", 0, 0); }
}
static void start_connect(void)
{
    const I i = selected();
    char typed[80];
    if (busy || i < 0 || i >= net_count) return;
    if (nets[i].kind == 2) { MessageBoxA(window, text[TUnsupported], text[TWifiTitle], 0x30); return; }
    chosen_open = nets[i].kind == 0;
    if (!chosen_open)
    {
        const U n = (U)GetWindowTextA(password, typed, sizeof typed);
        I bad = n < 8 || n > 64;
        for (U k = 0; k < n; ++k)
        {
            const B c = (B)typed[k];
            if (c < 32 || c > 126) bad = 1;
            secret[2 * k] = "0123456789abcdef"[c >> 4];
            secret[2 * k + 1] = "0123456789abcdef"[c & 15];
        }
        secret[2 * n] = 0;
        memset(typed, 0, sizeof typed);
        if (bad) { memset(secret, 0, sizeof secret); MessageBoxA(window, text[TShort], text[TWifiTitle], 0x30); SetFocus(password); return; }
    }
    add(chosen, nets[i].hex);
    add(chosen_name, nets[i].shown);
    connect_wanted = 1;
    results_left = 0;
    set_busy(1);
    state(text[TTrying], chosen_name);
    address("", "");
}
// Four pictures of signal bars.
static H bars(void)
{
    H images = ImageList_Create(16, 16, 1, 4, 0), screen = GetDC(0), dc = CreateCompatibleDC(screen);
    H back = CreateSolidBrush(0xff00ff), on = CreateSolidBrush(0x008000), off = CreateSolidBrush(0xc0c0c0);
    for (I k = 0; k < 4; ++k)
    {
        H bitmap = CreateCompatibleBitmap(screen, 16, 16), old = SelectObject(dc, bitmap);
        RECT all = {0, 0, 16, 16};
        FillRect(dc, &all, back);
        for (I b = 0; b < 4; ++b) { RECT r = {1 + b * 4, 10 - b * 3, 4 + b * 4, 14}; FillRect(dc, &r, b <= k ? on : off); }
        SelectObject(dc, old);
        ImageList_AddMasked(images, bitmap, 0xff00ff);
        DeleteObject(bitmap);
    }
    DeleteObject(back); DeleteObject(on); DeleteObject(off);
    DeleteDC(dc);
    ReleaseDC(0, screen);
    return images;
}
static I __stdcall procedure(H w, U message, U a, I b)
{
    switch (message)
    {
    case 0x113: tick(); return 0; // WM_TIMER
    case 0x20: if (busy) { SetCursor(wait_cursor); return 1; } break; // WM_SETCURSOR
    case 0x4e: // WM_NOTIFY
        if (((NMHDR *)b)->id == ListId)
        {
            if (((NMHDR *)b)->code == -101) buttons(); // LVN_ITEMCHANGED
            else if (((NMHDR *)b)->code == -3) // NM_DBLCLK
            {
                const I i = selected();
                if (i >= 0 && i < net_count && nets[i].kind == 1 && !GetWindowTextA(password, secret, 2)) SetFocus(password);
                else start_connect();
            }
        }
        return 0;
    case 0x111: // WM_COMMAND
        switch (a & 0xffff)
        {
        case ShowId:
            password_shown = !password_shown;
            SendMessageA(password, 0xcc, password_shown ? 0 : '*', 0); // EM_SETPASSWORDCHAR
            InvalidateRect(password, 0, 1);
            return 0;
        case SearchId: if (!busy) { scan_wanted = 1; results_left = 0; state(text[TSearching], ""); } return 0;
        case 1: case ConnectId: start_connect(); return 0;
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
    wait_cursor = LoadCursorA(0, (const char *)32650);
    main_window("Wifi98", text[TWifiTitle], procedure, 420, 322);
    H icon = control("STATIC", (const char *)0, 3, 0, 12, 10, 32, 32, 0);
    SendMessageA(icon, 0x170, (U)LoadIconA(GetModuleHandleA(0), (const char *)1), 0); // STM_SETICON
    state_line = control("STATIC", "", 0x80, 0, 54, 10, 354, 28, 0);
    address_line = control("STATIC", "", 0x80, 0, 54, 39, 354, 14, 0);
    list = control("SysListView32", "", 0x0001000d, 0x200, 12, 60, 396, 172, ListId); // report, single, always shows the selection
    SendMessageA(list, 0x1036, 0x20, 0x20); // whole rows
    SendMessageA(list, 0x1003, 1, (I)bars());
    static const I widths[] = {200, 84, 108};
    for (I i = 0; i < 3; ++i)
    {
        LVCOLUMN column;
        memset(&column, 0, sizeof column);
        column.mask = 15; column.width = widths[i]; column.text = (char *)text[TName + i]; column.sub = i;
        SendMessageA(list, 0x101b, (U)i, (I)&column);
    }
    control("STATIC", text[TPassword], 0, 0, 12, 246, 80, 14, 0);
    password = control("EDIT", "", 0x000100a0, 0x200, 94, 242, 222, 21, PasswordId);
    SendMessageA(password, 0xc5, 64, 0);
    show = control("BUTTON", text[TShow], 0x00010003, 0, 326, 244, 82, 17, ShowId);
    search = control("BUTTON", text[TSearch], 0x00010000, 0, 12, 286, 90, 24, SearchId);
    connect = control("BUTTON", text[TConnect], 0x00010001, 0, 222, 286, 90, 24, ConnectId);
    control("BUTTON", text[TClose], 0x00010000, 0, 318, 286, 90, 24, CloseId);
    state(text[TStarting], "");
    link_open(&host);
    buttons();
    ShowWindow(window, 1);
    SetFocus(list);
    SetTimer(window, 1, 200, 0);
    status_at = GetTickCount() - 5000;
    run();
}
