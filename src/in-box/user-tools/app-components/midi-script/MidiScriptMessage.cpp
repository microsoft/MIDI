// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptMessage.h"

#include "MidiScriptScale.h"
#include "UmpMessageFacts.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace midiscript::message
{
    namespace
    {
        using catalog::Bits;
        using catalog::Layout;
        using Facts = ::midiapp::UmpMessageFacts;

        constexpr uint8_t NoLayout{ 0xFF };

        // For each kind, the layout reset makes: as a system message, in MIDI 1.0 and in MIDI 2.0.
        struct ResetChoice
        {
            uint8_t System{ NoLayout };
            uint8_t Midi1{ NoLayout };
            uint8_t Midi2{ NoLayout };
        };

        constexpr auto ResetChoices = []() consteval
        {
            std::array<ResetChoice, catalog::KindCount> choices{};

            for (size_t index = 0; index < catalog::LayoutCount; index++)
            {
                auto const& layout = catalog::Layouts[index];

                if (layout.ResetWordCount == 0)
                {
                    continue;
                }

                auto& choice = choices[static_cast<size_t>(layout.MessageKind)];

                switch (layout.MessageProtocol)
                {
                case Protocol::Midi1:
                    choice.Midi1 = static_cast<uint8_t>(index);
                    break;
                case Protocol::Midi2:
                    choice.Midi2 = static_cast<uint8_t>(index);
                    break;
                default:
                    choice.System = static_cast<uint8_t>(index);
                    break;
                }
            }

            return choices;
        }();

        constexpr uint32_t ReadBits(_In_reads_(4) uint32_t const* words, _In_ Bits bits) noexcept
        {
            return (words[bits.Word] >> bits.Low) & MaxForBits(bits.Width());
        }

        constexpr void WriteBits(_Inout_updates_(4) uint32_t* words, _In_ Bits bits, _In_ uint32_t value) noexcept
        {
            uint32_t const mask = MaxForBits(bits.Width()) << bits.Low;
            words[bits.Word] = (words[bits.Word] & ~mask) | ((value << bits.Low) & mask);
        }

        constexpr uint8_t PartsWidth(_In_ Bits high, _In_ Bits low) noexcept
        {
            return static_cast<uint8_t>(high.Width() + (low.Present() ? low.Width() : 0));
        }

        constexpr uint32_t ReadParts(_In_reads_(4) uint32_t const* words, _In_ Bits high, _In_ Bits low) noexcept
        {
            if (!low.Present())
            {
                return ReadBits(words, high);
            }

            return (ReadBits(words, high) << low.Width()) | ReadBits(words, low);
        }

        constexpr void WriteParts(_Inout_updates_(4) uint32_t* words, _In_ Bits high, _In_ Bits low, _In_ uint32_t value) noexcept
        {
            if (!low.Present())
            {
                WriteBits(words, high, value);
                return;
            }

            WriteBits(words, high, value >> low.Width());
            WriteBits(words, low, value & MaxForBits(low.Width()));
        }

        bool HasGroup(_In_ uint32_t firstWord) noexcept
        {
            return Facts::HasGroup(firstWord);
        }

        bool HasChannel(_In_reads_(4) uint32_t const* words) noexcept
        {
            if (!Facts::HasChannel(words[0]))
            {
                return false;
            }

            auto const& info = catalog::Types[TypeOf(words[0])];

            if (info.ChannelWhenRaw == Raw::Count)
            {
                return true;
            }

            auto const& bits = LayoutOf(words[0]).RawBits[static_cast<size_t>(info.ChannelWhenRaw)];

            return bits.Present() && ReadBits(words, bits) == info.ChannelWhenEquals;
        }

        // A MIDI 1.0 note on with velocity 0, whatever the script's options say.
        bool IsVelocityZeroNoteOn(_In_reads_(4) uint32_t const* words, _In_ Layout const& layout) noexcept
        {
            if (!layout.VelocityZeroIsNoteOff)
            {
                return false;
            }

            auto const index = static_cast<size_t>(Field::Velocity);

            return ReadParts(words, layout.Friendly[index], layout.FriendlyLow[index]) == 0;
        }

        // Where a friendly field is on this message. Field::Value becomes the field it stands for.
        bool Locate(_In_reads_(4) uint32_t const* words, _In_ Layout const& layout, _In_ Field field, _Out_ Field& target) noexcept
        {
            target = field;

            if (field == Field::Value)
            {
                if (layout.ValueField == Field::Count)
                {
                    return false;
                }

                target = layout.ValueField;
            }

            auto const index = static_cast<size_t>(target);

            if (!layout.Friendly[index].Present())
            {
                return false;
            }

            if (layout.FriendlyWhen[index] == catalog::Condition::BankValid)
            {
                auto const& bankValid = layout.RawBits[static_cast<size_t>(Raw::BankValid)];

                if (!bankValid.Present() || ReadBits(words, bankValid) == 0)
                {
                    return false;
                }
            }

            return true;
        }

        // Section 15.4: a fraction loses the part after the point, then the value stops at the
        // ends. The infinities stop at the ends too.
        uint32_t ClampWhole(_In_ double value, _In_ uint32_t top) noexcept
        {
            if (value <= 0.0)
            {
                return 0;
            }

            double const whole = std::trunc(value);

            if (whole >= static_cast<double>(top))
            {
                return top;
            }

            return static_cast<uint32_t>(whole);
        }

        int32_t ClampSigned(_In_ double value) noexcept
        {
            constexpr double low = static_cast<double>((std::numeric_limits<int32_t>::min)());
            constexpr double high = static_cast<double>((std::numeric_limits<int32_t>::max)());

            double const whole = std::isinf(value) ? value : std::trunc(value);

            if (whole <= low)
            {
                return (std::numeric_limits<int32_t>::min)();
            }

            if (whole >= high)
            {
                return (std::numeric_limits<int32_t>::max)();
            }

            return static_cast<int32_t>(whole);
        }
    }

    _Use_decl_annotations_
    catalog::Layout const& LayoutOf(uint32_t firstWord) noexcept
    {
        auto const type = TypeOf(firstWord);
        auto const& info = catalog::Types[type];

        if (!info.KindStatus.Present())
        {
            return catalog::Layouts[info.FallbackLayout];
        }

        auto const status = (firstWord >> info.KindStatus.Low) & MaxForBits(info.KindStatus.Width());

        return catalog::Layouts[catalog::LayoutLookup[type][status & 0xFF]];
    }

    _Use_decl_annotations_
    uint8_t WordCount(uint32_t firstWord) noexcept
    {
        return Facts::WordCount(firstWord);
    }

    _Use_decl_annotations_
    Kind KindOf(uint32_t const* words, MessageOptions const& options) noexcept
    {
        auto const& layout = LayoutOf(words[0]);

        if (options.VelocityZeroIsNoteOff && IsVelocityZeroNoteOn(words, layout))
        {
            return Kind::NoteOff;
        }

        return layout.MessageKind;
    }

    _Use_decl_annotations_
    Protocol ProtocolOf(uint32_t firstWord) noexcept
    {
        return LayoutOf(firstWord).MessageProtocol;
    }

    _Use_decl_annotations_
    std::optional<uint8_t> ValueBits(uint32_t firstWord) noexcept
    {
        auto const& layout = LayoutOf(firstWord);

        if (layout.ValueField == Field::Count)
        {
            return std::nullopt;
        }

        return layout.ValueBits;
    }

    _Use_decl_annotations_
    std::optional<double> ReadField(uint32_t const* words, Field field, MessageOptions const& options) noexcept
    {
        if (field == Field::Group)
        {
            return HasGroup(words[0]) ? std::optional<double>(ReadBits(words, catalog::GroupBits)) : std::nullopt;
        }

        if (field == Field::Channel)
        {
            return HasChannel(words) ? std::optional<double>(ReadBits(words, catalog::ChannelBits)) : std::nullopt;
        }

        auto const& layout = LayoutOf(words[0]);
        Field target{};

        if (!Locate(words, layout, field, target))
        {
            return std::nullopt;
        }

        auto const index = static_cast<size_t>(target);
        uint32_t const stored = ReadParts(words, layout.Friendly[index], layout.FriendlyLow[index]);

        if (target == layout.ValueField)
        {
            if (layout.ValueSigned)
            {
                return static_cast<double>(static_cast<int32_t>(stored));
            }

            if (options.FullScale && layout.FullScaleBits > layout.ValueBits)
            {
                return static_cast<double>(ScaleUp(stored, layout.ValueBits, layout.FullScaleBits));
            }
        }

        return static_cast<double>(stored);
    }

    _Use_decl_annotations_
    WriteOutcome WriteField(uint32_t* words, Field field, double value, MessageOptions const& options) noexcept
    {
        if (field == Field::Group || field == Field::Channel)
        {
            bool const present = field == Field::Group ? HasGroup(words[0]) : HasChannel(words);

            if (!present)
            {
                return WriteOutcome::NotThere;
            }

            WriteBits(words, field == Field::Group ? catalog::GroupBits : catalog::ChannelBits, ClampWhole(value, 15));
            return WriteOutcome::Written;
        }

        auto const& layout = LayoutOf(words[0]);
        Field target{};

        if (!Locate(words, layout, field, target))
        {
            return WriteOutcome::NotThere;
        }

        auto const index = static_cast<size_t>(target);
        auto const high = layout.Friendly[index];
        auto const low = layout.FriendlyLow[index];
        uint32_t stored{ 0 };

        if (target == layout.ValueField && layout.ValueSigned)
        {
            stored = static_cast<uint32_t>(ClampSigned(value));
        }
        else if (target == layout.ValueField && options.FullScale && layout.FullScaleBits > layout.ValueBits)
        {
            stored = ScaleDown(ClampWhole(value, MaxForBits(layout.FullScaleBits)), layout.FullScaleBits, layout.ValueBits);
        }
        else
        {
            stored = ClampWhole(value, MaxForBits(PartsWidth(high, low)));
        }

        // A MIDI 1.0 note on never becomes a note off by a friendly write, and a note off that
        // is really a note on with velocity 0 never becomes a note on (sections 5.2 and 5.3).
        if (target == Field::Velocity && layout.VelocityZeroIsNoteOff && options.VelocityZeroIsNoteOff)
        {
            if (ReadParts(words, high, low) == 0)
            {
                return WriteOutcome::VelocityOnNoteOff;
            }

            if (stored == 0)
            {
                stored = 1;
            }
        }

        WriteParts(words, high, low, stored);
        return WriteOutcome::Written;
    }

    _Use_decl_annotations_
    std::optional<uint32_t> ReadRaw(uint32_t const* words, Raw raw) noexcept
    {
        switch (raw)
        {
        case Raw::MessageType:
            return TypeOf(words[0]);
        case Raw::Group:
            return HasGroup(words[0]) ? std::optional<uint32_t>(ReadBits(words, catalog::GroupBits)) : std::nullopt;
        case Raw::Channel:
            return Facts::HasChannel(words[0]) ? std::optional<uint32_t>(ReadBits(words, catalog::ChannelBits)) : std::nullopt;
        default:
            break;
        }

        if (raw >= Raw::Count)
        {
            return std::nullopt;
        }

        auto const& bits = LayoutOf(words[0]).RawBits[static_cast<size_t>(raw)];

        return bits.Present() ? std::optional<uint32_t>(ReadBits(words, bits)) : std::nullopt;
    }

    _Use_decl_annotations_
    WriteOutcome WriteRaw(uint32_t* words, Raw raw, uint32_t value) noexcept
    {
        switch (raw)
        {
        case Raw::MessageType:
            return WriteOutcome::ReadOnly;
        case Raw::Group:
            if (!HasGroup(words[0]))
            {
                return WriteOutcome::NotThere;
            }

            WriteBits(words, catalog::GroupBits, value);
            return WriteOutcome::Written;
        case Raw::Channel:
            if (!Facts::HasChannel(words[0]))
            {
                return WriteOutcome::NotThere;
            }

            WriteBits(words, catalog::ChannelBits, value);
            return WriteOutcome::Written;
        default:
            break;
        }

        if (raw >= Raw::Count)
        {
            return WriteOutcome::NotThere;
        }

        auto const& bits = LayoutOf(words[0]).RawBits[static_cast<size_t>(raw)];

        if (!bits.Present())
        {
            return WriteOutcome::NotThere;
        }

        WriteBits(words, bits, value);
        return WriteOutcome::Written;
    }

    _Use_decl_annotations_
    bool IsWholeIn(double value, double low, double high) noexcept
    {
        return std::isfinite(value) && std::trunc(value) == value && value >= low && value <= high;
    }

    _Use_decl_annotations_
    uint32_t LowBits(double value) noexcept
    {
        if (!std::isfinite(value))
        {
            return 0;
        }

        double wrapped = std::fmod(std::trunc(value), 4294967296.0);

        if (wrapped < 0)
        {
            wrapped += 4294967296.0;
        }

        return static_cast<uint32_t>(wrapped);
    }

    namespace
    {
        bool BitRange(_In_reads_(4) uint32_t const* words, _In_ double word, _In_ double high, _In_ double low, _Out_ Bits& bits) noexcept
        {
            bits = catalog::NoBits;

            auto const count = WordCount(words[0]);

            if (count == 0 ||
                !IsWholeIn(word, 0, static_cast<double>(count) - 1) ||
                !IsWholeIn(high, 0, 31) ||
                !IsWholeIn(low, 0, 31) ||
                high < low)
            {
                return false;
            }

            bits = Bits{ static_cast<uint8_t>(word), static_cast<uint8_t>(high), static_cast<uint8_t>(low) };
            return true;
        }

        bool ByteRange(_In_reads_(4) uint32_t const* words, _In_ double n, _Out_ Bits& bits) noexcept
        {
            bits = catalog::NoBits;

            auto const count = WordCount(words[0]);

            if (count == 0 || !IsWholeIn(n, 0, static_cast<double>(count) * 4 - 1))
            {
                return false;
            }

            auto const index = static_cast<uint32_t>(n);
            auto const lowBit = static_cast<uint8_t>((3 - (index % 4)) * 8);

            bits = Bits{ static_cast<uint8_t>(index / 4), static_cast<uint8_t>(lowBit + 7), lowBit };
            return true;
        }
    }

    _Use_decl_annotations_
    std::optional<uint32_t> GetBits(uint32_t const* words, double word, double high, double low) noexcept
    {
        Bits bits{};

        return BitRange(words, word, high, low, bits) ? std::optional<uint32_t>(ReadBits(words, bits)) : std::nullopt;
    }

    _Use_decl_annotations_
    bool SetBits(uint32_t* words, double word, double high, double low, uint32_t value) noexcept
    {
        Bits bits{};

        if (!BitRange(words, word, high, low, bits))
        {
            return false;
        }

        // The message type can't be changed this way (section 5.6).
        if (bits.Word == 0 && bits.High >= 28)
        {
            return false;
        }

        WriteBits(words, bits, value);
        return true;
    }

    _Use_decl_annotations_
    std::optional<uint32_t> GetByte(uint32_t const* words, double n) noexcept
    {
        Bits bits{};

        return ByteRange(words, n, bits) ? std::optional<uint32_t>(ReadBits(words, bits)) : std::nullopt;
    }

    _Use_decl_annotations_
    bool SetByte(uint32_t* words, double n, uint32_t value) noexcept
    {
        Bits bits{};

        // Byte 0 holds the message type.
        if (!ByteRange(words, n, bits) || (bits.Word == 0 && bits.High >= 28))
        {
            return false;
        }

        WriteBits(words, bits, value);
        return true;
    }

    _Use_decl_annotations_
    bool Reset(uint32_t* words, double kind, std::optional<double> protocol) noexcept
    {
        if (!IsWholeIn(kind, 0, static_cast<double>(catalog::KindCount) - 1))
        {
            return false;
        }

        auto const& choice = ResetChoices[static_cast<size_t>(kind)];
        uint8_t layoutIndex{ choice.System };

        if (layoutIndex == NoLayout)
        {
            if (!protocol.has_value())
            {
                return false;
            }

            if (protocol.value() == static_cast<double>(Protocol::Midi1))
            {
                layoutIndex = choice.Midi1;
            }
            else if (protocol.value() == static_cast<double>(Protocol::Midi2))
            {
                layoutIndex = choice.Midi2;
            }
        }

        if (layoutIndex == NoLayout)
        {
            return false;
        }

        auto const& layout = catalog::Layouts[layoutIndex];

        for (uint32_t index = 0; index < WordsPerMessage; index++)
        {
            words[index] = layout.Reset[index];
        }

        return true;
    }

    _Use_decl_annotations_
    NoteEvent NoteEventOf(uint32_t const* words) noexcept
    {
        constexpr MessageOptions plain{};

        NoteEvent event{};
        auto const kind = KindOf(words, plain);

        auto const group = ReadField(words, Field::Group, plain);
        auto const channel = ReadField(words, Field::Channel, plain);

        if (!group.has_value() || !channel.has_value())
        {
            return event;
        }

        event.Group = static_cast<uint8_t>(group.value());
        event.Channel = static_cast<uint8_t>(channel.value());
        event.MessageProtocol = ProtocolOf(words[0]);

        if (kind == Kind::NoteOn || kind == Kind::NoteOff)
        {
            event.What = kind == Kind::NoteOn ? NoteEvent::Type::NoteOn : NoteEvent::Type::NoteOff;
            event.Note = static_cast<uint8_t>(ReadField(words, Field::Note, plain).value_or(0));
        }
        else if (kind == Kind::ControlChange)
        {
            // 120 is All Sound Off and 123 is All Notes Off.
            auto const controller = ReadField(words, Field::Controller, plain).value_or(0);

            if (controller == 120 || controller == 123)
            {
                event.What = NoteEvent::Type::AllNotesOff;
            }
        }

        return event;
    }

    _Use_decl_annotations_
    void MakeNoteOff(uint32_t* words, Protocol protocol, uint8_t group, uint8_t channel, uint8_t note) noexcept
    {
        constexpr MessageOptions plain{};

        std::fill_n(words, WordsPerMessage, 0u);

        if (!Reset(words, static_cast<double>(Kind::NoteOff), static_cast<double>(protocol)))
        {
            return;
        }

        (void)WriteField(words, Field::Group, group, plain);
        (void)WriteField(words, Field::Channel, channel, plain);
        (void)WriteField(words, Field::Note, note, plain);
    }
}
