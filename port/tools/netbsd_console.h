// SPDX-License-Identifier: GPL-2.0-or-later
// The console of NetBSD without X: the frame buffer of wsdisplay(4), and the
// events of wskbd(4) and wsmouse(4). Parts of it come from the display server
// of Platine, by the same author.
#pragma once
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
  public:
    unsigned long long pixels = 0, frames = 0;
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
                if (!memcmp(now, before, size_t(w) * 4)) continue;
                while (now[a] == before[a]) ++a;
                while (now[b - 1] == before[b - 1]) --b;
                memcpy(before + a, now + a, size_t(b - a) * 4);
            }
            any = true;
            first = std::min(first, y); end = y + 1;
            if (same_size) { Put(left + a, top + y, now + a, b - a); pixels += unsigned(b - a); }
        }
        if (!any) return;
        ++frames;
        if (same_size) return;
        for (int y = first * shown_height / h; y < std::min(shown_height, end * shown_height / h + 1); ++y)
        {
            const uint32_t *row = from + size_t(y * h / shown_height) * w;
            for (int x = 0; x < shown_width; ++x) line[x] = row[x * w / shown_width];
            Put(left, top + y, line.data(), shown_width);
            pixels += unsigned(shown_width);
        }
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
