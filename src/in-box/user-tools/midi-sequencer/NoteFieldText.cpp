// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "NoteFieldText.h"

#include <algorithm>
#include <cwctype>

#include "MiddleC.h"
#include "NoteNames.h"

namespace midisequencer
{
    namespace
    {
        std::wstring_view Trim(_In_ std::wstring_view text) noexcept
        {
            auto const first = text.find_first_not_of(L" \t");

            if (first == std::wstring_view::npos)
            {
                return {};
            }

            return text.substr(first, text.find_last_not_of(L" \t") - first + 1);
        }

        std::wstring Lower(_In_ std::wstring_view text)
        {
            std::wstring lower{ text };
            std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            return lower;
        }

        std::optional<int32_t> Digits(_In_ std::wstring_view text) noexcept
        {
            if (text.empty() || text.size() > 3)
            {
                return std::nullopt;
            }

            int32_t value{ 0 };

            for (auto const c : text)
            {
                if (c < L'0' || c > L'9')
                {
                    return std::nullopt;
                }

                value = value * 10 + (c - L'0');
            }

            return value;
        }

        DrumName const* NamedDrum(_In_ uint8_t number, _In_ std::vector<DrumName> const& drumNames) noexcept
        {
            auto const found = std::find_if(drumNames.begin(), drumNames.end(), [number](DrumName const& drum) { return drum.Number == number; });
            return found == drumNames.end() || found->Name.empty() ? nullptr : &*found;
        }

        int32_t WhiteKeysBefore(_In_ int32_t first, _In_ int32_t note) noexcept
        {
            int32_t count{ 0 };

            for (auto n = first; n < note; ++n)
            {
                count += IsBlackPianoKey(n) ? 0 : 1;
            }

            return count;
        }

        constexpr float BlackShare = 0.62f;
        constexpr float BlackWidth = 0.6f;
    }

    _Use_decl_annotations_
    DrumGroup GeneralMidiDrumGroup(uint8_t number) noexcept
    {
        switch (number)
        {
        case 35: case 36: case 37: case 38: case 39: case 40:
            return DrumGroup::KicksAndSnares;

        case 42: case 44: case 46:
            return DrumGroup::HiHats;

        case 41: case 43: case 45: case 47: case 48: case 50:
            return DrumGroup::Toms;

        case 49: case 51: case 52: case 53: case 55: case 57: case 59:
            return DrumGroup::Cymbals;

        default:
            return DrumGroup::Percussion;
        }
    }

    _Use_decl_annotations_
    std::wstring NoteFieldName(uint8_t number, bool drums, std::vector<DrumName> const& drumNames, NoteSpelling spelling)
    {
        number = std::min<uint8_t>(number, 127);

        if (drums)
        {
            if (auto const drum = NamedDrum(number, drumNames); drum != nullptr)
            {
                return drum->Name;
            }
        }

        return PlainNoteName(static_cast<uint8_t>(number % 12), spelling) + std::to_wstring(midiapp::middlec::NoteOctave(number));
    }

    _Use_decl_annotations_
    std::wstring NoteFieldText(uint8_t number, bool drums, std::vector<DrumName> const& drumNames, NoteSpelling spelling)
    {
        number = std::min<uint8_t>(number, 127);
        return NoteFieldName(number, drums, drumNames, spelling) + L" " + std::to_wstring(number);
    }

    _Use_decl_annotations_
    std::optional<uint8_t> ParseNoteField(std::wstring_view text, bool drums, std::vector<DrumName> const& drumNames)
    {
        text = Trim(text);

        if (text.empty() || text.size() > 200)
        {
            return std::nullopt;
        }

        auto const lower = Lower(text);

        // A drum's whole name first, since some end in a number: "Crash cymbal 2".
        if (drums)
        {
            for (auto const& drum : drumNames)
            {
                if (!drum.Name.empty() && Lower(drum.Name) == lower)
                {
                    return drum.Number;
                }
            }
        }

        // What the field shows, "E2 52" or "Side stick 37": the number at the end wins.
        if (auto const space = text.find_last_of(L" \t"); space != std::wstring_view::npos)
        {
            auto const number = Digits(text.substr(space + 1));
            auto const head = Trim(text.substr(0, space));

            if (number.has_value() && *number <= 127 && !head.empty() &&
                (midiapp::ParseNoteNumber(head, midiapp::middlec::LowestOctave()).has_value() || (drums && !FindDrums(head, drumNames).empty())))
            {
                return static_cast<uint8_t>(*number);
            }
        }

        // A number, or a name: "52", "E2", "c#3", "Db3", "E2 (52)".
        if (auto const number = midiapp::ParseNoteNumber(text, midiapp::middlec::LowestOctave()); number.has_value())
        {
            return static_cast<uint8_t>(*number);
        }

        if (drums)
        {
            if (auto const found = FindDrums(text, drumNames); !found.empty())
            {
                return found.front();
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> FindDrums(std::wstring_view text, std::vector<DrumName> const& drumNames)
    {
        std::vector<DrumName const*> named{};

        for (auto const& drum : drumNames)
        {
            if (!drum.Name.empty() && drum.Number <= 127)
            {
                named.push_back(&drum);
            }
        }

        std::sort(named.begin(), named.end(), [](DrumName const* a, DrumName const* b) { return a->Number < b->Number; });

        text = Trim(text);
        std::vector<uint8_t> found{};

        if (text.empty())
        {
            for (auto const drum : named)
            {
                found.push_back(drum->Number);
            }

            return found;
        }

        if (auto const number = Digits(text); number.has_value())
        {
            for (auto const drum : named)
            {
                if (drum->Number == *number)
                {
                    found.push_back(drum->Number);
                }
            }

            return found;
        }

        auto const lower = Lower(text);
        std::vector<uint8_t> byWord{};

        for (auto const drum : named)
        {
            auto const name = Lower(drum->Name);

            if (name.starts_with(lower))
            {
                found.push_back(drum->Number);
                continue;
            }

            for (size_t at = name.find_first_of(L" -"); at != std::wstring::npos; at = name.find_first_of(L" -", at + 1))
            {
                if (std::wstring_view{ name }.substr(at + 1).starts_with(lower))
                {
                    byWord.push_back(drum->Number);
                    break;
                }
            }
        }

        found.insert(found.end(), byWord.begin(), byWord.end());
        return found;
    }

    _Use_decl_annotations_
    uint8_t MoveNote(uint8_t number, int32_t semitones) noexcept
    {
        return static_cast<uint8_t>(std::clamp(static_cast<int32_t>(number) + semitones, 0, 127));
    }

    _Use_decl_annotations_
    std::optional<HeardNote> NoteOnIn(uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            return std::nullopt;
        }

        auto const first = words[0];
        auto const type = first >> 28;

        if (((first >> 20) & 0x0F) != 0x9)
        {
            return std::nullopt;
        }

        HeardNote heard{};
        heard.Group = static_cast<uint8_t>((first >> 24) & 0x0F);
        heard.Channel = static_cast<uint8_t>((first >> 16) & 0x0F);
        heard.Number = static_cast<uint8_t>((first >> 8) & 0x7F);

        // A MIDI 1.0 note-on with no velocity is a note-off. In MIDI 2.0 it's still a note-on.
        if (type == 0x2 && (first & 0x7F) > 0)
        {
            return heard;
        }

        if (type == 0x4 && wordCount >= 2)
        {
            return heard;
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::optional<HeardNote> NoteOffIn(uint32_t const* words, uint8_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            return std::nullopt;
        }

        auto const first = words[0];
        auto const type = first >> 28;
        auto const status = (first >> 20) & 0x0F;

        if ((type != 0x2 && !(type == 0x4 && wordCount >= 2)) || (status != 0x8 && status != 0x9))
        {
            return std::nullopt;
        }

        if (status == 0x9 && !(type == 0x2 && (first & 0x7F) == 0))
        {
            return std::nullopt;
        }

        HeardNote heard{};
        heard.Group = static_cast<uint8_t>((first >> 24) & 0x0F);
        heard.Channel = static_cast<uint8_t>((first >> 16) & 0x0F);
        heard.Number = static_cast<uint8_t>((first >> 8) & 0x7F);
        return heard;
    }

    _Use_decl_annotations_
    uint8_t PickerFirstNote(uint8_t note) noexcept
    {
        return static_cast<uint8_t>(std::min<int32_t>(note, 127) / 12 * 12);
    }

    _Use_decl_annotations_
    uint8_t PickerLastNote(uint8_t first) noexcept
    {
        return static_cast<uint8_t>(std::min(static_cast<int32_t>(first) + 23, 127));
    }

    _Use_decl_annotations_
    bool IsBlackPianoKey(int32_t note) noexcept
    {
        switch (((note % 12) + 12) % 12)
        {
        case 1:
        case 3:
        case 6:
        case 8:
        case 10:
            return true;

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    KeyBox PianoKeyBox(uint8_t first, uint8_t last, float width, float height, uint8_t note) noexcept
    {
        auto const whites = WhiteKeysBefore(first, static_cast<int32_t>(last) + 1);

        if (whites <= 0 || width <= 0 || note < first || note > last)
        {
            return {};
        }

        auto const whiteWidth = width / static_cast<float>(whites);
        auto const before = static_cast<float>(WhiteKeysBefore(first, note)) * whiteWidth;

        if (IsBlackPianoKey(note))
        {
            auto const blackWidth = whiteWidth * BlackWidth;
            return KeyBox{ before - blackWidth / 2.0f, 0, blackWidth, height * BlackShare, true };
        }

        return KeyBox{ before, 0, whiteWidth, height, false };
    }

    _Use_decl_annotations_
    int32_t PianoKeyAt(uint8_t first, uint8_t last, float width, float height, float x, float y) noexcept
    {
        if (x < 0 || y < 0 || x > width || y > height || first > last)
        {
            return -1;
        }

        // The black keys sit on top of the white ones.
        for (auto n = static_cast<int32_t>(first); n <= static_cast<int32_t>(last); ++n)
        {
            if (IsBlackPianoKey(n))
            {
                auto const box = PianoKeyBox(first, last, width, height, static_cast<uint8_t>(n));

                if (x >= box.X && x <= box.X + box.Width && y <= box.Height)
                {
                    return n;
                }
            }
        }

        for (auto n = static_cast<int32_t>(first); n <= static_cast<int32_t>(last); ++n)
        {
            if (!IsBlackPianoKey(n))
            {
                auto const box = PianoKeyBox(first, last, width, height, static_cast<uint8_t>(n));

                if (x >= box.X && x < box.X + box.Width + 0.01f)
                {
                    return n;
                }
            }
        }

        return -1;
    }
}
