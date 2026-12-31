#pragma once
// What Linux has and other POSIX systems (macOS now, the PS5's FreeBSD later) spell differently.
#if !defined(_WIN32) && !defined(__linux__)
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#if defined(MW3_PS5)
#include <pthread_np.h>
#endif
#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/thread_act.h>
#endif

namespace posix_compat
{
#if defined(__APPLE__)
    inline uint32_t ThreadId() { uint64_t id = 0; pthread_threadid_np(nullptr, &id); return uint32_t(id); }
    inline bool IsMainThread() { return pthread_main_np() != 0; }
    inline void Name(const char* name) { pthread_setname_np(name); }
    // A descriptor two mappings can share, with no name left behind.
    inline int SharedMemory()
    {
        char name[32];
        std::snprintf(name, sizeof name, "/mw3-bank-%d", int(getpid()));
        const int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd >= 0) shm_unlink(name);
        return fd;
    }
#elif defined(MW3_PS5)
    // The console: only the thread itself can ask for its kernel id.
    inline uint32_t ThreadId() { return uint32_t(pthread_getthreadid_np()); }
    inline bool IsMainThread() { static const uint32_t first = ThreadId(); return ThreadId() == first; }
    inline void Name(const char* name) { pthread_set_name_np(pthread_self(), name); }
#endif
}
#endif
