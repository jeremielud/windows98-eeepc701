// SPDX-License-Identifier: GPL-2.0-or-later
// neo98-platine: Windows in one window of Platine, the native desktop of
// NetBSD/i386 on the Eee PC 701. SDL 2 with Platine's video driver gives the
// window, a picture shared with the server, input and sound. There is no GPU
// and no scaling on the usual path: the desktop of Windows has the size of
// the window, and only the rows that changed are sent.
#define private public
#include "../src/x86_app.h"
#undef private
#include "linux_session.h"
#include "../src/usb_keys.h"
#include "host_audio.h"
#include <SDL.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
namespace
{
volatile sig_atomic_t interrupted = 0;
void Signal(int) { interrupted = 1; }
struct SessionEnd { bool requested = false; };
void EndSession(void *context, X86::Application &, unsigned, unsigned) { static_cast<SessionEnd *>(context)->requested = true; }

// For NEO98_TEST_PLATINE: where the time of the loop goes.
struct Clock
{
    unsigned long long total = 0, most = 0, count = 0;
    static bool On() { static const bool on = getenv("NEO98_TEST_PLATINE"); return on; }
    static unsigned long long Now() { if (!On()) return 0; timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ull + t.tv_nsec / 1000; }
    void Add(unsigned long long from) { const auto d = Now() - from; total += d; if (d > most) most = d; ++count; }
};

// The picture of Windows in the window.
class Screen
{
    SDL_Window *window;
    std::vector<uint32_t> last; // what the window shows, as Windows drew it
    int width = 0, height = 0;
  public:
    unsigned long long pixels_sent = 0, frames = 0;
    explicit Screen(SDL_Window *w) : window(w) {}
    int Width() const { return width; }
    int Height() const { return height; }
    void Forget() { last.clear(); }
    // For the test: pixels of the window that are not those of Windows.
    unsigned Differences(const uint32_t *pixels, int w, int h) const
    {
        SDL_Surface *surface = SDL_GetWindowSurface(window);
        if (!surface || surface->w != w || surface->h != h) return ~0u;
        unsigned count = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                count += ((reinterpret_cast<const uint32_t *>(static_cast<unsigned char *>(surface->pixels) + size_t(y) * surface->pitch)[x] ^
                           pixels[size_t(y) * w + x]) & 0xffffff) != 0;
        return count;
    }
    // Window to guest.
    void Guest(int &x, int &y) const
    {
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        if (!w || !h || !width) return;
        x = std::clamp(int((long long)x * width / w), 0, width - 1);
        y = std::clamp(int((long long)y * height / h), 0, height - 1);
    }
    void Show(const uint32_t *pixels, int w, int h)
    {
        if (w != width || h != height)
        {
            width = w; height = h;
            SDL_SetWindowSize(window, w, h); // Platine makes it fit the screen
            last.clear();
        }
        SDL_Surface *surface = SDL_GetWindowSurface(window);
        if (!surface) return;
        const bool whole = last.size() != size_t(w) * h;
        if (whole) last.assign(pixels, pixels + size_t(w) * h);
        // Bands of changed rows, each with the columns that changed in it.
        // A few unchanged rows between two bands do not separate them.
        struct Band { int top, bottom, left, right; };
        std::vector<Band> bands;
        if (whole) bands.push_back({0, h, 0, w});
        else for (int y = 0; y < h; ++y)
        {
            const uint32_t *now = pixels + size_t(y) * w; uint32_t *before = &last[size_t(y) * w];
            if (!memcmp(now, before, size_t(w) * 4)) continue;
            int left = 0, right = w;
            while (now[left] == before[left]) ++left;
            while (now[right - 1] == before[right - 1]) --right;
            memcpy(before + left, now + left, size_t(right - left) * 4);
            if (!bands.empty() && y - bands.back().bottom < 8)
            { auto &b = bands.back(); b.bottom = y + 1; b.left = std::min(b.left, left); b.right = std::max(b.right, right); }
            else bands.push_back({y, y + 1, left, right});
        }
        if (bands.empty()) return;
        // The driver takes sixteen rectangles.
        while (bands.size() > 16)
        {
            std::vector<Band> joined;
            for (size_t i = 0; i < bands.size(); i += 2)
            {
                Band b = bands[i];
                if (i + 1 < bands.size()) { b.bottom = bands[i + 1].bottom; b.left = std::min(b.left, bands[i + 1].left); b.right = std::max(b.right, bands[i + 1].right); }
                joined.push_back(b);
            }
            bands.swap(joined);
        }
        std::vector<SDL_Rect> rects;
        for (const auto &b : bands)
        {
            SDL_Rect r;
            auto *out = static_cast<unsigned char *>(surface->pixels);
            if (surface->w == w && surface->h == h)
            {
                r = {b.left, b.top, b.right - b.left, b.bottom - b.top};
                for (int y = b.top; y < b.bottom; ++y)
                    memcpy(out + size_t(y) * surface->pitch + b.left * 4, pixels + size_t(y) * w + b.left, size_t(r.w) * 4);
            }
            else
            {
                // A mode of a program larger than the room there is.
                const int x0 = b.left * surface->w / w, x1 = std::min(surface->w, (b.right * surface->w + w - 1) / w + 1);
                const int y0 = b.top * surface->h / h, y1 = std::min(surface->h, (b.bottom * surface->h + h - 1) / h + 1);
                r = {x0, y0, x1 - x0, y1 - y0};
                for (int y = y0; y < y1; ++y)
                {
                    auto *row = reinterpret_cast<uint32_t *>(out + size_t(y) * surface->pitch);
                    const uint32_t *from = pixels + size_t(y * h / surface->h) * w;
                    for (int x = x0; x < x1; ++x) row[x] = from[x * w / surface->w];
                }
            }
            pixels_sent += (unsigned long long)r.w * r.h;
            rects.push_back(r);
        }
        ++frames;
        SDL_UpdateWindowSurfaceRects(window, rects.data(), int(rects.size()));
    }
};

// Platine gives the character a key makes and a scan code named after that
// character, not after the place of the key; Neo98 has no French layout. So
// Windows gets the US layout, and every character the key of that layout
// which makes it. What no key makes is typed as Alt+0nnn.
class Keys
{
    X86::Application &app;
    unsigned held = 0;                        // modifiers the person holds
    UsbKeys::Key down[SDL_NUM_SCANCODES] = {}; // what a key went down as
    static bool FromUs(unsigned c, unsigned &usage, bool &shift)
    {
        static const char plain[] = "abcdefghijklmnopqrstuvwxyz1234567890", shifted[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()";
        static const char plain2[] = "-=[]\\\\;'`,./", shifted2[] = "_+{}||:\"~<>?";
        if (c == ' ') { usage = 0x2c; shift = false; return true; }
        for (int s = 0; s < 2; ++s)
        {
            shift = s;
            if (const char *p = strchr(s ? shifted : plain, int(c))) { usage = 4 + unsigned(p - (s ? shifted : plain)); return true; }
            if (const char *p = strchr(s ? shifted2 : plain2, int(c))) { usage = 0x2d + unsigned(p - (s ? shifted2 : plain2)); return true; }
        }
        return false;
    }
    static unsigned Windows1252(unsigned c)
    {
        static const unsigned short high[32] = {0x20ac, 0, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17d, 0,
                                                0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0, 0x17e, 0x178};
        if ((c >= 32 && c < 127) || (c >= 0xa0 && c < 0x100)) return c;
        for (unsigned i = 0; i < 32; ++i) if (high[i] && high[i] == c) return 0x80 + i;
        return 0;
    }
    void Press(const UsbKeys::Key &key, bool is_down) { app.RawKey(key.vk, 0, is_down, key.scan, key.extended); }
    void Release(int code) { if (down[code].vk) { Press(down[code], false); down[code] = {}; } }
    static unsigned Modifier(int code)
    {
        switch (code)
        {
        case SDL_SCANCODE_LCTRL: return 1;
        case SDL_SCANCODE_LSHIFT: return 2;
        case SDL_SCANCODE_LALT: return 4;
        case SDL_SCANCODE_RCTRL: return 16;
        case SDL_SCANCODE_RSHIFT: return 32;
        default: return 0;
        }
    }
    // Keys whose effect is the platform's own: the text says what they made.
    static bool Silent(int code)
    { return code == SDL_SCANCODE_RALT || code == SDL_SCANCODE_CAPSLOCK || code == SDL_SCANCODE_LGUI || code == SDL_SCANCODE_RGUI || code == SDL_SCANCODE_NUMLOCKCLEAR; }
    static bool Printable(int code)
    { return (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_0) || (code >= SDL_SCANCODE_SPACE && code <= SDL_SCANCODE_SLASH) ||
             (code >= SDL_SCANCODE_KP_DIVIDE && code <= SDL_SCANCODE_KP_PERIOD && code != SDL_SCANCODE_KP_ENTER); }
    int waiting = 0; // a printable key whose character comes next
  public:
    explicit Keys(X86::Application &a) : app(a) {}
    void Key(const SDL_KeyboardEvent &e)
    {
        const int code = e.keysym.scancode;
        waiting = 0;
        if (code <= 0 || code >= SDL_NUM_SCANCODES || Silent(code)) return;
        const bool press = e.type == SDL_KEYDOWN;
        if (const unsigned bit = Modifier(code))
        {
            held = press ? held | bit : held & ~bit;
            app.KeyboardModifiers(held);
            return;
        }
        if (!press) { Release(code); return; }
        if (Printable(code) && !(held & 0x15)) { waiting = code; return; }
        // Windows repeats a held key by its own settings.
        if (e.repeat || down[code].vk) return;
        down[code] = UsbKeys::Map(unsigned(code), 0x409, true);
        if (down[code].vk) Press(down[code], true);
    }
    void Text(const char *utf8)
    {
        const int code = waiting; waiting = 0;
        for (const auto *p = reinterpret_cast<const unsigned char *>(utf8); *p;)
        {
            unsigned c = *p++; const unsigned more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
            if (more) c &= 0x3fu >> more;
            for (unsigned i = 0; i < more && (*p & 0xc0) == 0x80; ++i) c = c << 6 | (*p++ & 0x3f);
            c = Windows1252(c);
            if (!c) continue;
            unsigned usage = 0; bool shift = false;
            if (FromUs(c, usage, shift))
            {
                // The key stays down as long as the person holds it (games).
                if (code && down[code].vk) continue;
                const auto key = UsbKeys::Map(usage, 0x409, true);
                const unsigned wanted = (held & ~0x22u) | (shift ? (held & 0x22 ? held & 0x22 : 2) : 0);
                if (wanted != held) app.KeyboardModifiers(wanted);
                Press(key, true);
                if (code) down[code] = key; else Press(key, false);
                if (wanted != held) app.KeyboardModifiers(held);
                continue;
            }
            app.KeyboardModifiers(4);
            for (unsigned divisor = 1000; divisor; divisor /= 10)
            {
                const unsigned digit = c / divisor % 10;
                const auto key = UsbKeys::Map(digit ? 0x58 + digit : 0x62, 0x409, true);
                Press(key, true); Press(key, false);
            }
            app.KeyboardModifiers(held);
        }
    }
    void ReleaseAll()
    {
        for (int code = 0; code < SDL_NUM_SCANCODES; ++code) Release(code);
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
    { fprintf(stderr, "Saved states are not available in neo98-platine.\n"); return 2; }
    signal(SIGINT, Signal); signal(SIGTERM, Signal);
    setenv("NEO98_KEYMAP", "US", 1);
    setenv("PLATINE_SDL_NOM", "Windows 98", 0);
    // SDL would add its own end to the request that closes the only window,
    // and the programs could not ask whether to save.
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) { fprintf(stderr, "Neo98: %s\n", SDL_GetError()); return 1; }
    struct Sdl { ~Sdl() { SDL_Quit(); } } sdl;
    SDL_Rect room{0, 0, 800, 600};
    SDL_GetDisplayUsableBounds(0, &room);
    if (!options.desktop_width) { options.desktop_width = room.w & ~7; options.desktop_height = room.h; }
    const char *title = getenv("NEO98_PLATINE_TITLE");
    SDL_Window *window = SDL_CreateWindow(title && *title ? title : "Windows 98", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, int(options.desktop_width),
                                          int(options.desktop_height), SDL_WINDOW_SHOWN);
    if (!window) { fprintf(stderr, "Neo98: %s\n", SDL_GetError()); return 1; }
    fprintf(stderr, "NEO98 PLATINE video=%s room=%dx%d desktop=%ux%u\n", SDL_GetCurrentVideoDriver(), room.w, room.h,
            unsigned(options.desktop_width), unsigned(options.desktop_height));

    static LinuxHost::Session session(argc, argv, options);
    struct Cleanup { LinuxHost::Session &session; ~Cleanup() { session.Stop(); } } cleanup{session};
    static SessionEnd session_end;
    X86::Application::SetSessionEndHook(&session_end, EndSession);
    static HostAudio::Device audio;
    audio.Install();
    if (!session.Start()) return 1;
    User::ShowPointer(false); // Platine draws the pointer

    Screen screen(window);
    Keys keys(*session.app);
    unsigned buttons = 0, serial = ~0u;
    int mouse_x = 0, mouse_y = 0;
    bool running = true, expired = false, force = true;
    Uint32 asked = 0;
    const Uint32 start = SDL_GetTicks();
    auto pointer = [&] { int x = mouse_x, y = mouse_y; screen.Guest(x, y); session.app->MouseButtons(x, y, buttons); };
    // The programs get the first request. Another one two to ten seconds later
    // ends the machine; one that comes sooner is an impatient click.
    auto close = [&] {
        const Uint32 now = SDL_GetTicks();
        if (asked && now - asked < 2000) return;
        if (asked && now - asked < 10000) { running = false; return; }
        asked = now ? now : 1;
        AskToClose();
    };
    auto event = [&](const SDL_Event &e) {
        switch (e.type)
        {
        case SDL_KEYDOWN: case SDL_KEYUP: keys.Key(e.key); break;
        case SDL_TEXTINPUT: keys.Text(e.text.text); break;
        case SDL_MOUSEMOTION: mouse_x = e.motion.x; mouse_y = e.motion.y; pointer(); break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
        {
            const unsigned bit = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_RIGHT ? 2 : e.button.button == SDL_BUTTON_MIDDLE ? 4 : 0;
            buttons = e.type == SDL_MOUSEBUTTONDOWN ? buttons | bit : buttons & ~bit;
            mouse_x = e.button.x; mouse_y = e.button.y; pointer();
            break;
        }
        case SDL_MOUSEWHEEL: session.app->MouseWheel(e.wheel.y); break;
        case SDL_QUIT: close(); break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) { keys.ReleaseAll(); if (buttons) { buttons = 0; pointer(); } }
            else if (e.window.event == SDL_WINDOWEVENT_EXPOSED || e.window.event == SDL_WINDOWEVENT_RESIZED) { screen.Forget(); force = true; }
            else if (e.window.event == SDL_WINDOWEVENT_CLOSE) close();
            break;
        default: break;
        }
    };
    Clock clocks[5];
    SDL_StartTextInput();
    while (running && !interrupted && !session.Finished())
    {
        SDL_Event e;
        auto mark = Clock::Now();
        while (SDL_PollEvent(&e)) event(e);
        clocks[0].Add(mark); mark = Clock::Now();
        const bool idle = session.app->Pump(8) == X86::Application::Idle;
        clocks[1].Add(mark); mark = Clock::Now();
        const bool drawn = User::Render() || force || serial != User::FrameSerial();
        clocks[2].Add(mark); mark = Clock::Now();
        const auto *console = session.app->ConsolePixels();
        if (drawn || console)
        {
            serial = User::FrameSerial(); force = false;
            int w = 800, h = 600;
            const uint32_t *pixels = reinterpret_cast<const uint32_t *>(console);
            if (!pixels) { User::PixelsSize(w, h); pixels = reinterpret_cast<const uint32_t *>(User::PresentationPixels()); }
            clocks[3].Add(mark); mark = Clock::Now();
            if (pixels) screen.Show(pixels, w, h);
            clocks[4].Add(mark);
        }
        unsigned flags = 0, code = 0;
        if (session_end.requested || X86::Application::SessionCommitted(flags, code)) running = false;
        if (options.seconds && SDL_GetTicks() - start >= options.seconds * 1000u) { expired = true; break; }
        if (idle || X86::Application::SessionWaitingForInput()) SDL_Delay(4);
    }
    if (getenv("NEO98_TEST_PLATINE"))
    {
        static const char *const names[] = {"events", "pump", "render", "pixels", "show"};
        for (unsigned i = 0; i < 5; ++i)
            fprintf(stderr, "NEO98 PLATINE time %s total=%lluus count=%llu most=%lluus\n", names[i], clocks[i].total, clocks[i].count, clocks[i].most);
        int w = 0, h = 0; User::PixelsSize(w, h);
        fprintf(stderr, "NEO98 PLATINE differences=%u\n", screen.Differences(reinterpret_cast<const uint32_t *>(User::Pixels()), w, h));
    }
    fprintf(stderr, "NEO98 PLATINE frames=%llu pixels=%llu\n", screen.frames, screen.pixels_sent);
    if (expired || !options.quiet) session.Describe();
    if (session.app->Status() == X86::Application::Failed) { fprintf(stderr, "%s\n", session.app->Error()); session.Report("guest-failed"); }
    if (interrupted) return 130;
    if (expired) return 124;
    return running ? session.Result() : 0;
}
