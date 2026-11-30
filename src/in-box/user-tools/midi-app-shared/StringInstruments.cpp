// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Deliberately free of pch.h, WinRT and XAML, so the unit tests compile it unchanged.

#include "StringInstruments.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <limits>

namespace midiapp
{
    namespace
    {
        // The same open notes as the Windows MIDI Glass fretboard's tunings, plus the bowed
        // strings. A ukulele's top string is tuned high, so its lowest note is the C on the third.
        constexpr std::array<StringTuningInfo, StringTuningCount> Tunings{ {
            { StringTuning::GuitarStandard, { 64, 59, 55, 50, 45, 40 }, 6, -1, 0, true, { L"e", L"B", L"G", L"D", L"A", L"E" }, L"TuningGuitarStandard" },
            { StringTuning::GuitarDropD, { 64, 59, 55, 50, 45, 38 }, 6, -1, 0, true, { L"e", L"B", L"G", L"D", L"A", L"D" }, L"TuningGuitarDropD" },
            { StringTuning::GuitarHalfStepDown, { 63, 58, 54, 49, 44, 39 }, 6, -1, 0, true, { L"eb", L"Bb", L"Gb", L"Db", L"Ab", L"Eb" }, L"TuningGuitarHalfStepDown" },
            { StringTuning::GuitarWholeStepDown, { 62, 57, 53, 48, 43, 38 }, 6, -1, 0, true, { L"d", L"A", L"F", L"C", L"G", L"D" }, L"TuningGuitarWholeStepDown" },
            { StringTuning::GuitarDadgad, { 62, 57, 55, 50, 45, 38 }, 6, -1, 0, true, { L"d", L"A", L"G", L"D", L"A", L"D" }, L"TuningGuitarDadgad" },
            { StringTuning::GuitarOpenG, { 62, 59, 55, 50, 43, 38 }, 6, -1, 0, true, { L"d", L"B", L"G", L"D", L"G", L"D" }, L"TuningGuitarOpenG" },
            { StringTuning::GuitarOpenD, { 62, 57, 54, 50, 45, 38 }, 6, -1, 0, true, { L"d", L"A", L"F#", L"D", L"A", L"D" }, L"TuningGuitarOpenD" },
            { StringTuning::GuitarOpenE, { 64, 59, 56, 52, 47, 40 }, 6, -1, 0, true, { L"e", L"B", L"G#", L"E", L"B", L"E" }, L"TuningGuitarOpenE" },
            { StringTuning::GuitarSevenString, { 64, 59, 55, 50, 45, 40, 35 }, 7, -1, 0, true, { L"e", L"B", L"G", L"D", L"A", L"E", L"B" }, L"TuningGuitarSevenString" },
            { StringTuning::Bass, { 43, 38, 33, 28 }, 4, -1, 0, true, { L"G", L"D", L"A", L"E" }, L"TuningBass" },
            { StringTuning::BassFiveString, { 43, 38, 33, 28, 23 }, 5, -1, 0, true, { L"G", L"D", L"A", L"E", L"B" }, L"TuningBassFiveString" },
            { StringTuning::Ukulele, { 69, 64, 60, 67 }, 4, -1, 0, true, { L"A", L"E", L"C", L"G" }, L"TuningUkulele" },
            { StringTuning::UkuleleBaritone, { 64, 59, 55, 50 }, 4, -1, 0, true, { L"E", L"B", L"G", L"D" }, L"TuningUkuleleBaritone" },
            { StringTuning::Mandolin, { 76, 69, 62, 55 }, 4, -1, 0, true, { L"E", L"A", L"D", L"G" }, L"TuningMandolin" },
            { StringTuning::Banjo, { 62, 59, 55, 50, 67 }, 5, 4, 5, true, { L"d", L"B", L"G", L"D", L"g" }, L"TuningBanjo" },
            { StringTuning::Violin, { 76, 69, 62, 55 }, 4, -1, 0, false, { L"E", L"A", L"D", L"G" }, L"TuningViolin" },
            { StringTuning::Viola, { 69, 62, 55, 48 }, 4, -1, 0, false, { L"A", L"D", L"G", L"C" }, L"TuningViola" },
            { StringTuning::Cello, { 57, 50, 43, 36 }, 4, -1, 0, false, { L"A", L"D", L"G", L"C" }, L"TuningCello" },
        } };

        // Where the fingers go: within this many frets of each other.
        constexpr int32_t HandSpan = 4;

        // How far up the neck shapes are looked for.
        constexpr int32_t HighestWindow = 12;

        bool Contains(_In_ std::span<uint8_t const> values, _In_ uint8_t value) noexcept
        {
            return std::find(values.begin(), values.end(), value) != values.end();
        }

        // a line of tab: where its frets start, or nothing when it isn't a string
        std::optional<size_t> TabBodyStart(_In_ std::wstring_view line) noexcept
        {
            size_t start{ 0 };

            while (start < line.size() && (line[start] == L' ' || line[start] == L'\t'))
            {
                ++start;
            }

            // a string's name: a letter, then a sharp or flat
            auto position = start;

            if (position < line.size() && std::iswalpha(line[position]) && line[position] != L'x' && line[position] != L'X')
            {
                ++position;

                while (position < line.size() && (line[position] == L'#' || line[position] == L'b' || line[position] == L'\u266F' || line[position] == L'\u266D'))
                {
                    ++position;
                }

                while (position < line.size() && line[position] == L' ')
                {
                    ++position;
                }
            }

            if (position < line.size() && (line[position] == L'|' || line[position] == L':'))
            {
                ++position;
            }

            auto const body = line.substr(position);
            auto const dashes = std::count(body.begin(), body.end(), L'-');

            if (dashes < 2)
            {
                return std::nullopt;
            }

            for (auto const c : body)
            {
                if (!(std::iswdigit(c) || c == L'-' || c == L'|' || c == L' ' || c == L'x' || c == L'X' || c == L'h' || c == L'p' ||
                    c == L'b' || c == L'r' || c == L'/' || c == L'\\' || c == L'~' || c == L'(' || c == L')' || c == L'.' ||
                    c == L'*' || c == L'<' || c == L'>' || c == L's' || c == L'^' || c == L'v' || c == L'\r' || c == L'\t'))
                {
                    return std::nullopt;
                }
            }

            return position;
        }
    }

    std::span<StringTuningInfo const> StringTunings() noexcept
    {
        return Tunings;
    }

    _Use_decl_annotations_
    StringTuningInfo const& TuningInfo(StringTuning tuning) noexcept
    {
        auto const index = static_cast<size_t>(tuning);
        return Tunings[index < Tunings.size() ? index : 0];
    }

    _Use_decl_annotations_
    std::optional<uint8_t> FretNote(StringTuningInfo const& tuning, size_t string, int32_t fret, int32_t capo) noexcept
    {
        if (string >= tuning.Count || fret < 0 || capo < 0)
        {
            return std::nullopt;
        }

        auto note = static_cast<int32_t>(tuning.Notes[string]);
        auto position = fret + capo;

        // a short string starts partway up: its open note is at its start, and the frets below
        // aren't there
        if (static_cast<int32_t>(string) == tuning.ShortString)
        {
            if (position == 0 || (fret == 0 && position <= tuning.ShortStart))
            {
                position = 0;
            }
            else if (position <= tuning.ShortStart)
            {
                return std::nullopt;
            }
            else
            {
                position -= tuning.ShortStart;
            }
        }

        note += position;
        return note <= 127 ? std::optional<uint8_t>{ static_cast<uint8_t>(note) } : std::nullopt;
    }

    int32_t Voicing::LowestFret() const noexcept
    {
        int32_t lowest{ 0 };

        for (size_t i = 0; i < Count; ++i)
        {
            if (Frets[i] > 0 && (lowest == 0 || Frets[i] < lowest))
            {
                lowest = Frets[i];
            }
        }

        return lowest;
    }

    int32_t Voicing::HighestFret() const noexcept
    {
        int32_t highest{ 0 };

        for (size_t i = 0; i < Count; ++i)
        {
            highest = (std::max)(highest, static_cast<int32_t>(Frets[i]));
        }

        return highest;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> VoicingNotes(StringTuningInfo const& tuning, Voicing const& voicing, int32_t capo)
    {
        std::vector<uint8_t> notes{};

        for (size_t i = 0; i < voicing.Count && i < tuning.Count; ++i)
        {
            if (voicing.Frets[i] < 0)
            {
                continue;
            }

            if (auto const note = FretNote(tuning, i, voicing.Frets[i], capo))
            {
                notes.push_back(*note);
            }
        }

        std::sort(notes.begin(), notes.end());
        return notes;
    }

    _Use_decl_annotations_
    std::vector<Voicing> ChordVoicings(StringTuningInfo const& tuning, std::span<uint8_t const> pitchClasses, uint8_t bass, int32_t capo, size_t maximum)
    {
        struct Scored
        {
            Voicing Shape{};
            int32_t Score{ 0 };
        };

        std::vector<Scored> found{};

        if (pitchClasses.empty() || tuning.Count == 0)
        {
            return {};
        }

        std::vector<uint8_t> wanted(pitchClasses.begin(), pitchClasses.end());
        std::sort(wanted.begin(), wanted.end());
        wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());

        // a big chord can leave out its fifth, the note above the bass by seven semitones
        auto const optional = static_cast<uint8_t>((bass + 7) % 12);
        auto const canSkipFifth = wanted.size() >= 5 && Contains(wanted, optional) && optional != bass;
        auto const strings = static_cast<size_t>(tuning.Count);
        auto const leastSounding = (std::min)(strings, (std::max)(wanted.size() - (canSkipFifth ? 1 : 0), size_t{ 3 }));

        for (int32_t window = 0; window <= HighestWindow; ++window)
        {
            auto const from = (std::max)(1, window);
            auto const to = window + HandSpan - 1;

            // each string's choices: not played, open, or a fret in the window with a chord note
            std::array<std::vector<int8_t>, MaximumStrings> choices{};

            for (size_t s = 0; s < strings; ++s)
            {
                choices[s].push_back(-1);

                if (auto const open = FretNote(tuning, s, 0, capo); open && Contains(wanted, static_cast<uint8_t>(*open % 12)))
                {
                    choices[s].push_back(0);
                }

                for (int32_t fret = from; fret <= to; ++fret)
                {
                    if (auto const note = FretNote(tuning, s, fret, capo); note && Contains(wanted, static_cast<uint8_t>(*note % 12)))
                    {
                        choices[s].push_back(static_cast<int8_t>(fret));
                    }
                }
            }

            Voicing current{};
            current.Count = static_cast<uint8_t>(strings);

            auto consider = [&]()
                {
                    // strings left out only at the low end, the end of the list
                    size_t sounding{ 0 };
                    bool mutedSeen{ false };

                    for (size_t s = 0; s < strings; ++s)
                    {
                        if (current.Frets[s] < 0)
                        {
                            mutedSeen = true;
                        }
                        else if (mutedSeen)
                        {
                            return;
                        }
                        else
                        {
                            ++sounding;
                        }
                    }

                    if (sounding < leastSounding)
                    {
                        return;
                    }

                    auto const notes = VoicingNotes(tuning, current, capo);

                    if (notes.empty() || notes.front() % 12 != bass % 12)
                    {
                        return;
                    }

                    for (auto const pitchClass : wanted)
                    {
                        auto const there = std::any_of(notes.begin(), notes.end(), [&](uint8_t n) { return n % 12 == pitchClass; });

                        if (!there && !(canSkipFifth && pitchClass == optional))
                        {
                            return;
                        }
                    }

                    // fingers: one for each fretted string, but a barre across the lowest fret is one
                    auto const lowest = current.LowestFret();
                    int32_t fingers{ 0 };
                    int32_t onLowest{ 0 };
                    int32_t opens{ 0 };

                    for (size_t s = 0; s < strings; ++s)
                    {
                        auto const fret = current.Frets[s];

                        if (fret == 0)
                        {
                            ++opens;
                        }
                        else if (fret > 0 && fret == lowest)
                        {
                            ++onLowest;
                        }
                        else if (fret > 0)
                        {
                            ++fingers;
                        }
                    }

                    fingers += onLowest > 0 ? 1 : 0;

                    if (fingers > 4)
                    {
                        return;
                    }

                    auto const highest = current.HighestFret();

                    if (lowest > 0 && highest - lowest >= HandSpan)
                    {
                        return;
                    }

                    auto const score = lowest * 10 + fingers * 3 - opens * 2 + static_cast<int32_t>(strings - sounding);

                    for (auto const& other : found)
                    {
                        if (other.Shape == current)
                        {
                            return;
                        }
                    }

                    found.push_back({ current, score });
                };

            // every combination of the strings' choices
            std::array<size_t, MaximumStrings> pick{};

            while (true)
            {
                for (size_t s = 0; s < strings; ++s)
                {
                    current.Frets[s] = choices[s][pick[s]];
                }

                consider();

                size_t s = 0;

                while (s < strings && ++pick[s] == choices[s].size())
                {
                    pick[s] = 0;
                    ++s;
                }

                if (s == strings)
                {
                    break;
                }
            }
        }

        std::stable_sort(found.begin(), found.end(), [](Scored const& a, Scored const& b) { return a.Score < b.Score; });

        std::vector<Voicing> voicings{};

        for (auto const& entry : found)
        {
            if (voicings.size() >= maximum)
            {
                break;
            }

            voicings.push_back(entry.Shape);
        }

        return voicings;
    }

    _Use_decl_annotations_
    std::wstring VoicingTab(StringTuningInfo const& tuning, Voicing const& voicing)
    {
        size_t nameWidth{ 1 };

        for (size_t s = 0; s < tuning.Count; ++s)
        {
            nameWidth = (std::max)(nameWidth, tuning.TabNames[s].size());
        }

        std::wstring text{};

        for (size_t s = 0; s < tuning.Count; ++s)
        {
            std::wstring name{ tuning.TabNames[s] };
            name.resize(nameWidth, L' ');

            auto const fret = s < voicing.Count ? voicing.Frets[s] : -1;
            auto token = fret < 0 ? std::wstring{ L"x" } : std::to_wstring(fret);

            if (token.size() < 2)
            {
                token.insert(token.begin(), L'-');
            }

            text += name + L"|--" + token + L"--|\n";
        }

        return text;
    }

    _Use_decl_annotations_
    ParsedTab ParseTab(std::wstring_view text, StringTuningInfo const& tuning, int32_t capo)
    {
        ParsedTab parsed{};

        // the string lines, in order, each with where its frets start
        std::vector<std::pair<std::wstring_view, size_t>> lines{};
        size_t start{ 0 };

        while (start <= text.size())
        {
            // a XAML TextBox ends its lines with \r alone, a file with \n or \r\n
            auto end = text.find_first_of(L"\r\n", start);

            if (end == std::wstring_view::npos)
            {
                end = text.size();
            }

            auto const line = text.substr(start, end - start);

            if (auto const body = TabBodyStart(line))
            {
                lines.emplace_back(line, *body);
            }

            start = end + 1;

            if (end < text.size() && text[end] == L'\r' && start < text.size() && text[start] == L'\n')
            {
                ++start;
            }
        }

        if (lines.empty())
        {
            parsed.WrongStringCount = std::numeric_limits<size_t>::max();
            return parsed;
        }

        if (lines.size() % tuning.Count != 0)
        {
            parsed.WrongStringCount = lines.size();
            return parsed;
        }

        // each group of as many lines as strings is one stretch of tab
        for (size_t first = 0; first < lines.size(); first += tuning.Count)
        {
            size_t width{ 0 };

            for (size_t s = 0; s < tuning.Count; ++s)
            {
                width = (std::max)(width, lines[first + s].first.size() - lines[first + s].second);
            }

            std::vector<size_t> skipTo(tuning.Count, 0);

            for (size_t column = 0; column < width; ++column)
            {
                std::vector<uint8_t> notes{};

                for (size_t s = 0; s < tuning.Count; ++s)
                {
                    auto const& [line, body] = lines[first + s];
                    auto const at = body + column;

                    if (column < skipTo[s] || at >= line.size() || !std::iswdigit(line[at]))
                    {
                        continue;
                    }

                    // a fret right after another digit was read with it
                    if (column > 0 && at > body && std::iswdigit(line[at - 1]))
                    {
                        continue;
                    }

                    int32_t fret = line[at] - L'0';

                    if (at + 1 < line.size() && std::iswdigit(line[at + 1]))
                    {
                        fret = fret * 10 + (line[at + 1] - L'0');
                        skipTo[s] = column + 2;
                    }

                    if (auto const note = FretNote(tuning, s, fret, capo))
                    {
                        notes.push_back(*note);
                    }
                }

                if (!notes.empty())
                {
                    std::sort(notes.begin(), notes.end());
                    parsed.Columns.push_back(std::move(notes));
                }
            }
        }

        return parsed;
    }

    _Use_decl_annotations_
    double FretDistance(double scaleLength, int32_t fret) noexcept
    {
        return scaleLength * (1.0 - std::pow(2.0, -static_cast<double>(fret) / 12.0));
    }
}
