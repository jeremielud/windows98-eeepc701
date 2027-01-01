// SPDX-License-Identifier: GPL-2.0-or-later
// CAMERA.EXE: the webcam, photos (BMP) and films with sound (AVI, 15-bit pictures, 11 kHz).
// host98.c writes the pictures to CAMERA98.FRM: "EEEC", number, width, height, then two
// pictures of 24 bits, bottom line first; picture number n is in place n & 1.
#include "common.h"
#define Width 320
#define Height 240
#define Picture (Width * Height * 3)
#define Small (Width * Height * 2)
#define FramesPerSecond 10
#define Blocks 6
#define BlockBytes 1100 // a tenth of a second of sound
enum { PhotoId = 100, FilmId, CloseId = 2 };
static H photo, film, message_line;
static char answer[2000];
static LINK host = {"C:\\WINDOWS\\CAMERA98.REQ", "C:\\WINDOWS\\CAMERA98.REP", answer, sizeof answer, 0, 0};
static B picture[Picture], small[Small];
static U shown, have, asked, waiting;
static H movie = (H)-1;
static U movie_from, movie_frames, movie_bytes, sound_bytes, chunks;
static struct { U id, flags, at, size; } index_[24000]; // twenty minutes
static void *sound; // waveIn, 0 without a microphone
static WAVEHDR heads[Blocks];
static char blocks[Blocks][BlockBytes];
static I(__stdcall *in_open)(void **, U, const WAVEFORMAT *, U, U, U), (__stdcall *in_prepare)(void *, WAVEHDR *, U), (__stdcall *in_add)(void *, WAVEHDR *, U),
    (__stdcall *in_start)(void *), (__stdcall *in_reset)(void *), (__stdcall *in_unprepare)(void *, WAVEHDR *, U), (__stdcall *in_close)(void *);
static char movie_name[300];

static const BITMAPINFO dib = {40, Width, Height, 1, 24, 0, Picture, 0, 0, 0, 0};
static void draw(H dc) { if (have) SetDIBitsToDevice(dc, 10, 10, Width, Height, 0, 0, 0, Height, picture, &dib, 0); }
static void say(const char *a, const char *b) { char s[400]; add(add(s, a), b); SetWindowTextA(message_line, s); }

// PHOTO001.BMP, in the folder of documents where there is one.
static H new_file(const char *stem, const char *ending, char *name)
{
    char folder[300];
    I(__stdcall * special)(H, char *, I, I) = (void *)GetProcAddress(LoadLibraryA("SHELL32.DLL"), "SHGetSpecialFolderPathA");
    folder[0] = 0;
    if (!special || !special(window, folder, 5, 1) || !folder[0]) add(folder, "C:");
    if (folder[length(folder) - 1] == '\\') folder[length(folder) - 1] = 0;
    for (I n = 1; n < 1000; ++n)
    {
        char digits[4] = {(char)('0' + n / 100), (char)('0' + n / 10 % 10), (char)('0' + n % 10), 0};
        add(add(add(add(add(name, folder), "\\"), stem), digits), ending);
        H f = CreateFileA(name, 0x40000000, 0, 0, 1, 0x80, 0); // CREATE_NEW
        if (f != (H)-1) return f;
    }
    return (H)-1;
}
static I put(H f, const void *data, U size) { U done = 0; return WriteFile(f, data, size, &done, 0) && done == size; }
static void take_photo(void)
{
    char name[320];
    if (!have) return;
    H f = new_file("PHOTO", ".BMP", name);
    B head[14] = {'B', 'M'};
    *(U *)(void *)(head + 2) = 54 + Picture; *(U *)(void *)(head + 10) = 54;
    const I good = f != (H)-1 && put(f, head, 14) && put(f, &dib, 40) && put(f, picture, Picture);
    if (f != (H)-1) CloseHandle(f);
    say(good ? text[TSaved] : text[TNotWritten], good ? name : "");
}

static char *four(char *p, const char *name) { memcpy(p, name, 4); return p + 4; }
static char *word4(char *p, U v) { memcpy(p, &v, 4); return p + 4; }
static char *word2(char *p, U v) { memcpy(p, &v, 2); return p + 2; }
#define HeadBytes 512
static I movie_head(void)
{
    static char head[HeadBytes];
    const U streams = sound ? 2 : 1;
    char *p = head, *list;
    memset(head, 0, sizeof head);
    p = four(word4(four(p, "RIFF"), HeadBytes - 8 + movie_bytes + 8 + chunks * 16), "AVI ");
    p = four(p, "LIST"); list = p; p = four(p + 4, "hdrl");
    p = word4(four(p, "avih"), 56);
    p = word4(p, 1000000 / FramesPerSecond); p = word4(p, Small * FramesPerSecond + 11025); p = word4(p, 0); p = word4(p, 0x110);
    p = word4(p, movie_frames); p = word4(p, 0); p = word4(p, streams); p = word4(p, Small); p = word4(p, Width); p = word4(p, Height); p += 16;
    p = word4(four(p, "LIST"), 4 + 8 + 56 + 8 + 40); p = four(p, "strl");
    p = word4(four(p, "strh"), 56); p = four(four(p, "vids"), "DIB "); p += 12;
    p = word4(p, 1); p = word4(p, FramesPerSecond); p = word4(p, 0); p = word4(p, movie_frames); p = word4(p, Small); p = word4(p, ~0u); p = word4(p, 0);
    p = word2(word2(word2(word2(p, 0), 0), Width), Height);
    p = word4(four(p, "strf"), 40);
    { BITMAPINFO f = dib; f.bits = 16; f.bytes = Small; memcpy(p, &f, 40); p += 40; }
    if (sound)
    {
        p = word4(four(p, "LIST"), 4 + 8 + 56 + 8 + 16); p = four(p, "strl");
        p = word4(four(p, "strh"), 56); p = word4(four(p, "auds"), 1); p += 12;
        p = word4(p, 1); p = word4(p, 11025); p = word4(p, 0); p = word4(p, sound_bytes); p = word4(p, BlockBytes); p = word4(p, ~0u); p = word4(p, 1); p += 8;
        p = word4(four(p, "strf"), 16); p = word2(word2(p, 1), 1); p = word4(word4(p, 11025), 11025); p = word2(word2(p, 1), 8);
    }
    word4(list, (U)(p - list) - 4);
    p = word4(four(p, "JUNK"), (U)(head + HeadBytes - 12 - 8 - p)); // up to the pictures
    p = head + HeadBytes - 12;
    four(word4(four(p, "LIST"), movie_bytes + 4), "movi");
    return put(movie, head, HeadBytes);
}
static I add_chunk(U id, const void *data, U size)
{
    static const char zero;
    if (chunks == sizeof index_ / sizeof index_[0]) return 0;
    index_[chunks].id = id; index_[chunks].flags = 16; index_[chunks].at = movie_bytes + 4; index_[chunks].size = size;
    ++chunks;
    movie_bytes += 8 + size + (size & 1);
    return put(movie, &id, 4) && put(movie, &size, 4) && put(movie, data, size) && (!(size & 1) || put(movie, &zero, 1));
}
static void open_sound(void)
{
    static const WAVEFORMAT format = {1, 1, 11025, 11025, 1, 8, 0};
    H m = LoadLibraryA("WINMM.DLL");
    in_open = (void *)GetProcAddress(m, "waveInOpen"); in_prepare = (void *)GetProcAddress(m, "waveInPrepareHeader");
    in_add = (void *)GetProcAddress(m, "waveInAddBuffer"); in_start = (void *)GetProcAddress(m, "waveInStart"); in_reset = (void *)GetProcAddress(m, "waveInReset");
    in_unprepare = (void *)GetProcAddress(m, "waveInUnprepareHeader"); in_close = (void *)GetProcAddress(m, "waveInClose");
    sound = 0;
    if (!in_open || !in_prepare || !in_add || !in_start || !in_reset || !in_unprepare || !in_close || in_open(&sound, (U)-1, &format, 0, 0, 0)) { sound = 0; return; }
    for (I i = 0; i < Blocks; ++i)
    {
        memset(&heads[i], 0, sizeof heads[i]);
        heads[i].data = blocks[i]; heads[i].length = BlockBytes;
        in_prepare(sound, &heads[i], sizeof heads[i]);
        in_add(sound, &heads[i], sizeof heads[i]);
    }
    in_start(sound);
}
static I take_sound(I last)
{
    static I next;
    I good = 1;
    if (!sound) return 1;
    if (!sound_bytes && !movie_bytes) next = 0;
    for (I i = 0; i < Blocks && (heads[next].flags & 1); ++i, next = (next + 1) % Blocks) // WHDR_DONE, in their order
    {
        if (heads[next].recorded) { good = good && add_chunk(0x62773130, heads[next].data, heads[next].recorded); sound_bytes += heads[next].recorded; } // "01wb"
        heads[next].flags &= ~1u;
        heads[next].recorded = 0;
        if (!last) in_add(sound, &heads[next], sizeof heads[next]);
    }
    return good;
}
static void stop_film(I good)
{
    if (movie == (H)-1) return;
    if (sound) { in_reset(sound); good = take_sound(1) && good; for (I i = 0; i < Blocks; ++i) in_unprepare(sound, &heads[i], sizeof heads[i]); in_close(sound); }
    const U size = chunks * 16, id = 0x31786469; // "idx1"
    good = put(movie, &id, 4) && put(movie, &size, 4) && put(movie, index_, size) && good;
    SetFilePointer(movie, 0, 0, 0);
    good = movie_head() && good;
    CloseHandle(movie);
    movie = (H)-1; sound = 0;
    SetWindowTextA(film, text[TFilm]);
    say(good ? text[TSaved] : text[TNotWritten], good ? movie_name : "");
}
static void start_film(void)
{
    if (!have) return;
    movie_frames = movie_bytes = sound_bytes = chunks = 0;
    movie = new_file("FILM", ".AVI", movie_name);
    if (movie == (H)-1) { say(text[TNotWritten], ""); return; }
    open_sound();
    movie_from = GetTickCount();
    if (!movie_head()) { stop_film(0); return; }
    SetWindowTextA(film, text[TStopFilm]);
}
// As many pictures as the time asks for, so that picture and sound stay together.
static void film_picture(void)
{
    const U due = (GetTickCount() - movie_from) * FramesPerSecond / 1000 + 1;
    I good = take_sound(0);
    if (movie_frames < due)
    {
        W *to = (W *)(void *)small;
        const B *from = picture;
        for (I i = 0; i < Width * Height; ++i, from += 3) *to++ = (W)(from[0] >> 3 | (from[1] >> 3) << 5 | (from[2] >> 3) << 10);
    }
    for (I i = 0; good && movie_frames < due && i < 20; ++i) { good = add_chunk(0x62643030, small, Small); ++movie_frames; } // "00db"
    if (!good) { stop_film(chunks == sizeof index_ / sizeof index_[0]); return; }
    char s[20];
    const U seconds = (GetTickCount() - movie_from) / 1000;
    char *p = add(add_number(s, seconds / 60), seconds % 60 < 10 ? ":0" : ":");
    add_number(p, seconds % 60);
    char all[100];
    add(add(all, s), sound ? "" : text[TNoSound]);
    say(text[TFilming], all);
}
static void look(void)
{
    U head[4], n = 0;
    H f = CreateFileA("C:\\WINDOWS\\CAMERA98.FRM", 0x80000000, 3, 0, 3, 0, 0);
    if (f == (H)-1) return;
    if (ReadFile(f, head, 16, &n, 0) && n == 16 && head[0] == 0x43454545 && head[1] != shown && head[2] == Width && head[3] == Height)
    {
        SetFilePointer(f, 16 + (I)(head[1] & 1) * Picture, 0, 0);
        if (ReadFile(f, picture, Picture, &n, 0) && n == Picture)
        {
            shown = head[1];
            if (!have) { have = 1; EnableWindow(photo, 1); EnableWindow(film, 1); SetWindowTextA(message_line, ""); SetFocus(photo); }
            H dc = GetDC(window);
            draw(dc);
            ReleaseDC(window, dc);
        }
    }
    CloseHandle(f);
}
static void tick(void)
{
    const U now = GetTickCount();
    if (waiting)
    {
        char *p = link_received(&host);
        if (p)
        {
            waiting = 0;
            if (starts(p, "NONE")) { say(text[TNoCamera], ""); }
            else if (starts(p, "FORMAT")) say(text[TCameraFormat], "");
        }
        else if (now - host.at > 8000) { waiting = 0; say(text[TNoHost], ""); }
    }
    if (!waiting && now - asked > 1500) { asked = now; link_send(&host, "VIEW", 0, 0); waiting = 1; }
    look();
    if (movie != (H)-1) film_picture();
}
static I __stdcall procedure(H w, U message, U a, I b)
{
    switch (message)
    {
    case 0x113: tick(); return 0;
    case 0x0f: // WM_PAINT
    {
        const I r = DefWindowProcA(w, message, a, b);
        H dc = GetDC(w);
        draw(dc);
        ReleaseDC(w, dc);
        return r;
    }
    case 0x111:
        switch (a & 0xffff)
        {
        case 1: case PhotoId: take_photo(); return 0;
        case FilmId: if (movie == (H)-1) start_film(); else stop_film(1); return 0;
        case CloseId: stop_film(1); DestroyWindow(w); return 0;
        }
        return 0;
    case 0x10: stop_film(1); DestroyWindow(w); return 0;
    case 2: link_send(&host, "CLOSE", 0, 0); PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(w, message, a, b);
}
void start(void)
{
    choose_language();
    main_window("Camera98", text[TCameraTitle], procedure, 340, 336);
    control("STATIC", "", 0x07, 0, 9, 9, 322, 242, 0); // black frame
    message_line = control("STATIC", text[TStarting], 0x80, 0, 10, 258, 320, 30, 0);
    photo = control("BUTTON", text[TPhoto], 0x00010001, 0, 10, 300, 100, 26, PhotoId);
    film = control("BUTTON", text[TFilm], 0x00010000, 0, 120, 300, 100, 26, FilmId);
    control("BUTTON", text[TClose], 0x00010000, 0, 230, 300, 100, 26, CloseId);
    EnableWindow(photo, 0); EnableWindow(film, 0);
    link_open(&host);
    asked = GetTickCount() - 5000;
    ShowWindow(window, 1);
    SetTimer(window, 1, 60, 0);
    run();
}
