// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include "MidiCiAppPresence.h"
#include "MidiCiProgramListQuery.h"

#include <MidiDefs.h>

using namespace winrt::Windows::Devices::Midi2;
using namespace winrt::Windows::Devices::Midi2::CapabilityInquiry;
using namespace winrt::Windows::Devices::Midi2::Enumeration;

// Every entry point catches everything: an exception must never leave a MIDI callback.
#define MIDI_CI_CATCH_AND_REPORT(messageText)                                                    \
    catch (winrt::hresult_error const& ex)                                                       \
    {                                                                                            \
        ReportMidiCiError((messageText), ex.code());                                             \
    }                                                                                            \
    catch (...)                                                                                  \
    {                                                                                            \
        ReportMidiCiError((messageText), E_FAIL);                                                \
    }

namespace midiapp
{
    namespace
    {
        // What this app says it is, to anything that asks and to anything it asks. Model numbers
        // are registered in MidiDefs.h so no two Microsoft endpoints claim the same one.
        MidiDeclaredDeviceIdentity AppIdentity(uint16_t const modelNumber) noexcept
        {
            try
            {
                return MidiDeclaredDeviceIdentity{
                    MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1,
                    MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2,
                    MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3,
                    static_cast<uint8_t>(MIDI_DEVICE_FAMILY_WINDOWS_11 & 0x7F),
                    static_cast<uint8_t>((MIDI_DEVICE_FAMILY_WINDOWS_11 >> 7) & 0x7F),
                    static_cast<uint8_t>(modelNumber & 0x7F),
                    static_cast<uint8_t>((modelNumber >> 7) & 0x7F),
                    1, 0, 0, 0 };
            }
            catch (...)
            {
                return nullptr;
            }
        }
    }

    _Use_decl_annotations_
    void MidiCiPresence::Open(
        MidiEndpointConnection const& connection,
        uint8_t group,
        ResponderAppearedHandler responderAppeared) noexcept
    {
        try
        {
            if (connection == nullptr)
            {
                Close();
                return;
            }

            // Reconnecting to the same endpoint reaches here more than once, and drawing a new
            // identifier each time would make this app look like a different device each time.
            {
                std::lock_guard<std::mutex> guard(m_lock);

                if (m_session != nullptr && m_connection == connection)
                {
                    m_session.Group(MidiGroup(group));
                    m_responderAppeared = responderAppeared;
                    return;
                }
            }

            Close();

            auto session = MidiCapabilityInquirySession::Create(connection);

            if (session == nullptr)
            {
                return;
            }

            session.Group(MidiGroup(group));
            session.Identity(AppIdentity(m_modelNumber));

            // This app asks questions but answers none of them, and now that a session can say so
            // it should. Declaring property exchange would invite requests it cannot serve.
            session.SupportedCategories(MidiCapabilityInquiryCategories::None);

            {
                std::lock_guard<std::mutex> guard(m_lock);

                m_connection = connection;
                m_session = session;
                m_responderAppeared = responderAppeared;
                m_knownResponders.clear();
            }

            AnswerDiscovery();
            WatchForNewResponders();
        }
        MIDI_CI_CATCH_AND_REPORT(L"Unable to start answering capability inquiry.")
    }

    void MidiCiPresence::Close() noexcept
    {
        try
        {
            MidiCapabilityInquirySession session{ nullptr };
            winrt::event_token discoveryToken{};
            winrt::event_token responderToken{};

            {
                std::lock_guard<std::mutex> guard(m_lock);

                session = m_session;
                discoveryToken = m_discoveryToken;
                responderToken = m_responderFoundToken;

                m_session = nullptr;
                m_connection = nullptr;
                m_discoveryToken = {};
                m_responderFoundToken = {};
                m_responderAppeared = nullptr;
                m_knownResponders.clear();
            }

            if (session != nullptr)
            {
                if (discoveryToken.value != 0)
                {
                    session.MessageReceived(discoveryToken);
                }

                if (responderToken.value != 0)
                {
                    session.MessageReceived(responderToken);
                }

                // Withdraws the identifier, which is what tells everything else this app has gone.
                session.Close();
            }
        }
        MIDI_CI_CATCH_AND_REPORT(L"Unable to stop answering capability inquiry.")
    }

    MidiCapabilityInquirySession MidiCiPresence::Session() const noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);
            return m_session;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    MidiEndpointConnection MidiCiPresence::Connection() const noexcept
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);
            return m_session == nullptr ? nullptr : m_connection;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    _Use_decl_annotations_
    void MidiCiPresence::Group(uint8_t group) noexcept
    {
        try
        {
            auto const session = Session();

            if (session != nullptr)
            {
                session.Group(MidiGroup(group));
            }
        }
        MIDI_CI_CATCH_AND_REPORT(L"Unable to change the capability inquiry group.")
    }

    _Use_decl_annotations_
    void MidiCiPresence::RememberResponders(
        winrt::Windows::Foundation::Collections::IVectorView<MidiCapabilityInquiryResponder> const& responders) noexcept
    {
        try
        {
            if (responders == nullptr)
            {
                return;
            }

            std::lock_guard<std::mutex> guard(m_lock);

            for (auto const& responder : responders)
            {
                if (responder != nullptr && responder.Muid() != nullptr)
                {
                    m_knownResponders.insert(responder.Muid().AsCombined28BitValue());
                }
            }
        }
        MIDI_CI_CATCH_AND_REPORT(L"Unable to record which devices answered.")
    }

    _Use_decl_annotations_
    void MidiCiPresence::SuppressAppeared(bool value) noexcept
    {
        m_suppressAppeared = value;
    }

    void MidiCiPresence::AnswerDiscovery() noexcept
    {
        try
        {
            auto const session = Session();
            auto const connection = [this]()
            {
                std::lock_guard<std::mutex> guard(m_lock);
                return m_connection;
            }();

            if (session == nullptr || connection == nullptr)
            {
                return;
            }

            auto const token = session.MessageReceived(
                [connection](MidiCapabilityInquirySession const& sender,
                             MidiCapabilityInquiryMessageReceivedEventArgs const& args)
                {
                    try
                    {
                        if (args == nullptr || connection == nullptr)
                        {
                            return;
                        }

                        auto const message = args.Message();

                        if (message == nullptr || !message.IsValid() ||
                            message.MessageType() != MidiCapabilityInquiryMessageType::Discovery)
                        {
                            return;
                        }

                        // On a loopback this app hears its own Discovery come back. Answering it
                        // would be a reply to itself, sent while other devices may be replying.
                        auto const ownMuid = sender.SourceMuid();
                        auto const fromMuid = message.SourceMuid();

                        if (ownMuid == nullptr || fromMuid == nullptr ||
                            fromMuid.AsCombined28BitValue() == ownMuid.AsCombined28BitValue())
                        {
                            return;
                        }

                        // The same identifier and the same claim the session makes when it
                        // announces itself, so one device does not describe itself two ways.
                        auto const messages = MidiCapabilityInquiryMessageBuilder::BuildDiscoveryReply(
                            0,
                            args.Group(),
                            sender.SourceMuid(),
                            message.SourceMuid(),
                            sender.Identity(),
                            sender.SupportedCategories(),
                            sender.ReceivableMaximumSystemExclusiveSize(),
                            message.OutputPathId(),
                            0);

                        if (messages == nullptr || messages.Size() == 0)
                        {
                            return;
                        }

                        // One call for the whole reply, so a reply another app sends to the same
                        // endpoint and group at the same moment can't land in the middle of it.
                        auto const raw = connection.try_as<IMidiEndpointConnectionRaw>();

                        if (raw == nullptr)
                        {
                            LOG_HR(E_NOINTERFACE);
                            return;
                        }

                        std::vector<uint32_t> words{};
                        words.reserve(static_cast<size_t>(messages.Size()) * 2);

                        for (auto const& reply : messages)
                        {
                            words.push_back(reply.Word0());
                            words.push_back(reply.Word1());
                        }

                        if (words.size() > raw->GetSupportedMaxMidiWordsPerTransmission())
                        {
                            LOG_HR(HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
                            return;
                        }

                        LOG_IF_FAILED(raw->SendMidiMessagesRaw(
                            messages.GetAt(0).Timestamp(), static_cast<UINT32>(words.size()), words.data()));
                    }
                    catch (...)
                    {
                    }
                });

            std::lock_guard<std::mutex> guard(m_lock);
            m_discoveryToken = token;
        }
        MIDI_CI_CATCH_AND_REPORT(L"Unable to answer a capability inquiry discovery.")
    }

    void MidiCiPresence::WatchForNewResponders() noexcept
    {
        try
        {
            auto const session = Session();

            if (session == nullptr)
            {
                return;
            }

            // Only a reply addressed to this app counts. The session also hears other apps'
            // Discoveries and replies meant for someone else, and acting on those is what turned
            // two copies of this app on one loopback into a chain of overlapping SysEx.
            auto const token = session.MessageReceived(
                [this](MidiCapabilityInquirySession const& sender,
                       MidiCapabilityInquiryMessageReceivedEventArgs const& args)
                {
                    try
                    {
                        auto const message = args == nullptr ? nullptr : args.Message();

                        if (message == nullptr ||
                            message.MessageType() != MidiCapabilityInquiryMessageType::DiscoveryReply)
                        {
                            return;
                        }

                        auto const ownMuid = sender.SourceMuid();
                        auto const destination = message.DestinationMuid();
                        auto const source = message.SourceMuid();

                        if (ownMuid == nullptr || destination == nullptr || source == nullptr ||
                            destination.AsCombined28BitValue() != ownMuid.AsCombined28BitValue())
                        {
                            return;
                        }

                        ResponderAppearedHandler handler{};

                        {
                            std::lock_guard<std::mutex> guard(m_lock);

                            // A device that was already here is not news, and acting on it would
                            // start a query again for nothing.
                            if (!m_knownResponders.insert(source.AsCombined28BitValue()).second)
                            {
                                return;
                            }

                            handler = m_responderAppeared;
                        }

                        // A device with no property exchange, such as another copy of this app,
                        // has nothing to ask for.
                        auto const responder = sender.GetResponder(source);

                        if (responder == nullptr || !responder.SupportsPropertyExchange())
                        {
                            return;
                        }

                        // Recorded either way above, so that when the query finishes this device
                        // is already known and does not look like an arrival later.
                        if (handler != nullptr && !m_suppressAppeared)
                        {
                            handler();
                        }
                    }
                    catch (...)
                    {
                    }
                });

            std::lock_guard<std::mutex> guard(m_lock);
            m_responderFoundToken = token;
        }
        MIDI_CI_CATCH_AND_REPORT(L"Unable to watch for devices arriving.")
    }
}
