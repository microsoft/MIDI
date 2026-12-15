// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "stdafx.h"

_Use_decl_annotations_
HRESULT
CMidiPowerManager::Initialize(
    std::shared_ptr<CMidiDeviceManager>& deviceManager,
    std::shared_ptr<CMidiClientManager>& clientManager
)
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    RETURN_HR_IF(E_INVALIDARG, deviceManager == nullptr);
    RETURN_HR_IF(E_INVALIDARG, clientManager == nullptr);

    m_deviceManager = deviceManager;
    m_clientManager = clientManager;

    LARGE_INTEGER frequency{ 0 };
    QueryPerformanceFrequency(&frequency);
    m_qpcFrequency = frequency.QuadPart;

    try
    {
        m_callTracker = std::make_shared<CallTracker>();
    }
    CATCH_RETURN();

    m_lastSleepTime = SleepTime();

    try
    {
        m_stopEvent.create(wil::EventOptions::ManualReset);
        m_queueEvent.create(wil::EventOptions::None);
    }
    CATCH_RETURN();

    m_dispatcherThread.reset(CreateThread(nullptr, 0, &CMidiPowerManager::DispatcherThread, this, 0, nullptr));
    RETURN_LAST_ERROR_IF_NULL(m_dispatcherThread.get());

    m_subscribeParameters.Callback = &CMidiPowerManager::OnPowerNotification;
    m_subscribeParameters.Context = this;

    auto const registerResult = PowerRegisterSuspendResumeNotification(
        DEVICE_NOTIFY_CALLBACK,
        &m_subscribeParameters,
        &m_powerNotification);

    if (registerResult != ERROR_SUCCESS)
    {
        // The sleep check on the dispatcher thread still finds resumes, so carry on without it.
        m_powerNotification = nullptr;

        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Unable to register for suspend and resume notifications. Resumes will be found by checking time spent asleep.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingHResult(HRESULT_FROM_WIN32(registerResult), MIDI_TRACE_EVENT_HRESULT_FIELD)
        );
    }

    return S_OK;
}

HRESULT
CMidiPowerManager::Shutdown()
{
    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"Enter", MIDI_TRACE_EVENT_MESSAGE_FIELD)
    );

    if (m_stopping.exchange(true))
    {
        return S_OK;
    }

    if (m_powerNotification != nullptr)
    {
        LOG_IF_WIN32_ERROR(PowerUnregisterSuspendResumeNotification(m_powerNotification));
        m_powerNotification = nullptr;
    }

    if (m_stopEvent)
    {
        m_stopEvent.SetEvent();
    }

    if (m_dispatcherThread)
    {
        WaitForSingleObject(m_dispatcherThread.get(), INFINITE);
        m_dispatcherThread.reset();
    }

    // Release any suspend notification still waiting on the queue.
    {
        auto lock = m_queueLock.lock_exclusive();

        for (auto const& notification : m_queue)
        {
            if (notification.Handled && *notification.Handled)
            {
                notification.Handled->SetEvent();
            }
        }

        m_queue.clear();
    }

    // Plugins are shut down after this returns, so no call may still be running in one.
    if (m_callTracker)
    {
        WaitForSingleObject(m_callTracker->Idle.get(), INFINITE);
    }

    m_deviceManager.reset();
    m_clientManager.reset();

    return S_OK;
}

_Use_decl_annotations_
ULONG CALLBACK
CMidiPowerManager::OnPowerNotification(
    PVOID context,
    ULONG type,
    PVOID /*setting*/
)
{
    auto self = static_cast<CMidiPowerManager*>(context);

    if (self == nullptr || self->m_stopping)
    {
        return ERROR_SUCCESS;
    }

    try
    {
        switch (type)
        {
        case PBT_APMSUSPEND:
        {
            Notification notification{};
            notification.Kind = NotificationKind::Suspend;
            notification.Handled = std::make_shared<wil::unique_event>(wil::EventOptions::ManualReset);

            auto handled = notification.Handled;

            self->Enqueue(notification);

            // The system waits for this callback, so plugins get to act before it sleeps. The wait
            // is bounded so a slow plugin can't hold up the sleep.
            WaitForSingleObject(handled->get(), SuspendNotificationWaitMilliseconds);
            break;
        }

        case PBT_APMRESUMEAUTOMATIC:
        case PBT_APMRESUMESUSPEND:
        {
            Notification notification{};
            notification.Kind = NotificationKind::Resume;

            self->Enqueue(notification);
            break;
        }

        default:
            break;
        }
    }
    CATCH_LOG();

    return ERROR_SUCCESS;
}

_Use_decl_annotations_
void
CMidiPowerManager::Enqueue(
    Notification const& notification
)
{
    {
        auto lock = m_queueLock.lock_exclusive();
        m_queue.push_back(notification);
    }

    m_queueEvent.SetEvent();
}

_Use_decl_annotations_
DWORD WINAPI
CMidiPowerManager::DispatcherThread(
    LPVOID context
)
{
    auto self = static_cast<CMidiPowerManager*>(context);

    if (self != nullptr)
    {
        try
        {
            self->DispatcherLoop();
        }
        CATCH_LOG();

        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_INFO,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_INFO),
            TraceLoggingPointer(self, "this"),
            TraceLoggingWideString(L"Power event dispatcher stopped", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingBool(self->m_stopping.load(), "stopping")
        );
    }

    return 0;
}

void
CMidiPowerManager::DispatcherLoop()
{
    HANDLE waitHandles[] = { m_stopEvent.get(), m_queueEvent.get() };

    while (true)
    {
        DWORD timeout = CheckIntervalMilliseconds;

        if (m_settlePending)
        {
            auto const now = AwakeTime();
            auto const remaining = (m_settleDueAwakeTime > now) ? (m_settleDueAwakeTime - now) / 10000 : 0;

            timeout = static_cast<DWORD>((std::min)(static_cast<ULONGLONG>(timeout), remaining));
        }

        auto const waitResult = WaitForMultipleObjects(ARRAYSIZE(waitHandles), waitHandles, FALSE, timeout);

        if (waitResult == WAIT_OBJECT_0 || m_stopping)
        {
            break;
        }

        std::deque<Notification> notifications;

        {
            auto lock = m_queueLock.lock_exclusive();
            notifications.swap(m_queue);
        }

        for (auto const& notification : notifications)
        {
            if (m_stopping)
            {
                break;
            }

            if (notification.Kind == NotificationKind::Suspend)
            {
                HandleSuspend();
            }
            else
            {
                HandleResume(false);
            }

            if (notification.Handled && *notification.Handled)
            {
                notification.Handled->SetEvent();
            }
        }

        // Anything left over belongs to a shutdown, which releases it.
        if (m_stopping)
        {
            auto lock = m_queueLock.lock_exclusive();

            for (auto& notification : notifications)
            {
                m_queue.push_back(std::move(notification));
            }

            break;
        }

        CheckForUnnotifiedResume();

        if (m_settlePending && AwakeTime() >= m_settleDueAwakeTime)
        {
            m_settlePending = false;

            Dispatch(MidiSystemPowerEvent_ResumeSettled, m_lastResumeFlags, m_lastSleepDurationTicks, 0, ResumeWaitMilliseconds);
        }
    }
}

void
CMidiPowerManager::HandleSuspend()
{
    m_sequence++;
    m_suspended = true;
    m_settlePending = false;
    m_lastSleepTime = SleepTime();
    m_suspendAwakeTime = AwakeTime();

    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"System is suspending", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt64(m_sequence, "power event sequence")
    );

    Dispatch(MidiSystemPowerEvent_Suspending, MidiSystemPowerEventFlags_None, 0, SuspendDeadlineMilliseconds, SuspendDeadlineMilliseconds);
}

_Use_decl_annotations_
void
CMidiPowerManager::HandleResume(
    bool detected
)
{
    auto const sleepTime = SleepTime();
    auto const asleep = (sleepTime > m_lastSleepTime) ? (sleepTime - m_lastSleepTime) : 0;

    auto flags = detected ? MidiSystemPowerEventFlags_Detected : MidiSystemPowerEventFlags_None;

    if (!m_suspended)
    {
        if (asleep < MinimumUnnotifiedSleep)
        {
            // A second notification for a resume already handled, such as the one that follows
            // user input after an automatic resume.
            return;
        }

        m_sequence++;
        flags = static_cast<MidiSystemPowerEventFlags>(flags | MidiSystemPowerEventFlags_NoMatchingSuspend);
    }

    m_suspended = false;
    m_lastSleepTime = sleepTime;
    m_lastResumeFlags = flags;
    m_lastSleepDurationTicks = ToQpcTicks(asleep);

    TraceLoggingWrite(
        MidiSrvTelemetryProvider::Provider(),
        MIDI_TRACE_EVENT_INFO,
        TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
        TraceLoggingLevel(WINEVENT_LEVEL_INFO),
        TraceLoggingPointer(this, "this"),
        TraceLoggingWideString(L"System resumed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
        TraceLoggingUInt64(m_sequence, "power event sequence"),
        TraceLoggingUInt32(static_cast<uint32_t>(flags), "power event flags"),
        TraceLoggingUInt64(asleep / 10000, "milliseconds asleep")
    );

    Dispatch(MidiSystemPowerEvent_Resumed, flags, m_lastSleepDurationTicks, 0, ResumeWaitMilliseconds);

    m_settlePending = true;
    m_settleDueAwakeTime = AwakeTime() + SettleDelay;
}

void
CMidiPowerManager::CheckForUnnotifiedResume()
{
    auto const sleepTime = SleepTime();

    if (sleepTime != m_lastCheckedSleepTime)
    {
        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_VERBOSE,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Time asleep changed", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt64((sleepTime - m_lastCheckedSleepTime) / 10000, "milliseconds since last check"),
            TraceLoggingUInt64((sleepTime > m_lastSleepTime ? sleepTime - m_lastSleepTime : 0) / 10000, "milliseconds since last resume"),
            TraceLoggingBool(m_suspended, "suspended")
        );

        m_lastCheckedSleepTime = sleepTime;
    }

    if (sleepTime > m_lastSleepTime && sleepTime - m_lastSleepTime >= MinimumUnnotifiedSleep)
    {
        // A process can read a jump that later disappears while Modern Standby is ending, so
        // only a jump that is still there at the next check counts as a sleep.
        if (!m_unnotifiedSleepSeen)
        {
            m_unnotifiedSleepSeen = true;
            return;
        }

        m_unnotifiedSleepSeen = false;
        HandleResume(true);
    }
    else if (m_suspended && AwakeTime() - m_suspendAwakeTime >= SuspendWithoutSleepTimeout)
    {
        m_unnotifiedSleepSeen = false;

        // The sleep was canceled, or its resume notification never came.
        HandleResume(true);
    }
    else
    {
        m_unnotifiedSleepSeen = false;
    }
}

_Use_decl_annotations_
void
CMidiPowerManager::Dispatch(
    MidiSystemPowerEvent powerEvent,
    MidiSystemPowerEventFlags flags,
    UINT64 sleepDurationTicks,
    UINT32 deadlineMilliseconds,
    DWORD waitMilliseconds
)
{
    std::vector<Sink> sinks{};
    std::shared_ptr<CallBatch> batch{};

    try
    {
        sinks = CollectSinks();

        if (sinks.empty())
        {
            return;
        }

        batch = std::make_shared<CallBatch>();
    }
    catch (...)
    {
        LOG_CAUGHT_EXCEPTION();
        return;
    }

    batch->Remaining = static_cast<LONG>(sinks.size());

    for (auto const& sink : sinks)
    {
        std::unique_ptr<SinkCall> call{ new (std::nothrow) SinkCall{} };

        if (call == nullptr)
        {
            if (--batch->Remaining == 0)
            {
                batch->Done.SetEvent();
            }

            continue;
        }

        call->Sink = sink.PowerEventSink;
        call->Serial = sink.Serial;
        call->Batch = batch;
        call->Tracker = m_callTracker;
        call->PowerEvent = powerEvent;
        call->Flags = flags;
        call->Sequence = m_sequence;
        call->SleepDurationTicks = sleepDurationTicks;
        call->DeadlineMilliseconds = deadlineMilliseconds;

        {
            auto lock = m_callTracker->Lock.lock_exclusive();
            m_callTracker->Outstanding++;
            m_callTracker->Idle.ResetEvent();
        }

        if (TrySubmitThreadpoolCallback(&CMidiPowerManager::SinkCallback, call.get(), nullptr))
        {
            call.release();
        }
        else
        {
            LOG_LAST_ERROR();

            {
                auto lock = m_callTracker->Lock.lock_exclusive();

                if (--m_callTracker->Outstanding == 0)
                {
                    m_callTracker->Idle.SetEvent();
                }
            }

            if (--batch->Remaining == 0)
            {
                batch->Done.SetEvent();
            }
        }
    }

    if (WaitForSingleObject(batch->Done.get(), waitMilliseconds) != WAIT_OBJECT_0)
    {
        TraceLoggingWrite(
            MidiSrvTelemetryProvider::Provider(),
            MIDI_TRACE_EVENT_WARNING,
            TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
            TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
            TraceLoggingPointer(this, "this"),
            TraceLoggingWideString(L"Plugins are still handling a power event. Not waiting for them any longer.", MIDI_TRACE_EVENT_MESSAGE_FIELD),
            TraceLoggingUInt32(static_cast<uint32_t>(powerEvent), "power event"),
            TraceLoggingUInt64(m_sequence, "power event sequence"),
            TraceLoggingInt32(batch->Remaining.load(), "plugins still running")
        );
    }
}

_Use_decl_annotations_
VOID CALLBACK
CMidiPowerManager::SinkCallback(
    PTP_CALLBACK_INSTANCE /*instance*/,
    PVOID context
)
{
    std::unique_ptr<SinkCall> call{ static_cast<SinkCall*>(context) };

    if (call == nullptr)
    {
        return;
    }

    try
    {
        auto const coInitializeResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        auto coUninitialize = wil::scope_exit([coInitializeResult]()
            {
                if (SUCCEEDED(coInitializeResult))
                {
                    CoUninitialize();
                }
            });

        // One call at a time for each plugin, so a slow Suspending finishes before its Resumed.
        std::scoped_lock<std::mutex> serialLock(*call->Serial);

        auto const hr = call->Sink->OnSystemPowerEvent(
            call->PowerEvent,
            call->Flags,
            call->Sequence,
            call->SleepDurationTicks,
            call->DeadlineMilliseconds);

        if (FAILED(hr))
        {
            TraceLoggingWrite(
                MidiSrvTelemetryProvider::Provider(),
                MIDI_TRACE_EVENT_WARNING,
                TraceLoggingString(__FUNCTION__, MIDI_TRACE_EVENT_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingPointer(call->Sink.get(), "sink"),
                TraceLoggingWideString(L"Plugin failed to handle a power event", MIDI_TRACE_EVENT_MESSAGE_FIELD),
                TraceLoggingUInt32(static_cast<uint32_t>(call->PowerEvent), "power event"),
                TraceLoggingUInt64(call->Sequence, "power event sequence"),
                TraceLoggingHResult(hr, MIDI_TRACE_EVENT_HRESULT_FIELD)
            );
        }
    }
    CATCH_LOG();

    if (--call->Batch->Remaining == 0)
    {
        call->Batch->Done.SetEvent();
    }

    auto tracker = call->Tracker;

    // Release the plugin before the tracker reports idle, so shutdown never finds it still held.
    call.reset();

    auto lock = tracker->Lock.lock_exclusive();

    if (--tracker->Outstanding == 0)
    {
        tracker->Idle.SetEvent();
    }
}

std::vector<CMidiPowerManager::Sink>
CMidiPowerManager::CollectSinks()
{
    std::vector<wil::com_ptr_nothrow<IUnknown>> candidates{};

    if (m_deviceManager)
    {
        LOG_IF_FAILED(m_deviceManager->GetEndpointManagers(candidates));
    }

    if (m_clientManager)
    {
        LOG_IF_FAILED(m_clientManager->GetDataTransforms(candidates));
    }

    std::vector<Sink> sinks{};
    std::map<IUnknown*, std::shared_ptr<std::mutex>> serial{};

    for (auto const& candidate : candidates)
    {
        auto powerEventSink = candidate.try_query<IMidiSystemPowerEventSink>();

        if (!powerEventSink)
        {
            continue;
        }

        auto identity = candidate.try_query<IUnknown>();

        if (!identity)
        {
            continue;
        }

        auto existing = m_sinkSerial.find(identity.get());

        auto serialLock = (existing != m_sinkSerial.end()) ? existing->second : std::make_shared<std::mutex>();

        serial[identity.get()] = serialLock;
        sinks.push_back(Sink{ powerEventSink, serialLock });
    }

    // Plugins that are gone drop out here. A call still running keeps its own reference.
    m_sinkSerial.swap(serial);

    return sinks;
}

ULONGLONG
CMidiPowerManager::SleepTime() noexcept
{
    ULONGLONG unbiased{ 0 };
    QueryUnbiasedInterruptTime(&unbiased);

    ULONGLONG interruptTime{ 0 };
    QueryInterruptTime(&interruptTime);

    return (interruptTime > unbiased) ? (interruptTime - unbiased) : 0;
}

ULONGLONG
CMidiPowerManager::AwakeTime() noexcept
{
    ULONGLONG unbiased{ 0 };
    QueryUnbiasedInterruptTime(&unbiased);

    return unbiased;
}

_Use_decl_annotations_
UINT64
CMidiPowerManager::ToQpcTicks(
    ULONGLONG hundredNanoseconds
) const noexcept
{
    constexpr ULONGLONG HundredNanosecondsPerSecond{ 10000000ull };

    auto const frequency = static_cast<ULONGLONG>(m_qpcFrequency);

    return (hundredNanoseconds / HundredNanosecondsPerSecond) * frequency +
        ((hundredNanoseconds % HundredNanosecondsPerSecond) * frequency) / HundredNanosecondsPerSecond;
}
