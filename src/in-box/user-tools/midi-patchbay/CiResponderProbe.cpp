// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiResponderProbe.h"
#include "StringResources.h"

#include <winrt/Windows.Devices.Midi2.CapabilityInquiry.h>

#include <MidiDefs.h>

namespace midi2ci = ::winrt::Windows::Devices::Midi2::CapabilityInquiry;

namespace midipatchbay
{
    namespace
    {
        bool BlockSaysMidiCi(_In_ std::wstring const& endpointDeviceId, _In_ uint8_t group)
        {
            auto const info = midi2enum::MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(winrt::hstring{ endpointDeviceId });

            if (info == nullptr)
            {
                return false;
            }

            for (auto const& block : info.GetDeclaredFunctionBlocks())
            {
                if (block == nullptr || block.MidiCIMessageVersionFormat() == 0)
                {
                    continue;
                }

                auto const first = block.FirstGroup().Index();
                auto const count = block.GroupCount();

                if (group >= first && group < first + count)
                {
                    return true;
                }
            }

            return false;
        }

        struct Answered
        {
            std::mutex Lock{};
            bool Any{ false };
        };
    }

    _Use_decl_annotations_
    CiResponderProbeResult ProbeCiResponder(std::wstring const& endpointDeviceId, uint8_t group) noexcept
    {
        midi2::MidiSession session{ nullptr };

        auto closeSession = wil::scope_exit([&session]() noexcept
            {
                try
                {
                    if (session != nullptr)
                    {
                        session.Close();
                    }
                }
                catch (...)
                {
                }
            });

        try
        {
            if (endpointDeviceId.empty() || group > 15)
            {
                return CiResponderProbeResult::Unreachable;
            }

            if (BlockSaysMidiCi(endpointDeviceId, group))
            {
                return CiResponderProbeResult::Found;
            }

            session = midi2::MidiSession::Create(resources::GetString(L"CiProbeSessionName"));

            if (session == nullptr)
            {
                return CiResponderProbeResult::Unreachable;
            }

            auto const connection = session.CreateEndpointConnection(winrt::hstring{ endpointDeviceId });

            if (connection == nullptr)
            {
                return CiResponderProbeResult::Unreachable;
            }

            constexpr uint16_t model{ MIDI_DEVICE_FAMILY_MODEL_NUMBER_PATCHBAY_MIDI_CI_PROXY };

            midi2enum::MidiDeclaredDeviceIdentity identity{
                MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1,
                MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2,
                MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3,
                static_cast<uint8_t>(MIDI_DEVICE_FAMILY_WINDOWS_11 & 0x7F),
                static_cast<uint8_t>((MIDI_DEVICE_FAMILY_WINDOWS_11 >> 7) & 0x7F),
                static_cast<uint8_t>(model & 0x7F),
                static_cast<uint8_t>((model >> 7) & 0x7F),
                1, 0, 0, 0 };

            auto const ci = midi2ci::MidiCapabilityInquirySession::Create(connection, identity);

            if (ci == nullptr)
            {
                return CiResponderProbeResult::Unreachable;
            }

            ci.Group(midi2::MidiGroup{ group });

            // It only asks.
            ci.SupportedCategories(midi2ci::MidiCapabilityInquiryCategories::None);

            if (!connection.Open())
            {
                return CiResponderProbeResult::Unreachable;
            }

            // The session also lists what it overheard. Only a reply to this Discovery counts.
            auto const answered = std::make_shared<Answered>();
            auto const own = ci.SourceMuid();
            auto const ownValue = own == nullptr ? 0u : own.AsCombined28BitValue();

            auto const token = ci.MessageReceived([answered, ownValue](auto&&, midi2ci::MidiCapabilityInquiryMessageReceivedEventArgs const& args)
                {
                    try
                    {
                        auto const message = args == nullptr ? nullptr : args.Message();

                        if (message == nullptr || message.MessageType() != midi2ci::MidiCapabilityInquiryMessageType::DiscoveryReply)
                        {
                            return;
                        }

                        auto const destination = message.DestinationMuid();

                        if (destination != nullptr && destination.AsCombined28BitValue() == ownValue)
                        {
                            std::scoped_lock guard{ answered->Lock };
                            answered->Any = true;
                        }
                    }
                    catch (...)
                    {
                    }
                });

            auto stopListening = wil::scope_exit([&ci, token]() noexcept
                {
                    try
                    {
                        ci.MessageReceived(token);
                    }
                    catch (...)
                    {
                    }
                });

            auto const operation = ci.DiscoverAsync();

            if (operation == nullptr)
            {
                return CiResponderProbeResult::Unreachable;
            }

            (void)operation.get();

            stopListening.reset();

            std::scoped_lock guard{ answered->Lock };
            return answered->Any ? CiResponderProbeResult::Found : CiResponderProbeResult::NoneFound;
        }
        catch (...)
        {
            return CiResponderProbeResult::Unreachable;
        }
    }
}
