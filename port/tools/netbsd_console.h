// SPDX-License-Identifier: GPL-2.0-or-later
// The console of NetBSD without X: the frame buffer of wsdisplay(4), and the
// events of wskbd(4) and wsmouse(4). Parts of it come from the display server
// of Platine, by the same author.
#pragma once
#include "../src/published_rows.h"
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <dev/wscons/wsconsio.h>
#include <dev/wscons/wsksymdef.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <vector>

namespace Console
{
inline long long Milliseconds()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000ll + t.tv_nsec / 1000000;
}

// The devices: opened by the launcher win98, which has the rights to them and
// names the descriptors in NEO98_CONSOLE, or opened here.
struct Devices
{
    int screen = -1, keyboard = -1, mouse = -1;
    bool Open()
    {
        const char *given = getenv("NEO98_CONSOLE");
        if (given && sscanf(given, "%d,%d,%d", &screen, &keyboard, &mouse) == 3)
        {
            for (int fd : {screen, keyboard, mouse}) fcntl(fd, F_SETFD, FD_CLOEXEC);
            return true;
        }
        const auto open_one = [](const char *path, int flags) {
            const int fd = open(path, flags | O_CLOEXEC);
            if (fd < 0) fprintf(stderr, "Neo98: %s: %s\n", path, strerror(errno));
            return fd;
        };
        screen = open_one("/dev/ttyE0", O_RDWR);
        keyboard = open_one("/dev/wskbd", O_RDWR | O_NONBLOCK);
        mouse = open_one("/dev/wsmouse", O_RDWR | O_NONBLOCK);
        return screen >= 0 && keyboard >= 0 && mouse >= 0;
    }
};

class Screen
{
    int fd = -1;
    wsdisplayio_fbinfo info{};
    unsigned char *memory = nullptr;
    std::vector<uint32_t> last; // what the screen shows, as Windows drew it
    std::vector<uint32_t> line; // one row at the width of the screen
    int guest_width = 0, guest_height = 0;
    int left = 0, top = 0, shown_width = 0, shown_height = 0; // where Windows is on the screen

    void Put(int x, int y, const uint32_t *from, int count)
    {
        const auto &m = info.fbi_subtype.fbi_rgbmasks;
        unsigned char *to = memory + size_t(y) * info.fbi_stride + size_t(x) * (info.fbi_bitsperpixel / 8);
        if (info.fbi_bitsperpixel == 32)
        {
            if (m.red_offset == 16 && m.green_offset == 8 && m.blue_offset == 0) { memcpy(to, from, size_t(count) * 4); return; }
            auto *out = reinterpret_cast<uint32_t *>(to);
            for (int i = 0; i < count; ++i)
                out[i] = (from[i] >> 16 & 255) << m.red_offset | (from[i] >> 8 & 255) << m.green_offset | (from[i] & 255) << m.blue_offset;
            return;
        }
        auto *out = reinterpret_cast<uint16_t *>(to);
        for (int i = 0; i < count; ++i)
            out[i] = uint16_t((from[i] >> 16 & 255) >> (8 - m.red_size) << m.red_offset | (from[i] >> 8 & 255) >> (8 - m.green_size) << m.green_offset |
                              (from[i] & 255) >> (8 - m.blue_size) << m.blue_offset);
    }
    void Place(int w, int h)
    {
        guest_width = w; guest_height = h;
        // A small mode of a game stands in the middle; one that is larger than
        // the screen is made smaller, in its own proportions.
        shown_width = w; shown_height = h;
        if (w > Width() || h > Height())
        {
            if ((long long)w * Height() > (long long)h * Width()) { shown_width = Width(); shown_height = std::max(1, h * Width() / w); }
            else { shown_height = Height(); shown_width = std::max(1, w * Height() / h); }
        }
        left = (Width() - shown_width) / 2; top = (Height() - shown_height) / 2;
        for (int y = 0; y < Height(); ++y) memset(memory + size_t(y) * info.fbi_stride, 0, size_t(Width()) * (info.fbi_bitsperpixel / 8));
        last.clear();
        line.resize(size_t(shown_width));
    }
    // One row of a picture that is larger than the screen: every point is the
    // average of what it covers, so that no line of a letter is lost.
    void Shrink(const uint32_t *from, int w, int h, int y)
    {
        const int y0 = y * h * 16 / shown_height, y1 = std::min(h * 16, (y + 1) * h * 16 / shown_height);
        for (int x = 0; x < shown_width; ++x)
        {
            const int x0 = x * w * 16 / shown_width, x1 = std::min(w * 16, (x + 1) * w * 16 / shown_width);
            unsigned red = 0, green = 0, blue = 0, all = 0;
            for (int v = y0; v < y1; v = (v | 15) + 1)
            {
                const unsigned high = unsigned(std::min(y1, (v | 15) + 1) - v);
                const uint32_t *row = from + size_t(v >> 4) * w;
                for (int u = x0; u < x1; u = (u | 15) + 1)
                {
                    const unsigned weight = high * unsigned(std::min(x1, (u | 15) + 1) - u);
                    const uint32_t c = row[u >> 4];
                    red += (c >> 16 & 255) * weight; green += (c >> 8 & 255) * weight; blue += (c & 255) * weight; all += weight;
                }
            }
            line[size_t(x)] = all ? red / all << 16 | green / all << 8 | blue / all : 0;
        }
    }
    void DrawNotice()
    {
        // 15 x 11 points each: a sun, a speaker, a silent speaker
        static const char *const pictures[3][11] = {
            {"       #       ", "  #    #    #  ", "   #       #   ", "     #####     ", "    #######    ", "### ####### ###", "    #######    ", "     #####     ",
             "   #       #   ", "  #    #    #  ", "       #       "},
            {"      #        ", "     ##   #    ", "    ###    #   ", "######  #   #  ", "######   #  #  ", "######   #  #  ", "######   #  #  ", "######  #   #  ",
             "    ###    #   ", "     ##   #    ", "      #        "},
            {"      #        ", "     ##        ", "    ###        ", "###### #     # ", "######  #   #  ", "######   # #   ", "######    #    ", "######   # #   ",
             "    ### #   #  ", "     ## #    # ", "      #        "}};
        constexpr int W = 232, H = 40;
        uint32_t row[W];
        const int x0 = (Width() - W) / 2, y0 = Height() - H - 36;
        for (int y = 0; y < H; ++y)
        {
            for (int x = 0; x < W; ++x)
            {
                uint32_t c = y == 0 || x == 0 ? 0xffffff : y == H - 1 || x == W - 1 ? 0x404040 : 0xc0c0c0;
                const int px = (x - 8) / 2, py = (y - 9) / 2;
                if (x >= 8 && y >= 9 && px < 15 && py < 11 && pictures[notice_picture][py][px] == '#') c = 0x000080;
                const int part = (x - 48) / 11;
                if (x >= 48 && part < 16 && (x - 48) % 11 < 8 && y >= 11 && y < 29) c = part * 100 < notice_level * 16 ? 0x000080 : 0x808080;
                row[x] = c;
            }
            Put(x0, y0 + y, row, W);
        }
    }
    int notice_picture = 0, notice_level = 0;
    long long notice_end = 0;
  public:
    unsigned long long pixels = 0, frames = 0;
    enum { Sun, Speaker, Silent };
    // The bar that answers a Fn key, for a second and a half.
    void Notice(int picture, int percent)
    {
        if (Width() < 320 || Height() < 200) return;
        notice_picture = picture; notice_level = std::clamp(percent, 0, 100);
        notice_end = Milliseconds() + 1500;
        DrawNotice();
    }
    // True when it has ended and the whole picture must be shown again.
    bool NoticeEnded()
    {
        if (!notice_end || Milliseconds() < notice_end) return false;
        notice_end = 0;
        last.clear();
        return true;
    }
    int Descriptor() const { return fd; }
    int Width() const { return int(info.fbi_width); }
    int Height() const { return int(info.fbi_height); }
    bool Open(int descriptor)
    {
        fd = descriptor;
        if (ioctl(fd, WSDISPLAYIO_GET_FBINFO, &info) < 0)
        {
            fprintf(stderr, "Neo98: this console has no frame buffer: %s\n"
                            "On a PC without a graphics driver, start NetBSD with \"vesa 800x600x32\" in /boot.cfg.\n", strerror(errno));
            return false;
        }
        if (info.fbi_bitsperpixel != 32 && info.fbi_bitsperpixel != 16)
        { fprintf(stderr, "Neo98: a screen with %u bits per pixel is not supported, only 16 and 32\n", info.fbi_bitsperpixel); return false; }
        int mode = WSDISPLAYIO_MODE_MAPPED;
        if (ioctl(fd, WSDISPLAYIO_SMODE, &mode) < 0) { fprintf(stderr, "Neo98: graphics mode: %s\n", strerror(errno)); return false; }
        void *at = mmap(nullptr, size_t(info.fbi_fbsize), PROT_READ | PROT_WRITE, MAP_SHARED, fd, off_t(info.fbi_fboffset));
        if (at == MAP_FAILED) { fprintf(stderr, "Neo98: frame buffer: %s\n", strerror(errno)); Close(); return false; }
        memory = static_cast<unsigned char *>(at);
        const auto &m = info.fbi_subtype.fbi_rgbmasks;
        fprintf(stderr, "NEO98 CONSOLE pixels bits=%u stride=%u red=%u@%u green=%u@%u blue=%u@%u\n", info.fbi_bitsperpixel, info.fbi_stride,
                m.red_size, m.red_offset, m.green_size, m.green_offset, m.blue_size, m.blue_offset);
        return true;
    }
    void Close()
    {
        if (fd < 0) return;
        if (memory) munmap(memory, size_t(info.fbi_fbsize));
        memory = nullptr;
        int mode = WSDISPLAYIO_MODE_EMUL;
        ioctl(fd, WSDISPLAYIO_SMODE, &mode);
        fd = -1;
    }
    ~Screen() { Close(); }
    // Screen to guest.
    void Guest(int &x, int &y) const
    {
        if (!guest_width) return;
        x = std::clamp(int((long long)(x - left) * guest_width / shown_width), 0, guest_width - 1);
        y = std::clamp(int((long long)(y - top) * guest_height / shown_height), 0, guest_height - 1);
    }
    // Only what changed goes to the screen: reading the memory of the picture
    // is cheap, writing to that of the screen is not.
    void Show(const uint32_t *from, int w, int h)
    {
        if (w != guest_width || h != guest_height) Place(w, h);
        const bool whole = last.size() != size_t(w) * h;
        if (whole) last.assign(from, from + size_t(w) * h);
        const bool same_size = shown_width == w && shown_height == h;
        bool any = whole;
        int first = h, end = 0;
        for (int y = 0; y < h; ++y)
        {
            const uint32_t *now = from + size_t(y) * w;
            uint32_t *before = &last[size_t(y) * w];
            int a = 0, b = w;
            if (!whole)
            {
                if (y < PublishedRows::Rows) { a = PublishedRows::left[y]; b = std::min(w, PublishedRows::right[y]); }
                while (a < b && now[a] == before[a]) ++a;
                while (b > a && now[b - 1] == before[b - 1]) --b;
                if (a >= b) continue;
                memcpy(before + a, now + a, size_t(b - a) * 4);
            }
            any = true;
            first = std::min(first, y); end = y + 1;
            if (same_size) { Put(left + a, top + y, now + a, b - a); pixels += unsigned(b - a); }
        }
        if (!any) return;
        ++frames;
        if (same_size) { if (notice_end) DrawNotice(); return; }
        for (int y = first * shown_height / h; y < std::min(shown_height, end * shown_height / h + 1); ++y)
        {
            Shrink(from, w, h, y);
            Put(left, top + y, line.data(), shown_width);
            pixels += unsigned(shown_width);
        }
        if (notice_end) DrawNotice();
    }
};

// The Fn keys of an Eee PC. The kernel and the BIOS change the volume, the
// brightness and the radio themselves; asus(4), with kernel/asus-hotkeys.patch,
// says which key it was.
class Hotkeys
{
    int last = -1;
    long long asked = 0;
    bool there = true;
  public:
    // The ACPI code of a key pressed since the last call, or 0.
    int Take()
    {
        const long long now = Milliseconds();
        if (!there || now - asked < 120) return 0;
        asked = now;
        int event = 0;
        size_t size = sizeof event;
        if (sysctlbyname("hw.asus0.event", &event, &size, nullptr, 0)) { there = false; return 0; }
        const bool first = last < 0, same = event == last;
        last = event;
        return first || same ? 0 : event & 0xff;
    }
    static int Brightness(int screen)
    {
        wsdisplay_param p{};
        p.param = WSDISPLAYIO_PARAM_BRIGHTNESS;
        if (ioctl(screen, WSDISPLAYIO_GETPARAM, &p) || p.max <= p.min) return -1;
        return (p.curval - p.min) * 100 / (p.max - p.min);
    }
};

// The speed of the pointer grows with that of the hand, and the pad is deaf for
// a moment after a key: the palm touches it.
class Pointer
{
    double rest_x = 0, rest_y = 0;
    long long moved = 0, typed = 0;
    int speed = 3, ignored = 0;
    int range[2] = {0, 0}, lowest[2] = {0, 0};
    bool pad = false, calibrated = false;
    bool Palm(long long now) const { return pad && typed && now - typed < 300; }
  public:
    int x = 0, y = 0, width = 1, height = 1;
    void Open(int fd, int w, int h)
    {
        width = w; height = h; x = w / 2; y = h / 2;
        if (const char *given = getenv("NEO98_POINTER_SPEED")) speed = std::clamp(atoi(given), 1, 5);
        for (const char *name : {"hw.synaptics.edge_left", "hw.elantech.xy_precision_shift", "hw.alps.touchpad_movement_threshold"})
        {
            int value; size_t size = sizeof value;
            if (!sysctlbyname(name, &value, &size, nullptr, 0)) pad = true;
        }
        wsmouse_calibcoords limits{};
        if (!ioctl(fd, WSMOUSEIO_GCALIBCOORDS, &limits) && limits.maxx > limits.minx && limits.maxy > limits.miny)
        {
            calibrated = true;
            lowest[0] = limits.minx; range[0] = limits.maxx; lowest[1] = limits.miny; range[1] = limits.maxy;
        }
    }
    void Typed() { typed = Milliseconds(); }
    void Move(int dx, int dy)
    {
        static const double base[5] = {0.5, 0.8, 1.0, 1.1, 1.3}, slope[5] = {0.0, 0.06, 0.12, 0.2, 0.3};
        const long long now = Milliseconds();
        long long time = now - moved;
        if (!moved || time > 100) time = 10;
        moved = now;
        if (Palm(now)) return;
        const double v = std::min(12.0, std::sqrt(double(dx) * dx + double(dy) * dy) * 10 / double(std::max(4ll, time)));
        const double gain = base[speed - 1] * (1 + slope[speed - 1] * v);
        // What is left of the other direction must not hold the pointer back.
        if (dx * rest_x < 0) rest_x = 0;
        if (dy * rest_y < 0) rest_y = 0;
        const double fx = dx * gain + rest_x, fy = dy * gain + rest_y;
        rest_x = fx - int(fx); rest_y = fy - int(fy);
        x = std::clamp(x + int(fx), 0, width - 1);
        y = std::clamp(y + int(fy), 0, height - 1);
    }
    // A tablet, or the mouse of a virtual machine.
    void Absolute(int axis, int value)
    {
        const int size = axis ? height : width;
        if (!calibrated && value >= size) range[axis] = std::max(range[axis], std::max(value, 32767));
        long long at = value;
        if (range[axis] > lowest[axis]) at = (long long)(value - lowest[axis]) * (size - 1) / (range[axis] - lowest[axis]);
        (axis ? y : x) = int(std::clamp(at, 0ll, (long long)(size - 1)));
    }
    bool Ignore(int button, bool down)
    {
        const int bit = 1 << (button & 31);
        if (down) { if (button || !Palm(Milliseconds())) return false; ignored |= bit; return true; }
        const bool was = ignored & bit;
        ignored &= ~bit;
        return was;
    }
};

// A key as the layout of the kernel (wsconsctl encoding) has it.
class Keyboard
{
    wscons_keymap map[KS_NUMKEYCODES]{};
    int fd = -1;
    bool caps = false, num = true;
    void Lights() { int on = (caps ? WSKBD_LED_CAPS : 0) | (num ? WSKBD_LED_NUM : 0); ioctl(fd, WSKBDIO_SETLEDS, &on); }
  public:
    void Open(int descriptor)
    {
        fd = descriptor;
        int version = WSKBDIO_EVENT_VERSION;
        if (ioctl(fd, WSKBDIO_SETVERSION, &version) < 0) fprintf(stderr, "Neo98: keyboard events: %s\n", strerror(errno));
        wskbd_map_data data{};
        data.maplen = KS_NUMKEYCODES;
        data.map = map;
        if (ioctl(fd, WSKBDIO_GETMAP, &data) < 0) fprintf(stderr, "Neo98: keyboard layout: %s\n", strerror(errno));
        Lights();
    }
    static constexpr int Keys = KS_NUMKEYCODES;
    // What the key is, without the modifiers. Backspace has the symbol of
    // Delete too, with a command.
    keysym_t Plain(int code) const
    {
        const auto &key = map[code];
        if (key.group1[0] == KS_Delete && key.command != KS_voidSymbol) return KS_BackSpace;
        return key.group1[0] == KS_voidSymbol ? key.command : key.group1[0];
    }
    // What it makes.
    keysym_t Symbol(int code, bool shift, bool altgr) const
    {
        const auto &key = map[code];
        const keysym_t plain = Plain(code);
        if (plain == KS_BackSpace) return plain;
        if (altgr)
        {
            const keysym_t s = key.group2[shift && key.group2[1] != KS_voidSymbol];
            if (plain == KS_e && (s == KS_voidSymbol || s == KS_e || s == KS_E)) return 0x20ac; // the kernel has no euro
            if (s != KS_voidSymbol) return s;
        }
        if (KS_GROUP(plain) == KS_GROUP_Keypad) return num && key.group1[1] != KS_voidSymbol ? key.group1[1] : plain;
        const bool letter = (plain >= 'a' && plain <= 'z') || (plain >= 0xe0 && plain <= 0xfe && plain != 0xf7);
        const keysym_t upper = key.group1[1];
        // Caps Lock makes capitals of letters only when the key makes them.
        if (letter && caps && upper == plain - 32) shift = !shift;
        return shift && upper != KS_voidSymbol ? upper : plain;
    }
    bool Lock(keysym_t s)
    {
        if (s == KS_Caps_Lock) caps = !caps;
        else if (s == KS_Num_Lock) num = !num;
        else return false;
        Lights();
        return true;
    }
};
} // namespace Console
