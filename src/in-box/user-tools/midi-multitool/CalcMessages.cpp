// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Deliberately free of pch.h, WinRT and XAML, so the unit tests compile it unchanged.

#include "CalcMessages.h"
#include "CalcMidi2.h"
#include "ChannelVoiceWords.h"

#include <algorithm>
#include <format>

namespace midicalc
{
    namespace
    {
        constexpr uint32_t Midi1ChannelVoice = 0x2;
        constexpr uint8_t NoteOffStatus = 0x8;
        constexpr uint8_t NoteOnStatus = 0x9;

        std::array<uint32_t, 2> Midi2Note(_In_ uint8_t status, _In_ MessageAddress address, _In_ uint8_t note, _In_ uint8_t attributeType, _In_ uint32_t data) noexcept
        {
            std::array<uint32_t, 2> words{};
            midiapp::BuildMidi2ChannelVoice(address.Group, status, address.Channel, static_cast<uint8_t>(note & 0x7F), attributeType, data, words.data());
            return words;
        }
    }

    _Use_decl_annotations_
    uint16_t Velocity16(uint8_t velocity7) noexcept
    {
        return static_cast<uint16_t>(ScaleUpMinCenterMax(velocity7 & 0x7F, 7, 16));
    }

    _Use_decl_annotations_
    std::array<uint32_t, 2> Midi2NoteOn(MessageAddress address, uint8_t note, uint16_t velocity, uint8_t attributeType, uint16_t attribute) noexcept
    {
        return Midi2Note(NoteOnStatus, address, note, attributeType, (static_cast<uint32_t>(velocity) << 16) | attribute);
    }

    _Use_decl_annotations_
    std::array<uint32_t, 2> Midi2NoteOff(MessageAddress address, uint8_t note, uint16_t velocity) noexcept
    {
        return Midi2Note(NoteOffStatus, address, note, NoteAttributeNone, static_cast<uint32_t>(velocity) << 16);
    }

    _Use_decl_annotations_
    uint32_t Midi1UmpNoteOn(MessageAddress address, uint8_t note, uint8_t velocity) noexcept
    {
        return midiapp::BuildMidi1ChannelVoice(address.Group, NoteOnStatus, address.Channel, static_cast<uint8_t>(note & 0x7F), static_cast<uint8_t>(velocity & 0x7F));
    }

    _Use_decl_annotations_
    uint32_t Midi1UmpNoteOff(MessageAddress address, uint8_t note, uint8_t velocity) noexcept
    {
        return midiapp::BuildMidi1ChannelVoice(address.Group, NoteOffStatus, address.Channel, static_cast<uint8_t>(note & 0x7F), static_cast<uint8_t>(velocity & 0x7F));
    }

    _Use_decl_annotations_
    std::vector<uint8_t> Midi1BytesOfUmp(uint32_t word)
    {
        if ((word >> 28) != Midi1ChannelVoice)
        {
            return {};
        }

        auto const status = static_cast<uint8_t>((word >> 16) & 0xFF);
        auto const data1 = static_cast<uint8_t>((word >> 8) & 0x7F);
        auto const data2 = static_cast<uint8_t>(word & 0x7F);

        // program change and channel pressure have one data byte
        if ((status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0)
        {
            return { status, data1 };
        }

        return { status, data1, data2 };
    }

    _Use_decl_annotations_
    MidiMessage NoteOnMessage(MessageFormat format, MessageAddress address, uint8_t note, uint8_t velocity, std::optional<uint16_t> pitch79, std::wstring label)
    {
        MidiMessage message{};
        message.Label = std::move(label);

        if (format == MessageFormat::Midi2)
        {
            auto const words = pitch79
                ? Midi2NoteOn(address, note, Velocity16(velocity), NoteAttributePitch79, *pitch79)
                : Midi2NoteOn(address, note, Velocity16(velocity));
            message.Words.assign(words.begin(), words.end());
        }
        else
        {
            auto const word = Midi1UmpNoteOn(address, note, velocity);

            if (format == MessageFormat::Midi1Ump)
            {
                message.Words.push_back(word);
            }
            else
            {
                message.Bytes = Midi1BytesOfUmp(word);
            }
        }

        return message;
    }

    _Use_decl_annotations_
    MidiMessage NoteOffMessage(MessageFormat format, MessageAddress address, uint8_t note, std::wstring label)
    {
        MidiMessage message{};
        message.Label = std::move(label);
        message.Release = true;

        if (format == MessageFormat::Midi2)
        {
            auto const words = Midi2NoteOff(address, note, 0);
            message.Words.assign(words.begin(), words.end());
        }
        else
        {
            auto const word = Midi1UmpNoteOff(address, note, 0);

            if (format == MessageFormat::Midi1Ump)
            {
                message.Words.push_back(word);
            }
            else
            {
                message.Bytes = Midi1BytesOfUmp(word);
            }
        }

        return message;
    }

    _Use_decl_annotations_
    std::wstring FormatWords(std::span<uint32_t const> words)
    {
        std::wstring text{};

        for (auto const word : words)
        {
            text += std::format(L"{}{:08X}", text.empty() ? L"" : L" ", word);
        }

        return text;
    }

    _Use_decl_annotations_
    std::wstring FormatBytes(std::span<uint8_t const> bytes)
    {
        std::wstring text{};

        for (auto const value : bytes)
        {
            text += std::format(L"{}{:02X}", text.empty() ? L"" : L" ", value);
        }

        return text;
    }

    _Use_decl_annotations_
    std::wstring ScratchPadText(std::span<MidiMessage const> messages, MessageFormat format)
    {
        std::wstring text{};

        for (auto const& message : messages)
        {
            auto const data = format == MessageFormat::Midi1Bytes ? FormatBytes(message.Bytes) : FormatWords(message.Words);

            if (data.empty())
            {
                continue;
            }

            if (!message.Label.empty())
            {
                // a label is one comment line, whatever it holds
                std::wstring label{ message.Label };
                std::replace(label.begin(), label.end(), L'\n', L' ');
                std::replace(label.begin(), label.end(), L'\r', L' ');
                text += L"# " + label + L"\n";
            }

            text += data + L"\n";
        }

        return text;
    }

    namespace
    {
        // The tokens of hex text, with comments and separators gone.
        std::vector<std::wstring> HexTokens(_In_ std::wstring_view text)
        {
            std::vector<std::wstring> tokens{};
            std::wstring current{};

            auto const finish = [&]()
                {
                    if (!current.empty())
                    {
                        tokens.push_back(current);
                        current.clear();
                    }
                };

            for (size_t i = 0; i < text.size(); ++i)
            {
                auto const c = text[i];

                if (c == L'#' || (c == L'/' && i + 1 < text.size() && text[i + 1] == L'/'))
                {
                    finish();

                    while (i < text.size() && text[i] != L'\n' && text[i] != L'\r')
                    {
                        ++i;
                    }

                    continue;
                }

                if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L',' || c == L';' || c == L'\u00A0')
                {
                    finish();
                    continue;
                }

                current.push_back(c);
            }

            finish();
            return tokens;
        }

        std::optional<uint32_t> HexValue(_In_ std::wstring_view digits) noexcept
        {
            if (digits.empty() || digits.size() > 8)
            {
                return std::nullopt;
            }

            uint32_t value{ 0 };

            for (auto const c : digits)
            {
                uint32_t digit{ 0 };

                if (c >= L'0' && c <= L'9') { digit = static_cast<uint32_t>(c - L'0'); }
                else if (c >= L'a' && c <= L'f') { digit = static_cast<uint32_t>(c - L'a' + 10); }
                else if (c >= L'A' && c <= L'F') { digit = static_cast<uint32_t>(c - L'A' + 10); }
                else { return std::nullopt; }

                value = (value << 4) | digit;
            }

            return value;
        }

        std::wstring_view WithoutPrefix(_In_ std::wstring_view token) noexcept
        {
            if (token.size() > 2 && token[0] == L'0' && (token[1] == L'x' || token[1] == L'X'))
            {
                token.remove_prefix(2);
            }

            return token;
        }
    }

    _Use_decl_annotations_
    ParsedHex ParseHexBytes(std::wstring_view text)
    {
        ParsedHex parsed{};

        for (auto const& token : HexTokens(text))
        {
            auto const digits = WithoutPrefix(token);

            // one or two digits is a byte; a longer even run is several, two digits each
            if (digits.size() > 2 && digits.size() % 2 != 0)
            {
                parsed.BadToken = token;
                return parsed;
            }

            for (size_t i = 0; i < digits.size(); i += 2)
            {
                auto const value = HexValue(digits.substr(i, (std::min)(size_t{ 2 }, digits.size() - i)));

                if (!value)
                {
                    parsed.BadToken = token;
                    return parsed;
                }

                parsed.Values.push_back(*value);
            }
        }

        return parsed;
    }

    _Use_decl_annotations_
    ParsedHex ParseHexWords(std::wstring_view text)
    {
        ParsedHex parsed{};

        for (auto const& token : HexTokens(text))
        {
            auto const value = HexValue(WithoutPrefix(token));

            if (!value)
            {
                parsed.BadToken = token;
                return parsed;
            }

            parsed.Values.push_back(*value);
        }

        return parsed;
    }

    _Use_decl_annotations_
    std::optional<InputMessage> ReadInputMessage(uint32_t firstWord) noexcept
    {
        auto const type = firstWord >> 28;
        auto const status = (firstWord >> 16) & 0xFF;
        auto const note = static_cast<uint8_t>((firstWord >> 8) & 0x7F);

        // system real time, message type 1
        if (type == 0x1)
        {
            switch (status)
            {
            case 0xF8: return InputMessage{ InputKind::Clock, 0 };
            case 0xFA: return InputMessage{ InputKind::Start, 0 };
            case 0xFB: return InputMessage{ InputKind::Start, 0 };
            case 0xFC: return InputMessage{ InputKind::Stop, 0 };
            default: return std::nullopt;
            }
        }

        if (type == Midi1ChannelVoice)
        {
            auto const velocity = firstWord & 0x7F;

            if ((status & 0xF0) == 0x90)
            {
                return InputMessage{ velocity == 0 ? InputKind::NoteOff : InputKind::NoteOn, note };
            }

            if ((status & 0xF0) == 0x80)
            {
                return InputMessage{ InputKind::NoteOff, note };
            }

            return std::nullopt;
        }

        // MIDI 2.0 channel voice: a Note On is on whatever its velocity
        if (type == 0x4)
        {
            if ((status & 0xF0) == 0x90)
            {
                return InputMessage{ InputKind::NoteOn, note };
            }

            if ((status & 0xF0) == 0x80)
            {
                return InputMessage{ InputKind::NoteOff, note };
            }
        }

        return std::nullopt;
    }
}