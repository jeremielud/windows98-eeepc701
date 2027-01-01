// SPDX-License-Identifier: GPL-2.0-or-later
// The sound of Windows through audio(4) of NetBSD: one thread takes frames out
// of the mixer of src/sound.h and writes them to /dev/audio. The same job as
// tools/host_audio.h, without SDL. The microphone is read the same way.
#pragma once
#include "../src/sound.h"
#include <sys/audioio.h>
#include <sys/ioctl.h>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

namespace NetBsdAudio
{
class Device
{
    static constexpr unsigned BlockFrames = 1024; // 23 milliseconds
    int fd = -1;
    bool refused = false;
    std::atomic<bool> stopping{false};
    pthread_t thread{};
    pthread_mutex_t lock;

    static void *Play(void *self) { static_cast<Device *>(self)->Play(); return nullptr; }
    void Play()
    {
        short frames[BlockFrames * Sound::OutputChannels];
        while (!stopping)
        {
            pthread_mutex_lock(&lock);
            Sound::Shared().Render(frames, BlockFrames);
            pthread_mutex_unlock(&lock);
            const char *from = reinterpret_cast<const char *>(frames);
            for (size_t left = sizeof frames; left && !stopping;)
            {
                const ssize_t done = write(fd, from, left); // waits until the device has room
                if (done > 0) { from += done; left -= size_t(done); }
                else if (done < 0 && errno != EINTR) { fprintf(stderr, "Neo98: /dev/audio: %s\n", strerror(errno)); return; }
            }
        }
    }
    bool Start()
    {
        if (fd >= 0) return true;
        if (refused) return false; // a machine without sound is not asked again
        refused = true;
        const char *path = getenv("NEO98_AUDIO");
        fd = open(path && *path ? path : "/dev/audio", O_WRONLY | O_CLOEXEC);
        if (fd < 0) { fprintf(stderr, "Neo98: no sound, /dev/audio: %s\n", strerror(errno)); return false; }
        audio_info_t info;
        AUDIO_INITINFO(&info);
        info.mode = AUMODE_PLAY;
        info.play.sample_rate = Sound::OutputRate;
        info.play.channels = Sound::OutputChannels;
        info.play.precision = 16;
        info.play.encoding = AUDIO_ENCODING_SLINEAR_LE;
        info.blocksize = BlockFrames * Sound::OutputChannels * 2;
        info.hiwat = 3; // at most three blocks wait, so that sound is not late
        info.lowat = 2;
        sigset_t all, before;
        if (ioctl(fd, AUDIO_SETINFO, &info) < 0)
            fprintf(stderr, "Neo98: no sound, AUDIO_SETINFO: %s\n", strerror(errno));
        else
        {
            // The signals of the engine belong to the threads of Windows.
            sigfillset(&all);
            pthread_sigmask(SIG_BLOCK, &all, &before);
            stopping = false;
            const int error = pthread_create(&thread, nullptr, Play, this);
            pthread_sigmask(SIG_SETMASK, &before, nullptr);
            if (!error) { refused = false; return true; }
            fprintf(stderr, "Neo98: no sound: %s\n", strerror(error));
        }
        close(fd); fd = -1;
        return false;
    }
    void Stop()
    {
        if (fd < 0) return;
        stopping = true;
        pthread_join(thread, nullptr);
        ioctl(fd, AUDIO_FLUSH, nullptr);
        close(fd); fd = -1;
    }
  public:
    Device()
    {
        pthread_mutexattr_t kind;
        pthread_mutexattr_init(&kind);
        pthread_mutexattr_settype(&kind, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&lock, &kind);
        pthread_mutexattr_destroy(&kind);
    }
    ~Device() { Stop(); }
    void Install()
    {
        Sound::Output output;
        output.owner = this;
        output.Start = [](void *o) { return static_cast<Device *>(o)->Start(); };
        output.Stop = [](void *o) { static_cast<Device *>(o)->Stop(); };
        output.Lock = [](void *o) { pthread_mutex_lock(&static_cast<Device *>(o)->lock); };
        output.Unlock = [](void *o) { pthread_mutex_unlock(&static_cast<Device *>(o)->lock); };
        output.block = BlockFrames;
        Sound::SetOutput(output);
    }
};

// The loudness of the machine, which the Fn keys change in the mixer of the
// kernel: 0 to 100, -1 when it is silent.
inline int Loudness()
{
    const int fd = open("/dev/mixer", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    int level = 0;
    bool silent = false;
    mixer_devinfo_t info{};
    for (info.index = 0; !ioctl(fd, AUDIO_MIXER_DEVINFO, &info); ++info.index)
    {
        if (strcmp(info.label.name, AudioNmaster) || info.type != AUDIO_MIXER_VALUE) continue;
        mixer_ctrl_t control{};
        control.dev = info.index; control.type = AUDIO_MIXER_VALUE; control.un.value.num_channels = info.un.v.num_channels;
        if (!ioctl(fd, AUDIO_MIXER_READ, &control)) level = control.un.value.level[0] * 100 / AUDIO_MAX_GAIN;
        mixer_devinfo_t mute{}; // the next control of the same chain
        mute.index = info.next;
        if (info.next != AUDIO_MIXER_LAST && !ioctl(fd, AUDIO_MIXER_DEVINFO, &mute) && mute.type == AUDIO_MIXER_ENUM && !strcmp(mute.label.name, AudioNmute))
        {
            mixer_ctrl_t state{};
            state.dev = mute.index; state.type = AUDIO_MIXER_ENUM;
            if (!ioctl(fd, AUDIO_MIXER_READ, &state)) silent = state.un.ord != 0;
        }
        break;
    }
    close(fd);
    return silent ? -1 : level;
}

class Microphone
{
    int fd = -1;
    std::atomic<bool> stopping{false};
    pthread_t thread{};
    pthread_mutex_t lock;
    static const char *Path() { const char *path = getenv("NEO98_MICROPHONE"); return path && *path ? path : "/dev/audio"; }
    void Listen()
    {
        short frames[512];
        while (!stopping)
        {
            const ssize_t size = read(fd, frames, sizeof frames); // waits for the device
            if (size < 0 && errno == EINTR) continue;
            if (size <= 0) { fprintf(stderr, "Neo98: microphone: %s\n", size ? strerror(errno) : "no data"); return; }
            pthread_mutex_lock(&lock);
            Sound::Microphone::Push(frames, unsigned(size) / 2);
            pthread_mutex_unlock(&lock);
        }
    }
    static void *Listen(void *self) { static_cast<Microphone *>(self)->Listen(); return nullptr; }
    unsigned Start()
    {
        if (fd >= 0) return Sound::InputRunning;
        fd = open(Path(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) { fprintf(stderr, "Neo98: microphone: %s\n", strerror(errno)); return errno == EACCES ? Sound::InputDenied : Sound::InputFailed; }
        audio_info_t info;
        AUDIO_INITINFO(&info);
        info.mode = AUMODE_RECORD;
        info.record.sample_rate = Sound::InputRate;
        info.record.channels = 1;
        info.record.precision = 16;
        info.record.encoding = AUDIO_ENCODING_SLINEAR_LE;
        sigset_t all, before;
        int error = ioctl(fd, AUDIO_SETINFO, &info) < 0 ? errno : 0;
        if (!error)
        {
            sigfillset(&all);
            pthread_sigmask(SIG_BLOCK, &all, &before);
            stopping = false;
            error = pthread_create(&thread, nullptr, Listen, this);
            pthread_sigmask(SIG_SETMASK, &before, nullptr);
        }
        if (!error) { fprintf(stderr, "NEO98 MICROPHONE driver=audio rate=%u\n", Sound::InputRate); return Sound::InputRunning; }
        fprintf(stderr, "Neo98: microphone: %s\n", strerror(error));
        close(fd); fd = -1;
        return Sound::InputFailed;
    }
    void Stop()
    {
        if (fd < 0) return;
        stopping = true;
        pthread_join(thread, nullptr);
        close(fd); fd = -1;
    }
    static bool Present()
    {
        const int ctl = open("/dev/audioctl", O_RDONLY | O_CLOEXEC);
        if (ctl < 0) return false;
        int can = 0;
        const bool there = !ioctl(ctl, AUDIO_GETPROPS, &can) && (can & AUDIO_PROP_CAPTURE);
        close(ctl);
        return there;
    }
  public:
    Microphone()
    {
        pthread_mutexattr_t kind;
        pthread_mutexattr_init(&kind);
        pthread_mutexattr_settype(&kind, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&lock, &kind);
        pthread_mutexattr_destroy(&kind);
    }
    ~Microphone() { Stop(); }
    void Install()
    {
        Sound::Input input;
        input.owner = this;
        input.Present = [](void *) { return Present(); };
        input.Start = [](void *o) { return static_cast<Microphone *>(o)->Start(); };
        input.Poll = [](void *o) { return static_cast<Microphone *>(o)->Start(); };
        input.Stop = [](void *o) { static_cast<Microphone *>(o)->Stop(); };
        input.Lock = [](void *o) { pthread_mutex_lock(&static_cast<Microphone *>(o)->lock); };
        input.Unlock = [](void *o) { pthread_mutex_unlock(&static_cast<Microphone *>(o)->lock); };
        Sound::SetInput(input);
    }
};
} // namespace NetBsdAudio
