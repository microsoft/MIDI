// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "RemoteEndpoint.h"
#include "RemoteControl.h"
#include "UmpMessageFacts.h"

namespace midisequencer
{
    _Use_decl_annotations_
    RemoteEndpoint::RemoteEndpoint(midi2::MidiSession const& session) :
        m_session(session)
    {
    }

    RemoteEndpoint::~RemoteEndpoint()
    {
        Close();
    }

    _Use_decl_annotations_
    bool RemoteEndpoint::Open(std::wstring const& name, std::wstring const& description, std::wstring const& blockName, Handler handler, std::function<void()> connected)
    {
        Close();

        try
        {
            if (m_session == nullptr || !midi2virtual::MidiVirtualDeviceManager::IsTransportAvailable())
            {
                return false;
            }

            midi2enum::MidiDeclaredEndpointInfo info{};
            info.Name(winrt::hstring{ name });

            // The same id each run, so Windows finds the device it already knows: the lowest slot no
            // other copy of the app holds. Virtual devices are for the whole PC, so the claim is too.
            wil::unique_handle slot{};
            auto const claimed = ClaimRemoteEndpointSlot([&slot](uint32_t index)
            {
                auto const claimName = std::format(L"Global\\Microsoft.Midi.Sequencer.RemoteEndpoint.{}", index);
                ::SetLastError(ERROR_SUCCESS);
                wil::unique_handle created{ ::CreateMutexExW(nullptr, claimName.c_str(), 0, SYNCHRONIZE) };
                auto const error = ::GetLastError();

                if (created && error != ERROR_ALREADY_EXISTS)
                {
                    slot = std::move(created);
                    return true;
                }

                // Access denied is another user's copy holding it. Any other failure means copies
                // can't be counted here, so this one uses the slot without a claim.
                if (!created && error != ERROR_ACCESS_DENIED)
                {
                    LOG_WIN32_MSG(error, "The remote control endpoint couldn't claim slot %u.", index);
                    return true;
                }

                return false;
            });

            if (!claimed)
            {
                return false;
            }

            info.ProductInstanceId(winrt::hstring{ RemoteEndpointInstanceId(*claimed) });
            info.SupportsMidi10Protocol(true);
            info.SupportsMidi20Protocol(true);
            info.SupportsReceivingJitterReductionTimestamps(false);
            info.SupportsSendingJitterReductionTimestamps(false);
            info.SpecificationVersionMajor(1);
            info.SpecificationVersionMinor(1);
            info.HasStaticFunctionBlocks(true);

            midi2virtual::MidiVirtualDeviceCreationConfig config{ info.Name(), winrt::hstring{ description }, L"Microsoft", info };

            // One block over every group: tracks past the fifteenth are on groups 2 and up.
            midi2enum::MidiFunctionBlock block{};
            block.Number(0);
            block.Name(winrt::hstring{ blockName });
            block.IsActive(true);
            block.Direction(midi2enum::MidiFunctionBlockDirection::Bidirectional);
            block.UIHint(midi2enum::MidiFunctionBlockUIHint::Bidirectional);
            block.RepresentsMidi10Connection(midi2enum::MidiFunctionBlockRepresentsMidi10Connection::Not10);
            block.FirstGroup(midi2::MidiGroup{ static_cast<uint8_t>(0) });
            block.GroupCount(16);
            config.FunctionBlocks().Append(block);

            auto const device = midi2virtual::MidiVirtualDeviceManager::CreateVirtualDevice(config);

            if (device == nullptr)
            {
                return false;
            }

            auto const connection = m_session.CreateEndpointConnection(device.DeviceEndpointDeviceId());

            if (connection == nullptr)
            {
                return false;
            }

            {
                std::scoped_lock guard{ m_lock };
                m_handler = std::move(handler);
                m_connected = std::move(connected);
            }

            // An older SDK doesn't have this event; the window then sends everything now and again.
            winrt::event_token inUse{};

            try
            {
                inUse = device.ClientEndpointInUseChanged([this](auto&&, midi2virtual::MidiVirtualDeviceClientEndpointInUseChangedEventArgs const& args)
                {
                    try
                    {
                        if (!args.IsClientEndpointInUse())
                        {
                            return;
                        }

                        std::function<void()> notify{};

                        {
                            std::scoped_lock guard{ m_lock };
                            notify = m_connected;
                        }

                        if (notify)
                        {
                            notify();
                        }
                    }
                    catch (...)
                    {
                    }
                });
            }
            catch (...)
            {
                inUse = {};
            }

            auto const token = connection.MessageReceived([this](auto&&, midi2::MidiMessageReceivedEventArgs const& args)
            {
                Deliver(args);
            });

            // The device has to be on the connection before it opens, or the endpoint other apps
            // see is never made.
            if (connection.AddMessageProcessingPlugin(device) != midi2::MidiMessageProcessingPluginAddResult::Succeeded || !connection.Open())
            {
                connection.MessageReceived(token);
                m_session.DisconnectEndpointConnection(connection.ConnectionId());
                return false;
            }

            // Without the COM extension, or the message sizes it needs, Send uses WinRT.
            winrt::com_ptr<IMidiEndpointConnectionRaw> raw{};
            uint32_t maxWords{ 0 };

            if (midiapp::UmpMessageFacts::Initialize())
            {
                raw = connection.try_as<IMidiEndpointConnectionRaw>();
                maxWords = raw != nullptr ? raw->GetSupportedMaxMidiWordsPerTransmission() : 0;
            }

            {
                std::scoped_lock guard{ m_lock };
                m_device = device;
                m_connection = connection;
                m_token = token;
                m_inUseToken = inUse;
                m_slot = std::move(slot);
            }

            if (maxWords >= UmpBatcher::LargestMessageWords)
            {
                auto batch = std::make_unique<UmpBatcher>(m_sink, (std::min)(maxWords, 4096u));

                std::scoped_lock guard{ m_sendLock };
                m_sink.Raw = std::move(raw);
                m_batch = std::move(batch);
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    void RemoteEndpoint::Close() noexcept
    {
        // Let go last, when this function returns, so no other copy takes the id while the device is here.
        wil::unique_handle slot{};
        midi2virtual::MidiVirtualDevice device{ nullptr };
        midi2::MidiEndpointConnection connection{ nullptr };
        winrt::event_token token{};
        winrt::event_token inUse{};

        {
            std::scoped_lock guard{ m_lock };
            slot = std::move(m_slot);
            device = std::exchange(m_device, nullptr);
            connection = std::exchange(m_connection, nullptr);
            token = std::exchange(m_token, {});
            inUse = std::exchange(m_inUseToken, {});
            m_handler = nullptr;
            m_connected = nullptr;
        }

        // Waits for a raw send in progress. The COM reference goes before the connection does.
        {
            std::scoped_lock guard{ m_sendLock };
            m_batch.reset();
            m_sink.Raw = nullptr;
        }

        try
        {
            if (device != nullptr && inUse)
            {
                device.ClientEndpointInUseChanged(inUse);
            }
        }
        catch (...)
        {
        }

        if (connection == nullptr)
        {
            return;
        }

        try
        {
            connection.MessageReceived(token);

            if (m_session != nullptr)
            {
                m_session.DisconnectEndpointConnection(connection.ConnectionId());
            }
        }
        catch (...)
        {
        }
    }

    bool RemoteEndpoint::KnowsWhenAppsConnect() const noexcept
    {
        std::scoped_lock guard{ m_lock };
        return static_cast<bool>(m_inUseToken);
    }

    _Use_decl_annotations_
    bool RemoteEndpoint::RawSink::SendWords(uint64_t timestamp, uint32_t wordCount, uint32_t const* words) noexcept
    {
        return Raw != nullptr && SUCCEEDED(Raw->SendMidiMessagesRaw(timestamp, wordCount, words));
    }

    _Use_decl_annotations_
    void RemoteEndpoint::Send(uint32_t const* words, uint32_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            return;
        }

        try
        {
            {
                std::scoped_lock guard{ m_sendLock };

                if (m_batch != nullptr)
                {
                    // Timestamp 0 is now, so all of them go together, in as few calls as fit.
                    for (uint32_t at = 0; at < wordCount;)
                    {
                        auto const size = midiapp::UmpMessageFacts::WordCount(words[at]);

                        if (size == 0 || size > wordCount - at)
                        {
                            break;
                        }

                        m_batch->Add(0, words + at, size);
                        at += size;
                    }

                    m_batch->Flush();
                    return;
                }
            }

            midi2::MidiEndpointConnection connection{ nullptr };

            {
                std::scoped_lock guard{ m_lock };
                connection = m_connection;
            }

            if (connection == nullptr)
            {
                return;
            }

            for (uint32_t at = 0; at < wordCount;)
            {
                auto const size = midiapp::UmpMessageFacts::WordCount(words[at]);

                if (size == 0 || size > wordCount - at)
                {
                    break;
                }

                switch (size)
                {
                case 1: connection.SendSingleMessageWords(0, words[at]); break;
                case 2: connection.SendSingleMessageWords(0, words[at], words[at + 1]); break;
                case 3: connection.SendSingleMessageWords(0, words[at], words[at + 1], words[at + 2]); break;
                default: connection.SendSingleMessageWords(0, words[at], words[at + 1], words[at + 2], words[at + 3]); break;
                }

                at += size;
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void RemoteEndpoint::Deliver(midi2::MidiMessageReceivedEventArgs const& args) noexcept
    {
        try
        {
            uint32_t words[4]{};
            auto const count = args.FillWords(words[0], words[1], words[2], words[3]);

            if (count == 0 || count > 4)
            {
                return;
            }

            Handler handler{};

            {
                std::scoped_lock guard{ m_lock };
                handler = m_handler;
            }

            if (handler)
            {
                handler(words, count);
            }
        }
        catch (...)
        {
            // The service's thread must never see an exception.
        }
    }
}
