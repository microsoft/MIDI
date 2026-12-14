// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Plain C++/WinRT with no pch and no WIL, so the unit tests and pure code can use it. A project
// marks it NotUsing.

#include <windows.h>

#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Utilities.Messages.h>

#include "UmpMessageFacts.h"

#include <array>
#include <atomic>

namespace midiapp
{
    namespace
    {
        namespace midi2 = ::winrt::Windows::Devices::Midi2;
        namespace midi2msg = ::winrt::Windows::Devices::Midi2::Utilities::Messages;

        constexpr size_t MessageTypeCount = 16;

        std::array<UmpTypeFacts, MessageTypeCount> g_facts{};

        INIT_ONCE g_buildOnce = INIT_ONCE_STATIC_INIT;

        // Written before g_ready is released, read only after it's acquired or after the build
        // has finished on this thread.
        bool g_answered{ false };

        std::atomic<bool> g_ready{ false };

        BOOL CALLBACK BuildTable(_Inout_ PINIT_ONCE, _Inout_opt_ PVOID, _Outptr_opt_result_maybenull_ PVOID* context) noexcept
        {
            if (context != nullptr)
            {
                *context = nullptr;
            }

            std::array<UmpTypeFacts, MessageTypeCount> facts{};
            bool answered{ false };

            try
            {
                // The class's static methods are noexcept, so a missing SDK has to show up here,
                // where getting the factory can throw, rather than inside one of them.
                auto const statics = ::winrt::get_activation_factory<midi2msg::MidiMessageHelper, midi2msg::IMidiMessageHelperStatics>();

                for (uint32_t type = 0; type < MessageTypeCount; type++)
                {
                    auto const messageType = static_cast<midi2::MidiMessageType>(type);

                    facts[type].WordCount = static_cast<uint8_t>(statics.GetPacketTypeFromMessageFirstWord(type << 28));
                    facts[type].HasGroup = statics.MessageTypeHasGroupField(messageType);
                    facts[type].HasChannel = statics.MessageTypeHasChannelField(messageType);
                }

                answered = true;
            }
            catch (...)
            {
                facts = {};
            }

            g_facts = facts;
            g_answered = answered;
            g_ready.store(true, std::memory_order_release);

            return TRUE;
        }
    }

    bool UmpMessageFacts::Initialize() noexcept
    {
        ::InitOnceExecuteOnce(&g_buildOnce, BuildTable, nullptr, nullptr);

        return g_answered;
    }

    _Use_decl_annotations_
    UmpTypeFacts const& UmpMessageFacts::ForType(uint8_t messageType) noexcept
    {
        // Built before messages flow. This is only the safety net for code that reads a fact
        // without anyone having built the table first, and it asks the SDK just the once.
        if (!g_ready.load(std::memory_order_acquire)) [[unlikely]]
        {
            Initialize();
        }

        return g_facts[messageType & 0x0F];
    }
}
