// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Tells transports and transforms that implement IMidiSystemPowerEventSink when the system is
// about to sleep or hibernate, and when it is running again.
//
// Suspend and resume come from PowerRegisterSuspendResumeNotification. A resume is also found by
// watching the gap between interrupt time, which counts time asleep, and unbiased interrupt time,
// which does not, so a missed notification still leads to a Resumed event.
class CMidiPowerManager
{
public:

    CMidiPowerManager() {}
    ~CMidiPowerManager() {}

    HRESULT Initialize(
        _In_ std::shared_ptr<CMidiDeviceManager>& deviceManager,
        _In_ std::shared_ptr<CMidiClientManager>& clientManager);

    HRESULT Shutdown();

private:

    enum class NotificationKind
    {
        Suspend,
        Resume
    };

    struct Notification
    {
        NotificationKind Kind{ NotificationKind::Resume };

        // Set once the dispatcher has handled the notification, so a suspend can wait for it.
        std::shared_ptr<wil::unique_event> Handled;
    };

    // Shared with the threadpool calls, which can still be running after a dispatch has
    // stopped waiting for them.
    struct CallTracker
    {
        wil::srwlock Lock;
        LONG Outstanding{ 0 };
        wil::unique_event Idle{ wil::EventOptions::ManualReset | wil::EventOptions::Signaled };
    };

    struct CallBatch
    {
        std::atomic<LONG> Remaining{ 0 };
        wil::unique_event Done{ wil::EventOptions::ManualReset };
    };

    struct SinkCall
    {
        wil::com_ptr_nothrow<IMidiSystemPowerEventSink> Sink;
        std::shared_ptr<std::mutex> Serial;
        std::shared_ptr<CallBatch> Batch;
        std::shared_ptr<CallTracker> Tracker;
        MidiSystemPowerEvent PowerEvent{ MidiSystemPowerEvent_Resumed };
        MidiSystemPowerEventFlags Flags{ MidiSystemPowerEventFlags_None };
        UINT64 Sequence{ 0 };
        UINT64 SleepDurationTicks{ 0 };
        UINT32 DeadlineMilliseconds{ 0 };
    };

    struct Sink
    {
        wil::com_ptr_nothrow<IMidiSystemPowerEventSink> PowerEventSink;
        std::shared_ptr<std::mutex> Serial;
    };

    static ULONG CALLBACK OnPowerNotification(
        _In_opt_ PVOID context,
        _In_ ULONG type,
        _In_opt_ PVOID setting);

    static DWORD WINAPI DispatcherThread(
        _In_ LPVOID context);

    static VOID CALLBACK SinkCallback(
        _Inout_ PTP_CALLBACK_INSTANCE instance,
        _Inout_opt_ PVOID context);

    void Enqueue(
        _In_ Notification const& notification);

    void DispatcherLoop();

    void HandleSuspend();

    void HandleResume(
        _In_ bool detected);

    void CheckForUnnotifiedResume();

    void Dispatch(
        _In_ MidiSystemPowerEvent powerEvent,
        _In_ MidiSystemPowerEventFlags flags,
        _In_ UINT64 sleepDurationTicks,
        _In_ UINT32 deadlineMilliseconds,
        _In_ DWORD waitMilliseconds);

    std::vector<Sink> CollectSinks();

    // Time spent asleep since boot, in 100 ns units.
    static ULONGLONG SleepTime() noexcept;

    // Time awake since boot, in 100 ns units.
    static ULONGLONG AwakeTime() noexcept;

    UINT64 ToQpcTicks(
        _In_ ULONGLONG hundredNanoseconds) const noexcept;

    // How long midisrv waits for plugins to handle Suspending. The suspend notification itself
    // waits a little longer, so the dispatch can finish and report.
    static constexpr UINT32 SuspendDeadlineMilliseconds{ 1000 };
    static constexpr DWORD SuspendNotificationWaitMilliseconds{ 1500 };

    // How long the dispatcher waits for plugins to return from Resumed and ResumeSettled before
    // it moves on. They are asked to return at once and do their work elsewhere.
    static constexpr DWORD ResumeWaitMilliseconds{ 5000 };

    static constexpr DWORD CheckIntervalMilliseconds{ 5000 };
    static constexpr ULONGLONG SettleDelay{ 10ull * 10000000ull };

    // More time asleep than this, with no resume notification, is treated as a resume.
    static constexpr ULONGLONG MinimumUnnotifiedSleep{ 2ull * 10000000ull };

    // A suspend with no sleep and no resume after this much time awake is treated as a resume,
    // so a canceled sleep does not leave transports waiting.
    static constexpr ULONGLONG SuspendWithoutSleepTimeout{ 30ull * 10000000ull };

    std::shared_ptr<CMidiDeviceManager> m_deviceManager;
    std::shared_ptr<CMidiClientManager> m_clientManager;

    std::shared_ptr<CallTracker> m_callTracker;

    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS m_subscribeParameters{};
    HPOWERNOTIFY m_powerNotification{ nullptr };

    std::atomic<bool> m_stopping{ false };
    wil::unique_event m_stopEvent;
    wil::unique_event m_queueEvent;
    wil::unique_handle m_dispatcherThread;

    wil::srwlock m_queueLock;
    std::deque<Notification> m_queue;

    LONGLONG m_qpcFrequency{ 0 };

    // Everything below is used only on the dispatcher thread.
    std::map<IUnknown*, std::shared_ptr<std::mutex>> m_sinkSerial;
    UINT64 m_sequence{ 0 };
    bool m_suspended{ false };
    ULONGLONG m_lastSleepTime{ 0 };
    ULONGLONG m_lastCheckedSleepTime{ 0 };
    bool m_unnotifiedSleepSeen{ false };
    ULONGLONG m_suspendAwakeTime{ 0 };
    bool m_settlePending{ false };
    ULONGLONG m_settleDueAwakeTime{ 0 };
    MidiSystemPowerEventFlags m_lastResumeFlags{ MidiSystemPowerEventFlags_None };
    UINT64 m_lastSleepDurationTicks{ 0 };
};
