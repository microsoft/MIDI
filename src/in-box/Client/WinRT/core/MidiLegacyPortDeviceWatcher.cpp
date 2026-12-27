// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiLegacyPortDeviceWatcher.h"
#include "Enumeration.Legacy.MidiLegacyPortDeviceWatcher.g.cpp"

#include "MidiLegacyPortDeviceInformationAddedEventArgs.h"
#include "MidiLegacyPortDeviceInformationUpdatedEventArgs.h"
#include "MidiLegacyPortDeviceInformationRemovedEventArgs.h"

#include "MidiLegacyPortDeviceInformation.h"
#include "Feature_Servicing_MIDI2DeviceWatcherSafeStop.h"


namespace winrt::Windows::Devices::Midi2::Enumeration::Legacy::implementation
{

    legacy::MidiLegacyPortDeviceWatcher MidiLegacyPortDeviceWatcher::Create() noexcept
    {
        try
        {
            auto watcher = winrt::make_self<MidiLegacyPortDeviceWatcher>();
            if (watcher == nullptr) return nullptr;

            auto baseWatcher = enumeration::DeviceInformation::CreateWatcher(
                MidiLegacyPortDeviceInformation::InternalGetSelectorForSourceAndDestinationPorts(),
                MidiLegacyPortDeviceInformation::GetAdditionalPropertiesList(),
                enumeration::DeviceInformationKind::DeviceInterface);

            if (baseWatcher == nullptr) return nullptr;

            watcher->InternalInitialize(baseWatcher);

            return *watcher;
        }
        catch (winrt::hresult_error const& ex)
        {
            LOG_IF_FAILED(ex.code());   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception creating MidiLegacyPortDeviceWatcher.", MIDI_SDK_TRACE_MESSAGE_FIELD),
                TraceLoggingHResult(ex.code(), MIDI_SDK_TRACE_HRESULT_FIELD),
                TraceLoggingWideString(ex.message().c_str(), MIDI_SDK_TRACE_ERROR_FIELD)
            );

            return nullptr;
        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception creating MidiLegacyPortDeviceWatcher.", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );

            return nullptr;
        }
    }


    _Use_decl_annotations_
    legacy::MidiLegacyPortDeviceWatcher MidiLegacyPortDeviceWatcher::CreateForFlow(
        midi2enum::Midi1PortFlow const flow) noexcept
    {
        try
        {
            winrt::hstring selector{};

            if (flow == midi2enum::Midi1PortFlow::MidiMessageSource)
            {
                selector = MidiLegacyPortDeviceInformation::InternalGetSelectorForSourcePorts();
            }
            else
            {
                selector = MidiLegacyPortDeviceInformation::InternalGetSelectorForDestinationPorts();
            }

            auto watcher = winrt::make_self<MidiLegacyPortDeviceWatcher>();
            if (watcher == nullptr) return nullptr;

            auto baseWatcher = enumeration::DeviceInformation::CreateWatcher(
                selector,
                MidiLegacyPortDeviceInformation::GetAdditionalPropertiesList(),
                enumeration::DeviceInformationKind::DeviceInterface);
            if (baseWatcher == nullptr) return nullptr;

            watcher->InternalInitialize(baseWatcher);

            return *watcher;
        }
        catch (winrt::hresult_error const& ex)
        {
            LOG_IF_FAILED(ex.code());   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception creating directional MidiLegacyPortDeviceWatcher.", MIDI_SDK_TRACE_MESSAGE_FIELD),
                TraceLoggingHResult(ex.code(), MIDI_SDK_TRACE_HRESULT_FIELD),
                TraceLoggingWideString(ex.message().c_str(), MIDI_SDK_TRACE_ERROR_FIELD)
            );

            return nullptr;
        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingWideString(MIDI_SDK_STATIC_THIS_PLACEHOLDER_FIELD_VALUE, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception creating directional MidiLegacyPortDeviceWatcher.", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );

            return nullptr;
        }
    }


    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::OnDeviceAdded(
        enumeration::DeviceWatcher const& source,
        enumeration::DeviceInformation const& args) noexcept
    {
        UNREFERENCED_PARAMETER(source);

        try
        {
            auto legacyPortDeviceInformation = winrt::make_self<MidiLegacyPortDeviceInformation>();
            if (legacyPortDeviceInformation == nullptr)
            {
                LOG_HR_IF_NULL(E_OUTOFMEMORY, legacyPortDeviceInformation);
                TraceLoggingWrite(
                    Midi2SdkTelemetryProvider::Provider(),
                    MIDI_SDK_TRACE_EVENT_ERROR,
                    TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                    TraceLoggingWideString(L"Unable to allocate new MidiLegacyPortDeviceInformation", MIDI_SDK_TRACE_MESSAGE_FIELD)
                );

                return;
            }

            legacyPortDeviceInformation->InternalInitialize(args.Name(), args.Id(), args.Properties());

            auto mapKey = internal::NormalizeEndpointInterfaceIdHStringCopy(legacyPortDeviceInformation->PortDeviceId());

            winrt::com_ptr<MidiLegacyPortDeviceInformationAddedEventArgs> newArgs{ nullptr };

            {
                std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

                if (!m_enumeratedPorts.HasKey(mapKey))
                {
                    m_enumeratedPorts.Insert(mapKey, *legacyPortDeviceInformation);

                    newArgs = winrt::make_self<MidiLegacyPortDeviceInformationAddedEventArgs>();
                    newArgs->InternalInitialize(*legacyPortDeviceInformation);

                    if (newArgs->AddedDevice().Flow() == Midi1PortFlow::MidiMessageSource)
                    {
                        m_countSourcePorts++;
                    }
                    else
                    {
                        m_countDestinationPorts++;
                    }
                }
                else
                {
                    // duplicate key. This should never happen, but just in case ...

                    LOG_IF_FAILED(E_UNEXPECTED);   // this also generates a fallback error with file and line number info

                    TraceLoggingWrite(
                        Midi2SdkTelemetryProvider::Provider(),
                        MIDI_SDK_TRACE_EVENT_ERROR,
                        TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                        TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                        TraceLoggingWideString(L"Duplicate port id. This is unexpected", MIDI_SDK_TRACE_MESSAGE_FIELD)
                    );

                }
            }

            // Raised with no lock held: every GetEnumeratedPorts* accessor takes
            // m_enumeratedPortsLock, and std::mutex is not recursive, so an application handler
            // that asks this watcher for the port list would otherwise deadlock its own thread.
            if (newArgs != nullptr && m_deviceAddedEvent)
            {
                m_deviceAddedEvent(*this, *newArgs);
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            LOG_IF_FAILED(ex.code());   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception in Added event, likely thrown by the application using this API", MIDI_SDK_TRACE_MESSAGE_FIELD),
                TraceLoggingHResult(ex.code(), MIDI_SDK_TRACE_HRESULT_FIELD),
                TraceLoggingWideString(ex.message().c_str(), MIDI_SDK_TRACE_ERROR_FIELD)
            );
        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception in Added event, likely thrown by the application using this API", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );
        }

    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::OnDeviceUpdated(
        enumeration::DeviceWatcher const& source,
        enumeration::DeviceInformationUpdate const& args) noexcept
    {
        UNREFERENCED_PARAMETER(source);

        try
        {
            auto mapKey = internal::NormalizeEndpointInterfaceIdHStringCopy(args.Id());

            winrt::com_ptr<MidiLegacyPortDeviceInformationUpdatedEventArgs> newArgs{ nullptr };

            {
                std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

                if (m_enumeratedPorts.HasKey(mapKey))
                {
                    auto port = winrt::get_self<MidiLegacyPortDeviceInformation>(m_enumeratedPorts.Lookup(mapKey));

                    if (!port)
                    {
                        // this is unexpected

                        LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

                        TraceLoggingWrite(
                            Midi2SdkTelemetryProvider::Provider(),
                            MIDI_SDK_TRACE_EVENT_ERROR,
                            TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                            TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                            TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                            TraceLoggingWideString(L"Received an update for a MIDI 1 port that is no longer in our list", MIDI_SDK_TRACE_MESSAGE_FIELD)
                        );

                        return;
                    }

                    // Update the port properties based on what changed
                    port->InternalUpdateFromDeviceInformationUpdate(args);

                    // build the args if the app has subscribed to the event
                    if (m_deviceUpdatedEvent)
                    {
                        newArgs = winrt::make_self<MidiLegacyPortDeviceInformationUpdatedEventArgs>();

                        bool updatedName{ false };
                        bool updatedPortNumber{ false };

                        if (args.Properties().HasKey(L"System.Devices.FriendlyName"))
                        {
                            updatedName = true;
                        }

                        if (args.Properties().HasKey(STRING_PKEY_MIDI_ServiceAssignedPortNumber))
                        {
                            updatedPortNumber = true;
                        }

                        newArgs->InternalInitialize(
                            *port,
                            args,
                            updatedName,
                            updatedPortNumber
                        );
                    }
                }
            }

            // raised with no lock held. See the note in OnDeviceAdded
            if (newArgs != nullptr && m_deviceUpdatedEvent)
            {
                m_deviceUpdatedEvent(*this, *newArgs);
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            LOG_IF_FAILED(ex.code());   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"exception in Updated event, likely thrown by the application using this API", MIDI_SDK_TRACE_MESSAGE_FIELD),
                TraceLoggingHResult(ex.code(), MIDI_SDK_TRACE_HRESULT_FIELD),
                TraceLoggingWideString(ex.message().c_str(), MIDI_SDK_TRACE_ERROR_FIELD)
            );
        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"exception in Updated event, likely thrown by the application using this API", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );
        }
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::OnDeviceRemoved(
        enumeration::DeviceWatcher const& source,
        enumeration::DeviceInformationUpdate const& args) noexcept
    {
        UNREFERENCED_PARAMETER(source);

        try
        {
            auto mapKey = internal::NormalizeEndpointInterfaceIdHStringCopy(args.Id());

            winrt::com_ptr<MidiLegacyPortDeviceInformationRemovedEventArgs> newArgs{ nullptr };

            {
                std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

                if (m_enumeratedPorts.HasKey(mapKey))
                {
                    auto port = m_enumeratedPorts.Lookup(mapKey);

                    if (port != nullptr)
                    {
                        if (port.Flow() == Midi1PortFlow::MidiMessageSource)
                        {
                            if (m_countSourcePorts > 0) m_countSourcePorts--;
                        }
                        else
                        {
                            if (m_countDestinationPorts > 0) m_countDestinationPorts--;
                        }

                        m_enumeratedPorts.Remove(mapKey);

                        if (m_deviceRemovedEvent)
                        {
                            newArgs = winrt::make_self<MidiLegacyPortDeviceInformationRemovedEventArgs>();
                            newArgs->InternalInitialize(port);
                        }
                    }
                }
                else
                {
                    LOG_IF_FAILED(E_NOTFOUND);   // this also generates a fallback error with file and line number info

                    TraceLoggingWrite(
                        Midi2SdkTelemetryProvider::Provider(),
                        MIDI_SDK_TRACE_EVENT_ERROR,
                        TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                        TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                        TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                        TraceLoggingWideString(L"Unexpected. Port removed event, but port was not in map", MIDI_SDK_TRACE_MESSAGE_FIELD),
                        TraceLoggingWideString(mapKey.c_str(), "port id")
                    );
                }
            }

            // raised with no lock held. See the note in OnDeviceAdded
            if (newArgs != nullptr && m_deviceRemovedEvent)
            {
                m_deviceRemovedEvent(*this, *newArgs);
            }
        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"exception in Removed event, likely thrown by the application using this API", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );

        }
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::OnEnumerationCompleted(
        enumeration::DeviceWatcher const& source,
        foundation::IInspectable const& args) noexcept
    {

        UNREFERENCED_PARAMETER(source);

        try
        {
            if (m_enumerationCompletedEvent) m_enumerationCompletedEvent(*this, args);
        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception in Enumeration Completed event, likely thrown by the application using this API.", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );
        }
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::OnStopped(
        enumeration::DeviceWatcher const& source,
        foundation::IInspectable const& args) noexcept
    {
        UNREFERENCED_PARAMETER(source);

        try
        {
            if (m_stoppedEvent) m_stoppedEvent(*this, args);
        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"Exception in Enumeration Stopped event, likely thrown by the application using this API.", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );
        }
    }


    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::InternalInitialize(
        enumeration::DeviceWatcher const& baseWatcher) noexcept
    {
        m_watcher = baseWatcher;

        if (m_watcher != nullptr)
        {
            m_deviceAddedEventRevokeToken = m_watcher.Added({ this, &MidiLegacyPortDeviceWatcher::OnDeviceAdded });
            m_deviceUpdatedEventRevokeToken = m_watcher.Updated({ this, &MidiLegacyPortDeviceWatcher::OnDeviceUpdated });
            m_deviceRemovedEventRevokeToken = m_watcher.Removed({ this, &MidiLegacyPortDeviceWatcher::OnDeviceRemoved });
            m_enumerationCompletedEventRevokeToken = m_watcher.EnumerationCompleted({ this, &MidiLegacyPortDeviceWatcher::OnEnumerationCompleted });
            m_stoppedEventRevokeToken = m_watcher.Stopped({ this, &MidiLegacyPortDeviceWatcher::OnStopped });
        }

    }



    _Use_decl_annotations_
    winrt::event_token MidiLegacyPortDeviceWatcher::Added(
            foundation::TypedEventHandler<legacy::MidiLegacyPortDeviceWatcher, legacy::MidiLegacyPortDeviceInformationAddedEventArgs> const& handler)
    {
        return m_deviceAddedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::Added(winrt::event_token const& token) noexcept
    {
        if (m_deviceAddedEvent) m_deviceAddedEvent.remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiLegacyPortDeviceWatcher::Removed(
            foundation::TypedEventHandler<legacy::MidiLegacyPortDeviceWatcher, legacy::MidiLegacyPortDeviceInformationRemovedEventArgs> const& handler)
    {
        return m_deviceRemovedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::Removed(winrt::event_token const& token) noexcept
    {
        if (m_deviceRemovedEvent) m_deviceRemovedEvent.remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiLegacyPortDeviceWatcher::Updated(
        foundation::TypedEventHandler<legacy::MidiLegacyPortDeviceWatcher, legacy::MidiLegacyPortDeviceInformationUpdatedEventArgs> const& handler)
    {
        return m_deviceUpdatedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::Updated(winrt::event_token const& token) noexcept
    {
        if (m_deviceUpdatedEvent) m_deviceUpdatedEvent.remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiLegacyPortDeviceWatcher::EnumerationCompleted(
        foundation::TypedEventHandler<legacy::MidiLegacyPortDeviceWatcher, foundation::IInspectable> const& handler)
    {
        return m_enumerationCompletedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::EnumerationCompleted(winrt::event_token const& token) noexcept
    {
        if (m_enumerationCompletedEvent) m_enumerationCompletedEvent.remove(token);
    }

    _Use_decl_annotations_
    winrt::event_token MidiLegacyPortDeviceWatcher::Stopped(
        foundation::TypedEventHandler<legacy::MidiLegacyPortDeviceWatcher, foundation::IInspectable> const& handler)
    {
        return m_stoppedEvent.add(handler);
    }

    _Use_decl_annotations_
    void MidiLegacyPortDeviceWatcher::Stopped(_In_ winrt::event_token const& token) noexcept
    {
        if (m_stoppedEvent) m_stoppedEvent.remove(token);
    }



    void MidiLegacyPortDeviceWatcher::Start() noexcept
    {
        try
        {
            if (Feature_Servicing_MIDI2DeviceWatcherSafeStop::IsEnabled())
            {
                // Only one start can clear the cache, without holding its lock across the WinRT call.
                if (!m_watcher || m_startInProgress.test_and_set()) return;
                auto const resetStart = wil::scope_exit([this] { m_startInProgress.clear(); });

                auto const status = m_watcher.Status();
                if (status != enumeration::DeviceWatcherStatus::Created &&
                    status != enumeration::DeviceWatcherStatus::Stopped &&
                    status != enumeration::DeviceWatcherStatus::Aborted)
                {
                    return;
                }

                {
                    std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);
                    m_enumeratedPorts.Clear();
                }
                m_watcher.Start();
            }
            else
            {
                {
                    std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);
                    m_enumeratedPorts.Clear();
                }

                if (m_watcher)
                {
                    m_watcher.Start();
                }
            }
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error starting legacy port device watcher.");
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception starting legacy port device watcher.");
        }
    }

    void MidiLegacyPortDeviceWatcher::Stop() noexcept
    {
        if (Feature_Servicing_MIDI2DeviceWatcherSafeStop::IsEnabled())
        {
            try
            {
                if (m_watcher)
                {
                    auto const status = m_watcher.Status();
                    if (status == enumeration::DeviceWatcherStatus::Started ||
                        status == enumeration::DeviceWatcherStatus::EnumerationCompleted)
                    {
                        m_watcher.Stop();
                    }
                }
            }
            catch (winrt::hresult_error const& ex)
            {
                MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error stopping legacy port device watcher.");
            }
            catch (...)
            {
                MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception stopping legacy port device watcher.");
            }
        }
        else
        {
            if (m_watcher)
            {
                m_watcher.Stop();
            }
        }
    }

    MidiLegacyPortDeviceWatcher::~MidiLegacyPortDeviceWatcher()
    {
        try
        {
            if (m_watcher)
            {
                // unwire events

                m_watcher.Added(m_deviceAddedEventRevokeToken);
                m_watcher.Updated(m_deviceUpdatedEventRevokeToken);
                m_watcher.Removed(m_deviceRemovedEventRevokeToken);
                m_watcher.EnumerationCompleted(m_enumerationCompletedEventRevokeToken);
                m_watcher.Stopped(m_stoppedEventRevokeToken);
            }

            m_enumeratedPorts.Clear();
        }
        catch (winrt::hresult_error const& ex)
        {
            LOG_IF_FAILED(ex.code());   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"HRESULT exception unwiring event handlers", MIDI_SDK_TRACE_MESSAGE_FIELD),
                TraceLoggingHResult(ex.code(), MIDI_SDK_TRACE_HRESULT_FIELD),
                TraceLoggingWideString(ex.message().c_str(), MIDI_SDK_TRACE_ERROR_FIELD)
            );

        }
        catch (...)
        {
            LOG_IF_FAILED(E_FAIL);   // this also generates a fallback error with file and line number info

            TraceLoggingWrite(
                Midi2SdkTelemetryProvider::Provider(),
                MIDI_SDK_TRACE_EVENT_ERROR,
                TraceLoggingString(__FUNCTION__, MIDI_SDK_TRACE_LOCATION_FIELD),
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingPointer(this, MIDI_SDK_TRACE_THIS_FIELD),
                TraceLoggingWideString(L"exception unwiring event handlers", MIDI_SDK_TRACE_MESSAGE_FIELD)
            );
        }
    }


    _Use_decl_annotations_
    legacy::MidiLegacyPortDeviceInformation MidiLegacyPortDeviceWatcher::GetEnumeratedPortForNumber(
        uint32_t const portNumber, 
        midi2enum::Midi1PortFlow const flow) const noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.Flow() == flow && port.Number() == portNumber)
                {
                    return port;
                }
            }

            return nullptr;
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated port for number.");
            return nullptr;
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated port for number.");
            return nullptr;
        }
    }

    
    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForFlow(
        midi2enum::Midi1PortFlow const flow) const noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.Flow() == flow)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for flow.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for flow.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }



    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForParent(
        winrt::hstring const& parentDeviceInstanceId) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdHStringCopy(parentDeviceInstanceId);

        try
        {
            std::lock_guard guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.ParentDeviceInstanceId() == cleanParentDeviceInstanceId)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for parent.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for parent.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }

    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForParent(
        winrt::hstring const& parentDeviceInstanceId, 
        midi2enum::Midi1PortFlow const flow) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanParentDeviceInstanceId = internal::NormalizeDeviceInstanceIdHStringCopy(parentDeviceInstanceId);

        try
        {
            std::lock_guard guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.Flow() == flow && port.ParentDeviceInstanceId() == cleanParentDeviceInstanceId)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for parent.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for parent.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }

    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForAssociatedEndpoint(
        winrt::hstring const& endpointDeviceId) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanEndpointDeviceId = internal::NormalizeEndpointInterfaceIdHStringCopy(endpointDeviceId);

        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.AssociatedEndpointDeviceId() == cleanEndpointDeviceId)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for associated endpoint.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for associated endpoint.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }
    
    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForAssociatedEndpoint(
        winrt::hstring const& endpointDeviceId, 
        midi2enum::Midi1PortFlow const flow) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanEndpointDeviceId = internal::NormalizeEndpointInterfaceIdHStringCopy(endpointDeviceId);

        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.Flow() == flow && port.AssociatedEndpointDeviceId() == cleanEndpointDeviceId)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for associated endpoint.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for associated endpoint.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }


    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForAssociatedEndpointAndGroup(
        winrt::hstring const& endpointDeviceId,
        midi2::MidiGroup group) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanEndpointDeviceId = internal::NormalizeEndpointInterfaceIdHStringCopy(endpointDeviceId);

        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.AssociatedEndpointDeviceId() == cleanEndpointDeviceId && port.Group().Index() == group.Index())
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for associated endpoint and group.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for associated endpoint and group.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }

    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForAssociatedEndpointAndGroup(
        winrt::hstring const& endpointDeviceId,
        midi2::MidiGroup group,
        midi2enum::Midi1PortFlow const flow) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanEndpointDeviceId = internal::NormalizeEndpointInterfaceIdHStringCopy(endpointDeviceId);

        try
        {
            std::lock_guard guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.Flow() == flow && port.AssociatedEndpointDeviceId() == cleanEndpointDeviceId && port.Group().Index() == group.Index())
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for associated endpoint and group.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for associated endpoint and group.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }




    
    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForName(
        winrt::hstring const& portName) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanPortName = internal::ToLowerTrimmedHStringCopy(portName);

        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (internal::ToLowerHStringCopy(port.Name()) == cleanPortName)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for name.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for name.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }
    
    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForName(
        winrt::hstring const& portName, 
        midi2enum::Midi1PortFlow const flow) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanPortName = internal::ToLowerTrimmedHStringCopy(portName);

        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.Flow() == flow && internal::ToLowerHStringCopy(port.Name()) == cleanPortName)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for name.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for name.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }
    
    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForDriverDeviceInterfaceId(
        winrt::hstring const& driverDeviceInterfaceId) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanDriverDeviceInterfaceId = internal::NormalizeEndpointInterfaceIdHStringCopy(driverDeviceInterfaceId);

        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.DriverDeviceInterfaceId() == cleanDriverDeviceInterfaceId)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for driver device interface id.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for driver device interface id.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }
    
    _Use_decl_annotations_
    collections::IVectorView<legacy::MidiLegacyPortDeviceInformation> MidiLegacyPortDeviceWatcher::GetEnumeratedPortsForDriverDeviceInterfaceId(
        winrt::hstring const& driverDeviceInterfaceId, 
        midi2enum::Midi1PortFlow const flow) const noexcept
    {
        auto results = winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>();

        auto cleanDriverDeviceInterfaceId = internal::NormalizeEndpointInterfaceIdHStringCopy(driverDeviceInterfaceId);

        try
        {
            std::lock_guard<std::mutex> guard(m_enumeratedPortsLock);

            for (auto const& [key, port] : m_enumeratedPorts)
            {
                if (port.Flow() == flow && port.DriverDeviceInterfaceId() == cleanDriverDeviceInterfaceId)
                {
                    results.Append(port);
                }
            }

            return results.GetView();
        }
        catch (winrt::hresult_error const& ex)
        {
            MIDI_SDK_LOG_HRESULT_EXCEPTION(this, ex, L"hresult error getting enumerated ports for driver device interface id.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
        catch (...)
        {
            MIDI_SDK_LOG_GENERAL_EXCEPTION(this, L"General exception getting enumerated ports for driver device interface id.");
            return winrt::single_threaded_vector<legacy::MidiLegacyPortDeviceInformation>().GetView();
        }
    }



}
