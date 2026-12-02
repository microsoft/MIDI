// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "UsbDeviceTest.h"

#include <evntcons.h>
#include <tdh.h>
#include <tlhelp32.h>

#include <condition_variable>
#include <mutex>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "tdh.lib")

namespace miditroubleshooter::usbtest
{
    namespace
    {
        constexpr wchar_t SessionName[] = L"MidiTroubleshooterUsbDeviceTest";

        // Microsoft.Windows.Midi2.MidiXproc {159b4b38-c2b9-58bc-f3cc-dcd31ca44d21}. It writes the
        // "abandoning pump" error when a driver won't finish a request after the device is gone.
        constexpr GUID MidiXProcProvider{ 0x159b4b38, 0xc2b9, 0x58bc, { 0xf3, 0xcc, 0xdc, 0xd3, 0x1c, 0xa4, 0x4d, 0x21 } };

        // Microsoft.Windows.Midi2.MidiSrv, .KSTransport and .KSAggregateTransport
        constexpr GUID MidiServiceProvider{ 0xf42d2441, 0xaac3, 0x5216, { 0x01, 0x50, 0x3c, 0x0f, 0x50, 0x00, 0x6b, 0x64 } };
        constexpr GUID KsTransportProvider{ 0xa8d144fe, 0xbe0c, 0x5484, { 0x25, 0xa9, 0x51, 0x2d, 0x2f, 0x64, 0x45, 0xd5 } };
        constexpr GUID KsAggregateTransportProvider{ 0x07e90998, 0xc326, 0x56f8, { 0xe9, 0x9b, 0x20, 0xaf, 0xb1, 0x2e, 0x1b, 0x4f } };

        // The service's message field, from MIDI_TRACE_EVENT_MESSAGE_FIELD
        constexpr wchar_t MessageField[] = L"Message";

        std::wstring ReadMessage(_In_ PEVENT_RECORD record) noexcept
        {
            try
            {
                PROPERTY_DATA_DESCRIPTOR descriptor{};
                descriptor.PropertyName = reinterpret_cast<ULONGLONG>(MessageField);
                descriptor.ArrayIndex = ULONG_MAX;

                ULONG size{ 0 };

                if (::TdhGetPropertySize(record, 0, nullptr, 1, &descriptor, &size) != ERROR_SUCCESS || size == 0 || size > 4096)
                {
                    return {};
                }

                std::vector<BYTE> value(size);

                if (::TdhGetProperty(record, 0, nullptr, 1, &descriptor, size, value.data()) != ERROR_SUCCESS)
                {
                    return {};
                }

                std::wstring_view text{ reinterpret_cast<wchar_t const*>(value.data()), value.size() / sizeof(wchar_t) };

                return std::wstring{ text.substr(0, text.find(L'\0')) };
            }
            catch (...)
            {
                return {};
            }
        }

        std::vector<BYTE> MakeProperties()
        {
            auto const nameBytes = (wcslen(SessionName) + 1) * sizeof(wchar_t);

            std::vector<BYTE> buffer(sizeof(EVENT_TRACE_PROPERTIES) + nameBytes);

            auto* const properties = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(buffer.data());
            properties->Wnode.BufferSize = static_cast<ULONG>(buffer.size());
            properties->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
            properties->Wnode.ClientContext = 1;
            properties->LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
            properties->BufferSize = 64;
            properties->FlushTimer = 1;
            properties->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);

            return buffer;
        }
    }

    ServiceEventWatcher::~ServiceEventWatcher()
    {
        Stop();
    }

    bool ServiceEventWatcher::Start() noexcept
    {
        try
        {
            std::scoped_lock lock{ m_lock };

            if (m_closed)
            {
                return false;
            }

            if (m_session != 0)
            {
                return true;
            }

            m_errors = 0;
            m_abandoned = 0;

            // a session left behind by a copy of this app that didn't get to stop it
            auto stale = MakeProperties();
            ::ControlTraceW(0, SessionName, reinterpret_cast<EVENT_TRACE_PROPERTIES*>(stale.data()), EVENT_TRACE_CONTROL_STOP);

            m_properties = MakeProperties();

            TRACEHANDLE session{ 0 };

            if (::StartTraceW(&session, SessionName, reinterpret_cast<EVENT_TRACE_PROPERTIES*>(m_properties.data())) != ERROR_SUCCESS)
            {
                return false;
            }

            m_session = session;

            for (auto const* const provider : { &MidiXProcProvider, &MidiServiceProvider, &KsTransportProvider, &KsAggregateTransportProvider })
            {
                ::EnableTraceEx2(m_session, provider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_ERROR, 0, 0, 0, nullptr);
            }

            EVENT_TRACE_LOGFILEW logFile{};
            logFile.LoggerName = const_cast<LPWSTR>(SessionName);
            logFile.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
            logFile.EventRecordCallback = &ServiceEventWatcher::OnEvent;
            logFile.Context = this;

            m_consumer = ::OpenTraceW(&logFile);

            if (m_consumer == INVALID_PROCESSTRACE_HANDLE)
            {
                StopLocked();
                return false;
            }

            auto const consumer = m_consumer;

            m_thread = std::thread([consumer]() noexcept
                {
                    auto handle = consumer;
                    ::ProcessTrace(&handle, 1, nullptr, nullptr);
                });

            return true;
        }
        catch (...)
        {
            // the lock was released on the way out
            Stop();
            return false;
        }
    }

    void ServiceEventWatcher::Stop() noexcept
    {
        try
        {
            std::scoped_lock lock{ m_lock };
            StopLocked();
        }
        catch (...)
        {
        }
    }

    void ServiceEventWatcher::Close() noexcept
    {
        try
        {
            std::scoped_lock lock{ m_lock };
            m_closed = true;
            StopLocked();
        }
        catch (...)
        {
        }
    }

    void ServiceEventWatcher::StopLocked() noexcept
    {
        try
        {
            if (m_session != 0)
            {
                // stopping the session flushes its buffers to the consumer, which then returns
                ::ControlTraceW(m_session, nullptr, reinterpret_cast<EVENT_TRACE_PROPERTIES*>(m_properties.data()), EVENT_TRACE_CONTROL_STOP);
                m_session = 0;
            }

            if (m_consumer != INVALID_PROCESSTRACE_HANDLE)
            {
                ::CloseTrace(m_consumer);
                m_consumer = INVALID_PROCESSTRACE_HANDLE;
            }

            if (m_thread.joinable())
            {
                m_thread.join();
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void WINAPI ServiceEventWatcher::OnEvent(PEVENT_RECORD record)
    {
        try
        {
            if (record == nullptr || record->UserContext == nullptr)
            {
                return;
            }

            auto* const self = static_cast<ServiceEventWatcher*>(record->UserContext);
            auto const level = record->EventHeader.EventDescriptor.Level;

            if (level == 0 || level > TRACE_LEVEL_ERROR)
            {
                return;
            }

            self->m_errors++;

            if (IsEqualGUID(record->EventHeader.ProviderId, MidiXProcProvider))
            {
                auto const message = ReadMessage(record);

                if (message.find(L"abandon") != std::wstring::npos)
                {
                    self->m_abandoned++;
                }
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    uint32_t ProcessThreadCount(uint32_t const processId) noexcept
    {
        if (processId == 0)
        {
            return 0;
        }

        wil::unique_handle snapshot{ ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0) };

        if (!snapshot || snapshot.get() == INVALID_HANDLE_VALUE)
        {
            return 0;
        }

        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);

        uint32_t count{ 0 };

        for (auto more = ::Thread32First(snapshot.get(), &entry); more; more = ::Thread32Next(snapshot.get(), &entry))
        {
            if (entry.th32OwnerProcessID == processId)
            {
                count++;
            }
        }

        return count;
    }

    _Use_decl_annotations_
    bool RunWithTimeLimit(std::function<void()> work, std::chrono::milliseconds const limit) noexcept
    {
        try
        {
            struct State
            {
                std::mutex Lock{};
                std::condition_variable Finished{};
                bool Done{ false };
            };

            auto const state = std::make_shared<State>();

            std::thread worker([state, work = std::move(work)]() noexcept
                {
                    try
                    {
                        // a thread of its own, so the apartment is this thread's to choose
                        winrt::init_apartment(winrt::apartment_type::multi_threaded);
                        work();
                    }
                    catch (...)
                    {
                    }

                    {
                        std::scoped_lock lock{ state->Lock };
                        state->Done = true;
                    }

                    state->Finished.notify_all();
                });

            bool finished{ false };

            {
                std::unique_lock lock{ state->Lock };
                finished = state->Finished.wait_for(lock, limit, [&state]() { return state->Done; });
            }

            if (finished)
            {
                worker.join();
            }
            else
            {
                // stuck in the driver: nothing can bring it back
                worker.detach();
            }

            return finished;
        }
        catch (...)
        {
            return false;
        }
    }
}
