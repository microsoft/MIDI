// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Helpers for the USB device test, which checks what happens when a device is unplugged or
// turned off while an app has it open. A driver that doesn't let go then can leave the MIDI
// service, or MIDI apps, stuck until a restart.

#include <evntrace.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace miditroubleshooter::usbtest
{
    // Counts what the MIDI service logs while the test runs: errors from the service and its
    // USB (kernel streaming) transports, and the event it writes when it gives up waiting for a
    // driver and has to leave a worker thread behind. Needs administrator rights.
    class ServiceEventWatcher
    {
    public:
        ServiceEventWatcher() = default;
        ~ServiceEventWatcher();

        ServiceEventWatcher(ServiceEventWatcher const&) = delete;
        ServiceEventWatcher& operator=(ServiceEventWatcher const&) = delete;

        // False when the trace session couldn't start, usually because the app isn't elevated.
        bool Start() noexcept;

        // Delivers what's still buffered, then stops. Safe to call more than once.
        void Stop() noexcept;

        // Stops, and makes any later Start fail. For the window closing while a test is
        // starting the session on another thread.
        void Close() noexcept;

        uint32_t ErrorCount() const noexcept { return m_errors.load(); }
        uint32_t AbandonedWorkerCount() const noexcept { return m_abandoned.load(); }

    private:
        static void WINAPI OnEvent(_In_ PEVENT_RECORD record);

        // with m_lock held
        void StopLocked() noexcept;

        // Start and Stop can come from the test and from the window closing at the same time
        std::mutex m_lock{};
        bool m_closed{ false };

        std::vector<BYTE> m_properties{};
        TRACEHANDLE m_session{ 0 };
        TRACEHANDLE m_consumer{ INVALID_PROCESSTRACE_HANDLE };
        std::thread m_thread{};

        std::atomic<uint32_t> m_errors{ 0 };
        std::atomic<uint32_t> m_abandoned{ 0 };
    };

    // The number of threads in a process, or 0 when it can't be read.
    uint32_t ProcessThreadCount(_In_ uint32_t const processId) noexcept;

    // Runs work on a thread of its own and waits for it, up to the limit. Returns false when it
    // didn't finish in time. The thread is then left behind, because it's stuck in a driver call
    // that nothing can cancel, so work must only use what it captured by value.
    bool RunWithTimeLimit(_In_ std::function<void()> work, _In_ std::chrono::milliseconds const limit) noexcept;
}
