// SPDX-License-Identifier: GPL-2.0-or-later
// neo98-console: Windows on the whole screen of a NetBSD/i386 console, such as
// that of the Eee PC 701. No X, no desktop and no library beyond those of
// NetBSD. The launcher win98 (console/win98.c) starts it.
#define private public
#include "../src/x86_app.h"
#undef private
#include "linux_session.h"
#include "../src/usb_keys.h"
#include "../src/win98_display_modes.h"
#include "netbsd_audio.h"
#include "netbsd_console.h"
#include <string>
namespace
{
extern "C" void neo98_nb_memory();
volatile sig_atomic_t interrupted = 0, asked_frames = 0;
void Frames(int) { asked_frames = 1; }
void Signal(int) { interrupted = 1; }
struct SessionEnd { bool requested = false; };
void EndSession(void *context, X86::Application &, unsigned, unsigned) { static_cast<SessionEnd *>(context)->requested = true; }

// Neo98 knows few keyboard layouts, NetBSD knows many. So Windows gets the US
// layout, the kernel says which character a key makes, and Windows gets the
// key of the US layout for it. What no such key makes is typed as Alt+0nnn.
class Keys
{
    X86::Application &app;
    Console::Keyboard &board;
    unsigned held = 0; // modifiers the person holds
    bool altgr = false;
    keysym_t dead = 0; // an accent that waits for its letter
    UsbKeys::Key down[Console::Keyboard::Keys] = {}; // what a key went down as

    static bool FromUs(unsigned c, unsigned &usage, bool &shift)
    {
        static const char plain[] = "abcdefghijklmnopqrstuvwxyz1234567890", shifted[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()";
        static const char plain2[] = "-=[]\\\\;'`,./", shifted2[] = "_+{}||:\"~<>?";
        if (c == ' ') { usage = 0x2c; shift = false; return true; }
        if (!c || c > 126) return false;
        for (int s = 0; s < 2; ++s)
        {
            shift = s;
            if (const char *p = strchr(s ? shifted : plain, int(c))) { usage = 4 + unsigned(p - (s ? shifted : plain)); return true; }
            if (const char *p = strchr(s ? shifted2 : plain2, int(c))) { usage = 0x2d + unsigned(p - (s ? shifted2 : plain2)); return true; }
        }
        return false;
    }
    static unsigned Modifier(keysym_t s)
    {
        switch (s)
        {
        case KS_Control_L: return 1;
        case KS_Shift_L: return 2;
        case KS_Alt_L: return 4;
        case KS_Control_R: return 16;
        case KS_Shift_R: return 32;
        case KS_Alt_R: return 4;
        default: return 0;
        }
    }
    static UsbKeys::Key Named(keysym_t s)
    {
        static const struct { keysym_t symbol; unsigned usage; } names[] = {
            {KS_Return, 0x28}, {KS_Linefeed, 0x28}, {KS_Escape, 0x29}, {KS_BackSpace, 0x2a}, {KS_Tab, 0x2b}, {KS_Print_Screen, 0x46},
            {KS_Hold_Screen, 0x47}, {KS_Pause, 0x48}, {KS_Insert, 0x49}, {KS_Home, 0x4a}, {KS_Prior, 0x4b}, {KS_Delete, 0x4c}, {KS_End, 0x4d},
            {KS_Next, 0x4e}, {KS_Right, 0x4f}, {KS_Left, 0x50}, {KS_Down, 0x51}, {KS_Up, 0x52}, {KS_Menu, 0x65}, {KS_KP_Enter, 0x58},
            {KS_KP_Divide, 0x54}, {KS_KP_Multiply, 0x55}, {KS_KP_Subtract, 0x56}, {KS_KP_Add, 0x57}};
        if (s == KS_Meta_L || s == KS_Meta_R) return {s == KS_Meta_L ? 0x5bu : 0x5cu, s == KS_Meta_L ? 0x5bu : 0x5cu, true};
        if (s >= KS_f1 && s <= KS_f12) return UsbKeys::Map(0x3a + unsigned(s - KS_f1), 0x409, true);
        if (s >= KS_F1 && s <= KS_F12) return UsbKeys::Map(0x3a + unsigned(s - KS_F1), 0x409, true);
        if (s >= KS_KP_1 && s <= KS_KP_9) return UsbKeys::Map(0x59 + unsigned(s - KS_KP_1), 0x409, true);
        if (s == KS_KP_0) return UsbKeys::Map(0x62, 0x409, true);
        static const struct { keysym_t symbol; unsigned usage; } pad[] = {
            {KS_KP_End, 0x59}, {KS_KP_Down, 0x5a}, {KS_KP_Next, 0x5b}, {KS_KP_Left, 0x5c}, {KS_KP_Begin, 0x5d}, {KS_KP_Right, 0x5e},
            {KS_KP_Home, 0x5f}, {KS_KP_Up, 0x60}, {KS_KP_Prior, 0x61}, {KS_KP_Insert, 0x62}, {KS_KP_Delete, 0x63}};
        for (const auto &p : pad) if (p.symbol == s) return UsbKeys::Map(p.usage, 0x409, false);
        for (const auto &n : names) if (n.symbol == s) return UsbKeys::Map(n.usage, 0x409, true);
        return {};
    }
    // An accent and a letter, in Latin-1; 0 when there is no such letter.
    static unsigned Compose(keysym_t accent, unsigned letter)
    {
        static const struct { keysym_t accent; const char *letters; unsigned char made[13]; } table[] = {
            {KS_dead_grave, "aeiouAEIOU", {0xe0, 0xe8, 0xec, 0xf2, 0xf9, 0xc0, 0xc8, 0xcc, 0xd2, 0xd9}},
            {KS_dead_acute, "aeiouyAEIOUY", {0xe1, 0xe9, 0xed, 0xf3, 0xfa, 0xfd, 0xc1, 0xc9, 0xcd, 0xd3, 0xda, 0xdd}},
            {KS_dead_circumflex, "aeiouAEIOU", {0xe2, 0xea, 0xee, 0xf4, 0xfb, 0xc2, 0xca, 0xce, 0xd4, 0xdb}},
            {KS_dead_tilde, "anoANO", {0xe3, 0xf1, 0xf5, 0xc3, 0xd1, 0xd5}},
            {KS_dead_diaeresis, "aeiouyAEIOU", {0xe4, 0xeb, 0xef, 0xf6, 0xfc, 0xff, 0xc4, 0xcb, 0xcf, 0xd6, 0xdc}},
            {KS_dead_abovering, "aA", {0xe5, 0xc5}},
            {KS_dead_cedilla, "cC", {0xe7, 0xc7}}};
        if (letter && letter < 128)
            for (const auto &t : table)
                if (t.accent == accent)
                    if (const char *p = strchr(t.letters, int(letter))) return t.made[p - t.letters];
        return 0;
    }
    static unsigned Alone(keysym_t accent)
    {
        switch (accent)
        {
        case KS_dead_grave: return '`';
        case KS_dead_acute: return 0xb4;
        case KS_dead_circumflex: return '^';
        case KS_dead_tilde: return '~';
        case KS_dead_diaeresis: return 0xa8;
        case KS_dead_abovering: return 0xb0;
        case KS_dead_cedilla: return 0xb8;
        default: return 0;
        }
    }
    void Press(const UsbKeys::Key &key, bool is_down) { app.RawKey(key.vk, 0, is_down, key.scan, key.extended); }
    void Release(int code) { if (down[code].vk) { Press(down[code], false); down[code] = {}; } }
    void Character(unsigned c, int code)
    {
        if (c == 0x20ac) c = 0x80;
        unsigned usage = 0;
        bool shift = false;
        if (FromUs(c, usage, shift))
        {
            const auto key = UsbKeys::Map(usage, 0x409, true);
            const unsigned wanted = (held & ~0x22u) | (shift ? (held & 0x22 ? held & 0x22 : 2) : 0);
            if (wanted != held) app.KeyboardModifiers(wanted);
            Press(key, true);
            if (code >= 0) down[code] = key; else Press(key, false); // a key stays down as long as it is held (games)
            if (wanted != held) app.KeyboardModifiers(held);
            return;
        }
        if (c < 0x80 || c > 0xff) return;
        app.KeyboardModifiers(4);
        for (unsigned divisor = 1000; divisor; divisor /= 10)
        {
            const unsigned digit = c / divisor % 10;
            const auto key = UsbKeys::Map(digit ? 0x58 + digit : 0x62, 0x409, true);
            Press(key, true); Press(key, false);
        }
        app.KeyboardModifiers(held);
    }
  public:
    bool leave = false; // Ctrl+Alt+Backspace
    Keys(X86::Application &a, Console::Keyboard &b) : app(a), board(b) {}
    // True for a key that types, false for a modifier.
    bool Key(int code, bool press)
    {
        if (code < 0 || code >= Console::Keyboard::Keys) return false;
        const keysym_t plain = board.Plain(code);
        if (plain == KS_Mode_switch) { altgr = press; return false; }
        if (const unsigned bit = Modifier(plain))
        {
            held = press ? held | bit : held & ~bit;
            app.KeyboardModifiers(held);
            return false;
        }
        if (!press) { Release(code); return true; }
        if (down[code].vk) return true; // Windows repeats a held key by its own settings
        if (board.Lock(plain)) return false;
        if (plain == KS_BackSpace && (held & 0x11) && (held & 4)) { leave = true; return true; }
        const keysym_t s = board.Symbol(code, held & 0x22, altgr);
        if (const auto key = Named(s); key.vk) { down[code] = key; Press(key, true); return true; }
        if (held & 0x15) // a shortcut: the letter on the key counts
        {
            unsigned usage = 0; bool shift = false;
            if (FromUs(unsigned(s), usage, shift) || FromUs(unsigned(plain), usage, shift))
            { down[code] = UsbKeys::Map(usage, 0x409, true); Press(down[code], true); }
            return true;
        }
        if (Alone(s)) { if (dead) Character(Alone(dead), -1); dead = s; return true; }
        unsigned c = s == KS_KP_Decimal ? '.' : s == KS_KP_Separator ? ',' : s == KS_KP_Equal ? '=' : s == KS_KP_Space ? ' ' : unsigned(s);
        if (dead)
        {
            const keysym_t accent = dead;
            dead = 0;
            if (const unsigned made = Compose(accent, c)) { Character(made, -1); return true; }
            Character(Alone(accent), -1);
            if (c == ' ') return true;
        }
        Character(c, code);
        return true;
    }
    void ReleaseAll()
    {
        for (int code = 0; code < Console::Keyboard::Keys; ++code) Release(code);
        altgr = false;
        if (held) app.KeyboardModifiers(held = 0);
    }
};

// WM_CLOSE to the windows of the programs, so that they can ask whether to save.
void AskToClose()
{
    unsigned windows[User::WindowCapacity], count = 0;
    if (User::WindowSnapshot(0, windows, User::WindowCapacity, count))
        for (unsigned i = 0; i < count; ++i)
            if (User::IsWindow(windows[i]) && User::IsVisible(windows[i]) && User::IsEnabled(windows[i])) User::PostMessage(windows[i], 0x10, 0, 0);
}
} // namespace

int main(int argc, char **argv)
{
    LinuxHost::Options options;
    if (!LinuxHost::Parse(argc, argv, options)) { LinuxHost::Help(true); return 2; }
    if (options.help) { LinuxHost::Help(true); return 0; }
    if (!options.state_save.empty() || !options.state_load.empty() || !options.load_state.empty())
    { fprintf(stderr, "Saved states are not available in neo98-console.\n"); return 2; }
    // On the stack for signals: one that comes while a program of Windows runs finds a stack pointer of its world, and
    // NetBSD ends a process whose signal it cannot deliver. SIGUSR1 writes how many pictures were shown.
    for (int s : {SIGINT, SIGTERM, SIGHUP, SIGUSR1})
    {
        struct sigaction action = {};
        action.sa_handler = s == SIGUSR1 ? Frames : Signal;
        action.sa_flags = SA_ONSTACK | SA_RESTART;
        sigemptyset(&action.sa_mask);
        sigaction(s, &action, nullptr);
    }
    setenv("NEO98_KEYMAP", "US", 1);
    // Windows is told of a part of the memory: some games fill all there is (Grim Fandango), and the rest of the
    // system then goes to the swap space. 128 MB on a 701 with 512.
    if (const long pages = sysconf(_SC_PHYS_PAGES); pages > 0)
    {
        const long long mb = ((long long)pages * sysconf(_SC_PAGESIZE) >> 20) / 4;
        setenv("NEO98_RAM_MB", std::to_string(std::clamp((mb + 31) / 32 * 32, 64ll, 512ll)).c_str(), 0);
    }
    Console::Devices devices;
    if (!devices.Open()) return 1;
    static Console::Screen screen;
    if (!screen.Open(devices.screen)) return 1;
    // The size EEEPC.EXE left for this start (utilities/host98.c).
    if (const char *home = getenv("HOME"); home && !options.desktop_width)
        if (FILE *f = fopen((std::string(home) + "/.win98-desktop").c_str(), "r"))
        {
            unsigned w = 0, h = 0;
            if (fscanf(f, "%ux%u", &w, &h) == 2 && w >= 640 && w <= 2048 && h >= 400 && h <= 1536) { options.desktop_width = w & ~7u; options.desktop_height = h; }
            fclose(f);
        }
    Win98DisplayModes::PanelMode() = {static_cast<unsigned short>(screen.Width() & ~7), static_cast<unsigned short>(screen.Height()), false};
    if (!options.desktop_width) { options.desktop_width = unsigned(screen.Width()) & ~7u; options.desktop_height = unsigned(screen.Height()); }
    fprintf(stderr, "NEO98 CONSOLE screen=%dx%d desktop=%ux%u\n", screen.Width(), screen.Height(), options.desktop_width, options.desktop_height);

    static LinuxHost::Session session(argc, argv, options);
    struct Cleanup { LinuxHost::Session &session; ~Cleanup() { session.Stop(); } } cleanup{session};
    static SessionEnd session_end;
    X86::Application::SetSessionEndHook(&session_end, EndSession);
    static NetBsdAudio::Device audio;
    audio.Install();
    static NetBsdAudio::Microphone microphone;
    microphone.Install();
    if (!session.Start()) return 1;
    User::ShowPointer(true); // nobody else draws one here
    User::SetHostFrameFollowsMode(true); // a game in 640x480 is shown point for point

    static Console::Keyboard board;
    board.Open(devices.keyboard);
    Keys keys(*session.app, board);
    Console::Pointer pointer;
    int version = WSMOUSE_EVENT_VERSION;
    ioctl(devices.mouse, WSMOUSEIO_SETVERSION, &version); // without it the scrolling of a pad does not come
    pointer.Open(devices.mouse, screen.Width(), screen.Height());
    unsigned buttons = 0, serial = ~0u;
    int scrolled = 0;
    bool running = true, expired = false, force = true;
    long long asked = 0;
    const long long start = Console::Milliseconds();
    long long shown = 0, interval = 25, busy = 0;
    bool force_all = true;
    const uint32_t *picture = nullptr;
    const auto tell = [&] { int x = pointer.x, y = pointer.y; screen.Guest(x, y); session.app->MouseButtons(x, y, buttons); };
    // The programs get the first request. Another one two to ten seconds later
    // ends the machine; one that comes sooner is an impatient one.
    const auto close = [&] {
        const long long now = Console::Milliseconds();
        if (asked && now - asked < 2000) return;
        if (asked && now - asked < 10000) { running = false; return; }
        asked = now;
        AskToClose();
    };
    const auto read_keyboard = [&] {
        wscons_event events[32];
        for (ssize_t size; (size = read(devices.keyboard, events, sizeof events)) > 0;)
            for (size_t i = 0; i < size_t(size) / sizeof events[0]; ++i)
            {
                if (events[i].type == WSCONS_EVENT_ALL_KEYS_UP) { keys.ReleaseAll(); continue; }
                const bool press = events[i].type == WSCONS_EVENT_KEY_DOWN;
                if (!press && events[i].type != WSCONS_EVENT_KEY_UP) continue;
                if (keys.Key(events[i].value, press) && press) pointer.Typed();
                if (keys.leave) { keys.leave = false; close(); }
            }
    };
    const auto read_mouse = [&] {
        wscons_event events[64];
        int dx = 0, dy = 0;
        bool moved = false;
        // The steps of one batch become one, a button cuts it.
        const auto flush = [&] { if (dx || dy) pointer.Move(dx, dy); dx = dy = 0; if (moved) tell(); moved = false; };
        for (ssize_t size; (size = read(devices.mouse, events, sizeof events)) > 0;)
            for (size_t i = 0; i < size_t(size) / sizeof events[0]; ++i)
            {
                const int value = events[i].value;
                switch (events[i].type)
                {
                case WSCONS_EVENT_MOUSE_DELTA_X: dx += value; moved = true; break;
                case WSCONS_EVENT_MOUSE_DELTA_Y: dy -= value; moved = true; break;
                case WSCONS_EVENT_MOUSE_ABSOLUTE_X: pointer.Absolute(0, value); moved = true; break;
                case WSCONS_EVENT_MOUSE_ABSOLUTE_Y: pointer.Absolute(1, value); moved = true; break;
                case WSCONS_EVENT_MOUSE_DOWN: case WSCONS_EVENT_MOUSE_UP:
                {
                    const bool press = events[i].type == WSCONS_EVENT_MOUSE_DOWN;
                    flush();
                    if (pointer.Ignore(value, press)) break;
                    const unsigned bit = value == 0 ? 1 : value == 1 ? 4 : value == 2 ? 2 : 0;
                    buttons = press ? buttons | bit : buttons & ~bit;
                    tell();
                    break;
                }
                case WSCONS_EVENT_MOUSE_DELTA_Z: flush(); session.app->MouseWheel(-value); break;
                case WSCONS_EVENT_VSCROLL: // two fingers or the edge of a pad
                    flush();
                    scrolled += value;
                    if (const int steps = scrolled / 4096) { scrolled -= steps * 4096; session.app->MouseWheel(-steps); }
                    break;
                default: break;
                }
            }
        flush();
    };
    Console::Hotkeys hotkeys;
    // The codes of asus_acpi.c in NetBSD and of eeepc-laptop.c in Linux.
    const auto hotkey = [&](int code) {
        if (code >= 0x20 && code <= 0x2f)
        {
            const int level = Console::Hotkeys::Brightness(screen.Descriptor());
            screen.Notice(Console::Screen::Sun, level >= 0 ? level : (code & 15) * 100 / 15);
        }
        else if (code >= 0x13 && code <= 0x15)
        {
            const int level = NetBsdAudio::Loudness();
            screen.Notice(level < 0 ? Console::Screen::Silent : Console::Screen::Speaker, std::max(0, level));
        }
        else if (code == 0x10 || code == 0x11) X86::Application::RequestOpen("C:\\WINDOWS\\WIFI.EXE");
        else if (code == 0x12) X86::Application::RequestCtrlAltDelete();
        else if (code >= 0x30 && code <= 0x32) X86::Application::RequestOpen("C:\\WINDOWS\\EEEPC.EXE");
        else fprintf(stderr, "NEO98 CONSOLE unknown hotkey %02x\n", unsigned(code));
    };
    tell();
    const auto volumes = HostVolume::Scan(argc, argv);
    bool menu_done = !strcasestr(options.exe.c_str(), "PROGMAN.EXE") && !strcasestr(options.exe.c_str(), "EXPLORER.EXE");
    while (running && !interrupted && !session.Finished())
    {
        if (asked_frames) { asked_frames = 0; fprintf(stderr, "NEO98 CONSOLE at=%lld frames=%llu pixels=%llu\n", Console::Milliseconds() - start, screen.frames, screen.pixels); if (getenv("NEO98_MEMORY")) neo98_nb_memory(); fflush(stderr); }
        read_keyboard();
        read_mouse();
        if (const int code = hotkeys.Take()) hotkey(code);
        // once for each Windows: the utilities of the Eee PC in its menu
        if (!menu_done && Console::Milliseconds() - start > 12000)
        {
            menu_done = true;
            const std::string windows = std::string(volumes.drive_c ? volumes.drive_c : HostVolume::DefaultDriveC()) + "/WINDOWS/";
            if (!access((windows + "EEEMENU.EXE").c_str(), R_OK) && access((windows + "EEEMENU.INI").c_str(), F_OK))
                X86::Application::RequestOpen("C:\\WINDOWS\\EEEMENU.EXE");
        }
        if (screen.NoticeEnded()) force = true;
        const bool idle = session.app->Pump(8) == X86::Application::Idle;
        // A picture costs a 701 some 10 ms. While programs are busy it is made at intervals that leave them most of
        // the time; when they wait, at once.
        const auto *console = session.app->ConsolePixels();
        const long long now = Console::Milliseconds();
        if (force || (idle && !console) || now - shown >= interval)
        {
            const bool drawn = User::Render() || force || serial != User::FrameSerial();
            if (drawn || console)
            {
                serial = User::FrameSerial(); force_all |= force; force = false;
                int w = 800, h = 600;
                const uint32_t *pixels = reinterpret_cast<const uint32_t *>(console);
                if (!pixels) { User::PixelsSize(w, h); pixels = reinterpret_cast<const uint32_t *>(User::Pixels()); }
                if (console || force_all || pixels != picture) PublishedRows::All();
                picture = pixels; force_all = false;
                if (pixels) { screen.Show(pixels, w, h); PublishedRows::Clear(); }
                shown = Console::Milliseconds();
                interval = User::ScreenModeActive() ? std::clamp((shown - now) * 2, 10ll, 50ll) : std::clamp((shown - now) * 6, 25ll, 100ll); // a game waits for its own pictures
            }
        }
        unsigned flags = 0, code = 0;
        if (session_end.requested || X86::Application::SessionCommitted(flags, code)) running = false;
        if (options.seconds && Console::Milliseconds() - start >= options.seconds * 1000ll) { expired = true; break; }
        if (!idle) busy = Console::Milliseconds();
        if (idle || X86::Application::SessionWaitingForInput())
        {
            pollfd wait[2] = {{devices.keyboard, POLLIN, 0}, {devices.mouse, POLLIN, 0}};
            // A program that waits for a moment gets the processor back after this sleep: short while a game has the
            // screen or something happened a moment ago. It takes a kernel with more than 100 ticks in a second
            // (kernel/WIN98); with 100, NetBSD makes 10 to 20 ms of every sleep, and then there is none at first.
            static const bool fine = Console::Ticks() >= 500;
            const bool soon = User::ScreenModeActive() || Console::Milliseconds() - busy < 30;
            poll(wait, 2, soon ? fine ? 1 : 0 : 4);
        }
    }
    screen.Close();
    fprintf(stderr, "NEO98 CONSOLE frames=%llu pixels=%llu\n", screen.frames, screen.pixels);
    if (expired || !options.quiet) session.Describe();
    if (session.app->Status() == X86::Application::Failed) { fprintf(stderr, "%s\n", session.app->Error()); session.Report("guest-failed"); }
    if (interrupted) return 130;
    if (expired) return 124;
    return running ? session.Result() : 0;
}
