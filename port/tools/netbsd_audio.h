// SPDX-License-Identifier: GPL-2.0-or-later
// The sound of Windows through audio(4) of NetBSD: one thread takes frames out
// of the mixer of src/sound.h and writes them to /dev/audio. The same job as
// tools/host_audio.h, without SDL. There is no microphone.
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
} // namespace NetBsdAudio
