// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "UmpProtocolTranslation.h"

#include <algorithm>
#include <array>
#include <optional>

#pragma warning(push, 0)
#pragma warning(disable: 4996)
#include <libmidi2/umpToMIDI1Protocol.h>
#include <libmidi2/umpToMIDI2Protocol.h>
#pragma warning(pop)

namespace midiapp
{
    namespace
    {
        constexpr uint32_t ControllerDataEntryMsb = 6;
        constexpr uint32_t ControllerDataEntryLsb = 38;
        constexpr uint32_t ControllerNrpnLsb = 98;
        constexpr uint32_t ControllerNrpnMsb = 99;
        constexpr uint32_t ControllerRpnLsb = 100;
        constexpr uint32_t ControllerRpnMsb = 101;

        // Group and channel, as libmidi2 keeps its state: group in the high four bits.
        size_t GroupChannel(_In_ uint32_t word) noexcept
        {
            return static_cast<size_t>((((word >> 24) & 0x0F) << 4) | ((word >> 16) & 0x0F));
        }
    }

    // What libmidi2 holds for each group and channel, kept here too so a held data entry can be
    // sent when this code decides, and with the tick it came at.
    struct Midi2ProtocolUpgrade::State
    {
        struct Selection
        {
            uint8_t Msb{ 255 };
            uint8_t Lsb{ 255 };
            bool Registered{ true };
            bool Held{ false };
            int64_t HeldTick{ 0 };
        };

        umpToMIDI2Protocol Translator{};
        std::array<Selection, 256> Selections{};
    };

    Midi2ProtocolUpgrade::Midi2ProtocolUpgrade() :
        m_state{ std::make_unique<State>() }
    {
    }

    Midi2ProtocolUpgrade::~Midi2ProtocolUpgrade() = default;

    _Use_decl_annotations_
    void Midi2ProtocolUpgrade::Upgrade(std::vector<TimedUmp>& events)
    {
        std::stable_sort(events.begin(), events.end(), [](TimedUmp const& a, TimedUmp const& b) { return a.Tick < b.Tick; });

        auto& translator = m_state->Translator;
        auto& selections = m_state->Selections;

        std::vector<TimedUmp> upgraded{};
        upgraded.reserve(events.size());

        // Feeds one MIDI 1.0 word and keeps what comes out. A registered or assignable controller
        // that was held goes out at the tick of its data entry, unless its CC 38 completed it.
        auto feed = [&](uint32_t word, int64_t tick, State::Selection const& selection, bool completesHeld)
        {
            auto const heldTick = selection.Held && !completesHeld ? std::optional<int64_t>{ selection.HeldTick } : std::nullopt;

            translator.UMPStreamParse(word);

            while (translator.availableUMP())
            {
                TimedUmp out{};
                out.Words[0] = translator.readUMP();
                out.WordCount = 1;

                auto const midi2 = (out.Words[0] >> 28) == 0x4;

                if (midi2 && translator.availableUMP())
                {
                    out.Words[1] = translator.readUMP();
                    out.WordCount = 2;
                }

                auto const status = (out.Words[0] >> 20) & 0x0F;
                auto const controller = midi2 && (status == 0x2 || status == 0x3);

                out.Tick = controller && heldTick.has_value() ? *heldTick : tick;
                upgraded.push_back(out);
            }
        };

        // Selecting the same parameter again sends what's held and changes nothing else. libmidi2
        // has no call for this yet (AM_MIDI2.0Lib issue #47).
        auto flush = [&](size_t groupChannel)
        {
            auto& selection = selections[groupChannel];

            if (!selection.Held)
            {
                return;
            }

            auto const word = 0x20B00000u |
                (static_cast<uint32_t>(groupChannel >> 4) << 24) |
                (static_cast<uint32_t>(groupChannel & 0x0F) << 16) |
                ((selection.Registered ? ControllerRpnMsb : ControllerNrpnMsb) << 8) |
                selection.Msb;

            feed(word, selection.HeldTick, selection, false);
            selection.Held = false;
        };

        for (auto const& event : events)
        {
            auto const word = event.Words[0];
            auto const messageType = word >> 28;

            if (event.WordCount == 0 || (messageType != 0x2 && messageType != 0x4))
            {
                upgraded.push_back(event);
                continue;
            }

            auto const groupChannel = GroupChannel(word);
            auto& selection = selections[groupChannel];

            if (messageType == 0x4)
            {
                flush(groupChannel);
                upgraded.push_back(event);
                continue;
            }

            if (((word >> 20) & 0x0F) != 0xB)
            {
                flush(groupChannel);
                feed(word, event.Tick, selection, false);
                continue;
            }

            auto const controller = (word >> 8) & 0x7F;
            auto const value = static_cast<uint8_t>(word & 0x7F);

            feed(word, event.Tick, selection, controller == ControllerDataEntryLsb);

            switch (controller)
            {
            case ControllerRpnMsb:
            case ControllerNrpnMsb:
                selection.Registered = controller == ControllerRpnMsb;
                selection.Msb = value;
                selection.Held = false;
                break;

            case ControllerRpnLsb:
            case ControllerNrpnLsb:
                selection.Registered = controller == ControllerRpnLsb;
                selection.Lsb = value;
                selection.Held = false;
                break;

            case ControllerDataEntryMsb:
            {
                // libmidi2 sends RPN 0x0002, 0x0003, 0x0004 and 0x0006 at once, without waiting
                // for CC 38, because they use only the MSB. It never sends the null function.
                auto const sentAtOnce = selection.Registered && selection.Msb == 0 &&
                    selection.Lsb >= 2 && selection.Lsb <= 6 && selection.Lsb != 5;
                auto const null = selection.Msb == 0x7F && selection.Lsb == 0x7F;
                selection.Held = !sentAtOnce && !null && selection.Msb < 128 && selection.Lsb < 128;
                selection.HeldTick = event.Tick;
                break;
            }

            default:
                // CC 38, or any other controller, sends what was held.
                selection.Held = false;
                break;
            }
        }

        for (size_t groupChannel = 0; groupChannel < selections.size(); ++groupChannel)
        {
            flush(groupChannel);
        }

        std::stable_sort(upgraded.begin(), upgraded.end(), [](TimedUmp const& a, TimedUmp const& b) { return a.Tick < b.Tick; });
        events = std::move(upgraded);
    }

    _Use_decl_annotations_
    uint8_t UmpWordCount(uint32_t firstWord) noexcept
    {
        static constexpr std::array<uint8_t, 16> Counts{ 1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4 };
        return Counts[(firstWord >> 28) & 0xF];
    }

    _Use_decl_annotations_
    std::optional<std::vector<TimedUmp>> SplitUmpMessages(std::span<uint32_t const> words)
    {
        std::vector<TimedUmp> messages{};
        size_t i{ 0 };

        while (i < words.size())
        {
            auto const count = UmpWordCount(words[i]);

            if (i + count > words.size())
            {
                return std::nullopt;
            }

            TimedUmp message{};
            message.WordCount = count;
            std::copy_n(words.begin() + static_cast<ptrdiff_t>(i), count, message.Words.begin());
            messages.push_back(message);
            i += count;
        }

        return messages;
    }

    _Use_decl_annotations_
    std::vector<TimedUmp> DowngradeToMidi1(std::span<TimedUmp const> events, size_t& dropped)
    {
        dropped = 0;

        std::vector<TimedUmp> downgraded{};
        downgraded.reserve(events.size());

        umpToMIDI1Protocol translator{};

        for (auto const& event : events)
        {
            auto const messageType = event.WordCount > 0 ? event.Words[0] >> 28 : 0;

            if (event.WordCount == 0)
            {
                continue;
            }

            // 8-bit system exclusive and mixed data sets have no MIDI 1.0 form
            if (messageType == 0x5)
            {
                ++dropped;
                continue;
            }

            if (messageType != 0x4 || event.WordCount != 2)
            {
                downgraded.push_back(event);
                continue;
            }

            translator.UMPStreamParse(event.Words[0]);
            translator.UMPStreamParse(event.Words[1]);

            auto const before = downgraded.size();

            // the translator holds at most four words, which an RPN fills, so read after each one
            while (translator.availableUMP())
            {
                TimedUmp out{};
                out.Tick = event.Tick;
                out.Words[0] = translator.readUMP();
                out.WordCount = 1;
                downgraded.push_back(out);
            }

            if (downgraded.size() == before)
            {
                ++dropped;
            }
        }

        return downgraded;
    }
}