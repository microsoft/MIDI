// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ChordClipboard.h"

#include "Harmony.h"
#include "MidiClipFile.h"

#include "ChordTheory.h"

#include <algorithm>
#include <cwctype>
#include <optional>

namespace midisequencer
{
    namespace
    {
        constexpr int64_t MaximumTick = SequenceLimits{}.MaximumTick;

        // A chord read back with no End of Clip after it lasts a 4/4 bar.
        constexpr int64_t DefaultChordLength = TicksPerQuarterNote * 4;

        // Flex Data, status bank 0, status 6: Set Chord Name (M2-104-UM 7.5.8).
        bool IsSetChordName(_In_ ClipEvent const& event) noexcept
        {
            return event.WordCount == 4 &&
                (event.Words[0] >> 28) == 0xD &&
                ((event.Words[0] >> 8) & 0xFF) == 0x00 &&
                (event.Words[0] & 0xFF) == 0x06;
        }

        // Clear Chord: chord type 0, so the chord before it ends here.
        std::array<uint32_t, 4> ClearChordMessage(_In_ uint8_t group) noexcept
        {
            return { (0xDu << 28) | (static_cast<uint32_t>(group & 0xF) << 24) | (1u << 20) | 0x06u, 0, 0, 0 };
        }

        std::vector<size_t> SortedIndices(_In_ std::vector<size_t> const& indices, _In_ size_t count)
        {
            std::vector<size_t> sorted{};
            sorted.reserve(indices.size());

            for (auto const index : indices)
            {
                if (index < count)
                {
                    sorted.push_back(index);
                }
            }

            std::sort(sorted.begin(), sorted.end());
            sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
            return sorted;
        }

        // Sorted, no overlaps, no more than MaximumPastedChords, every chord inside a sequence.
        void Finish(_Inout_ PastedChords& pasted)
        {
            std::stable_sort(pasted.Chords.begin(), pasted.Chords.end(),
                [](ChordEvent const& a, ChordEvent const& b) { return a.Tick < b.Tick; });

            std::vector<ChordEvent> kept{};
            kept.reserve(std::min(pasted.Chords.size(), MaximumPastedChords));

            for (auto chord : pasted.Chords)
            {
                if (chord.Tick < 0 || chord.Tick >= MaximumTick || kept.size() >= MaximumPastedChords)
                {
                    ++pasted.SkippedChords;
                    continue;
                }

                chord.Length = std::clamp<int64_t>(chord.Length, 1, MaximumTick - chord.Tick);
                chord.Root %= 12;

                if (chord.Bass && (*chord.Bass % 12 == chord.Root))
                {
                    chord.Bass.reset();
                }

                if (!kept.empty() && kept.back().Tick + kept.back().Length > chord.Tick)
                {
                    if (kept.back().Tick == chord.Tick)
                    {
                        kept.pop_back();
                    }
                    else
                    {
                        kept.back().Length = chord.Tick - kept.back().Tick;
                    }
                }

                kept.push_back(chord);
            }

            pasted.Chords = std::move(kept);

            int64_t end{ 0 };

            for (auto const& chord : pasted.Chords)
            {
                end = std::max(end, chord.Tick + chord.Length);
            }

            pasted.Length = std::clamp<int64_t>(std::max(pasted.Length, end), 0, MaximumTick);
            pasted.Status = pasted.Chords.empty() ? PastedChordsStatus::NoChords : PastedChordsStatus::Read;
        }

        // Cuts short, splits or takes out every chord in [start, end).
        void ClearChordTime(_Inout_ HarmonyTrack& harmony, _In_ int64_t start, _In_ int64_t end)
        {
            if (end <= start)
            {
                return;
            }

            ChordEvent gap{};
            gap.Tick = start;
            gap.Length = end - start;

            auto const index = PlaceChord(harmony, gap);

            if (index < harmony.Chords.size())
            {
                harmony.Chords.erase(harmony.Chords.begin() + static_cast<ptrdiff_t>(index));
            }
        }

        std::vector<size_t> IndicesOfTicks(_In_ HarmonyTrack const& harmony, _In_ std::vector<int64_t> const& ticks)
        {
            std::vector<size_t> indices{};

            for (size_t i = 0; i < harmony.Chords.size(); ++i)
            {
                if (std::binary_search(ticks.begin(), ticks.end(), harmony.Chords[i].Tick))
                {
                    indices.push_back(i);
                }
            }

            return indices;
        }

        bool IsSeparator(_In_ wchar_t c) noexcept
        {
            return std::iswspace(c) || c == L',' || c == L';';
        }
    }

    _Use_decl_annotations_
    CopiedChords CopyChords(HarmonyTrack const& harmony, std::vector<size_t> const& indices, ChordCopyContext const& context)
    {
        CopiedChords copied{};
        auto const selected = SortedIndices(indices, harmony.Chords.size());

        if (selected.empty())
        {
            return copied;
        }

        auto const start = harmony.Chords[selected.front()].Tick;
        auto const group = static_cast<uint8_t>(context.Group & 0x0F);

        ClipFile file{};
        file.TicksPerQuarterNote = static_cast<uint16_t>(TicksPerQuarterNote);

        uint32_t words[4]{};
        BuildSetTempo(context.BeatsPerMinute, group, words);
        file.Configuration.push_back(ClipEvent{ 0, { words[0], words[1], words[2], words[3] }, 4 });
        BuildSetTimeSignature(context.Meter, group, words);
        file.Configuration.push_back(ClipEvent{ 0, { words[0], words[1], words[2], words[3] }, 4 });

        for (size_t n = 0; n < selected.size(); ++n)
        {
            auto const& original = harmony.Chords[selected[n]];
            auto const key = KeyAt(harmony, original.Tick);

            auto chord = original;
            chord.Tick -= start;

            if (!copied.Text.empty())
            {
                copied.Text += L" | ";
            }

            copied.Text += ChordName(original, key, context.Spelling);

            std::optional<midiapp::MusicKey> musicKey{};

            if (key != nullptr)
            {
                musicKey = MusicKeyOf(*key);
            }

            auto const message = midiapp::SetChordNameMessage(ChordSymbolOf(original), musicKey ? &*musicKey : nullptr, group, std::nullopt);
            file.Events.push_back(ClipEvent{ chord.Tick, message, 4 });

            // A gap before the next chord: a Clear Chord where this one ends, and "N.C." in the text.
            auto const end = chord.Tick + chord.Length;

            if (n + 1 < selected.size() && harmony.Chords[selected[n + 1]].Tick - start > end)
            {
                file.Events.push_back(ClipEvent{ end, ClearChordMessage(group), 4 });
                copied.Text += L" | N.C.";
            }

            copied.Length = std::max(copied.Length, end);
            copied.Chords.push_back(chord);
        }

        file.EndTick = copied.Length;
        copied.ClipFile = WriteClipFile(file);
        return copied;
    }

    _Use_decl_annotations_
    PastedChords ReadChordsClipFile(std::span<uint8_t const> bytes)
    {
        PastedChords pasted{};

        if (bytes.size() > MaximumChordClipboardBytes)
        {
            pasted.Status = PastedChordsStatus::TooLarge;
            return pasted;
        }

        ClipFile file{};
        auto const read = ReadClipFile(bytes, file);

        if (read.Status == ClipFileReadStatus::NotAClipFile)
        {
            return pasted;
        }

        if (read.Status == ClipFileReadStatus::TooMuchData)
        {
            pasted.Status = PastedChordsStatus::TooLarge;
            return pasted;
        }

        pasted.Truncated = read.Truncated;

        auto const ticksPerQuarterNote = std::max<int64_t>(1, file.TicksPerQuarterNote);
        auto const scale = [ticksPerQuarterNote](int64_t tick) noexcept
        {
            // Ticks in a file are at most a few million 20-bit deltas, so this can't overflow.
            return std::clamp<int64_t>(tick, 0, int64_t{ 1 } << 42) * TicksPerQuarterNote / ticksPerQuarterNote;
        };

        std::optional<ChordEvent> open{};

        auto const close = [&pasted, &open](int64_t tick)
        {
            if (open && tick > open->Tick)
            {
                open->Length = tick - open->Tick;
                pasted.Chords.push_back(*open);
            }

            open.reset();
        };

        for (auto const& event : file.Events)
        {
            if (!IsSetChordName(event))
            {
                continue;
            }

            auto const tick = scale(event.Tick);
            close(tick);

            if (pasted.Chords.size() > MaximumPastedChords)
            {
                ++pasted.SkippedChords;
                continue;
            }

            auto parsed = midiapp::ChordFromSetChordName(event.Words.data());
            auto approximated{ false };

            if (!parsed)
            {
                // Alterations this app has no chord type for: the chord without them.
                auto words = event.Words;
                words[1] &= 0xFFFF0000;
                words[2] &= 0x0000FFFF;
                parsed = midiapp::ChordFromSetChordName(words.data());
                approximated = parsed.has_value();
            }

            if (!parsed)
            {
                // A pedal chord, or a tonic or type this app can't read.
                ++pasted.SkippedChords;
                continue;
            }

            if (parsed->NoChord)
            {
                continue;
            }

            // A bass chord (a polychord) is dropped; the bass note is kept.
            if (((event.Words[3] >> 16) & 0xFF) != 0)
            {
                approximated = true;
            }

            if (approximated)
            {
                ++pasted.ApproximatedChords;
            }

            ChordEvent chord{};
            chord.Tick = tick;
            chord.Root = parsed->Chord.Root;
            chord.Type = parsed->Chord.Type;
            chord.Bass = parsed->Chord.Bass;
            open = chord;
        }

        auto const end = scale(file.EndTick);

        if (open)
        {
            close(end > open->Tick ? end : open->Tick + DefaultChordLength);
        }

        pasted.Length = end;
        Finish(pasted);
        return pasted;
    }

    _Use_decl_annotations_
    PastedChords ReadChordsText(std::wstring_view text, int64_t barTicks)
    {
        PastedChords pasted{};

        if (text.size() > MaximumChordTextLength)
        {
            pasted.Status = PastedChordsStatus::TooLarge;
            return pasted;
        }

        auto const bar = std::clamp<int64_t>(barTicks, 1, TicksPerQuarterNote * 64);
        auto const hasBars = text.find(L'|') != std::wstring_view::npos;

        // The bars: the text between "|"s, or each word its own bar.
        std::vector<std::vector<std::wstring_view>> bars{};
        std::vector<std::wstring_view> words{};
        size_t wordCount{ 0 };

        auto const endBar = [&bars, &words]()
        {
            if (!words.empty())
            {
                bars.push_back(std::move(words));
                words = {};
            }
        };

        size_t at{ 0 };

        while (at < text.size())
        {
            auto const c = text[at];

            if (c == L'|')
            {
                endBar();
                ++at;
                continue;
            }

            if (IsSeparator(c))
            {
                ++at;
                continue;
            }

            auto end = at;

            while (end < text.size() && text[end] != L'|' && !IsSeparator(text[end]))
            {
                ++end;
            }

            // Repeat signs on a bar line ("|:", ":|") aren't words.
            auto word = text.substr(at, end - at);

            while (!word.empty() && word.front() == L':')
            {
                word.remove_prefix(1);
            }

            while (!word.empty() && word.back() == L':')
            {
                word.remove_suffix(1);
            }

            if (!word.empty())
            {
                words.push_back(word);
                ++wordCount;

                if (!hasBars)
                {
                    endBar();
                }
            }

            at = end;

            if (wordCount > MaximumPastedChords * 4)
            {
                pasted.Truncated = true;
                break;
            }
        }

        endBar();

        if (wordCount == 0)
        {
            pasted.Status = PastedChordsStatus::NoChords;
            return pasted;
        }

        size_t understood{ 0 };
        int64_t tick{ 0 };
        std::optional<ChordEvent> previous{};

        for (auto const& barWords : bars)
        {
            // Words that aren't chords take no time.
            std::vector<std::optional<ChordEvent>> slots{};

            for (auto const word : barWords)
            {
                if (word == L"%")
                {
                    ++understood;
                    slots.push_back(previous);
                    continue;
                }

                auto const parsed = ParseChordName(word);

                if (!parsed)
                {
                    ++pasted.SkippedChords;
                    continue;
                }

                ++understood;

                if (parsed->NoChord)
                {
                    previous.reset();
                    slots.push_back(std::nullopt);
                }
                else
                {
                    previous = parsed->Chord;
                    slots.push_back(parsed->Chord);
                }
            }

            if (slots.empty())
            {
                continue;
            }

            auto const share = std::max<int64_t>(1, bar / static_cast<int64_t>(slots.size()));

            for (size_t i = 0; i < slots.size(); ++i)
            {
                auto const length = i + 1 == slots.size() ? bar - share * static_cast<int64_t>(i) : share;

                if (slots[i])
                {
                    auto chord = *slots[i];
                    chord.Tick = tick;
                    chord.Length = std::max<int64_t>(1, length);
                    pasted.Chords.push_back(chord);
                }

                tick += std::max<int64_t>(1, length);
            }

            if (tick >= MaximumTick)
            {
                pasted.Truncated = true;
                break;
            }
        }

        if (understood * 2 < wordCount)
        {
            pasted = PastedChords{};
            return pasted;
        }

        pasted.Length = tick;
        Finish(pasted);
        return pasted;
    }

    _Use_decl_annotations_
    std::vector<size_t> ChordsTouching(HarmonyTrack const& harmony, int64_t from, int64_t to)
    {
        auto const start = std::min(from, to);
        auto const end = std::max(from, to);
        std::vector<size_t> indices{};

        for (size_t i = 0; i < harmony.Chords.size(); ++i)
        {
            auto const& chord = harmony.Chords[i];
            auto const chordEnd = chord.Tick + chord.Length;
            auto const touches = start == end ? (chord.Tick <= start && start < chordEnd) : (chord.Tick < end && chordEnd > start);

            if (touches)
            {
                indices.push_back(i);
            }
        }

        return indices;
    }

    _Use_decl_annotations_
    void DeleteChords(HarmonyTrack& harmony, std::vector<size_t> const& indices)
    {
        auto const selected = SortedIndices(indices, harmony.Chords.size());

        for (auto i = selected.size(); i-- > 0;)
        {
            harmony.Chords.erase(harmony.Chords.begin() + static_cast<ptrdiff_t>(selected[i]));
        }
    }

    _Use_decl_annotations_
    std::vector<size_t> PasteChords(HarmonyTrack& harmony, std::vector<ChordEvent> const& chords, int64_t length, int64_t tick)
    {
        auto const at = std::clamp<int64_t>(tick, 0, MaximumTick - 1);

        HarmonyTrack placed{};

        for (auto chord : chords)
        {
            if (chord.Tick < 0 || chord.Tick >= MaximumTick - at)
            {
                continue;
            }

            chord.Tick += at;
            placed.Chords.push_back(chord);
        }

        NormalizeHarmony(placed);

        if (placed.Chords.empty())
        {
            return {};
        }

        auto end = at + std::clamp<int64_t>(length, 0, MaximumTick - at);

        for (auto const& chord : placed.Chords)
        {
            end = std::max(end, chord.Tick + chord.Length);
        }

        ClearChordTime(harmony, at, end);

        std::vector<int64_t> ticks{};

        for (auto const& chord : placed.Chords)
        {
            PlaceChord(harmony, chord);
            ticks.push_back(chord.Tick);
        }

        NormalizeHarmony(harmony);
        return IndicesOfTicks(harmony, ticks);
    }

    _Use_decl_annotations_
    std::vector<size_t> MoveChords(HarmonyTrack& harmony, std::vector<size_t> const& indices, int64_t ticks)
    {
        auto const selected = SortedIndices(indices, harmony.Chords.size());

        if (selected.empty())
        {
            return {};
        }

        // No further left than the start, and no further right than the end of a sequence.
        auto const first = harmony.Chords[selected.front()].Tick;
        auto const last = harmony.Chords[selected.back()].Tick;
        auto const delta = std::clamp<int64_t>(ticks, -first, MaximumTick - 1 - last);

        std::vector<ChordEvent> moved{};
        moved.reserve(selected.size());

        for (auto const index : selected)
        {
            auto chord = harmony.Chords[index];
            chord.Tick += delta;
            moved.push_back(chord);
        }

        DeleteChords(harmony, selected);

        std::vector<int64_t> movedTicks{};

        for (auto const& chord : moved)
        {
            PlaceChord(harmony, chord);
            movedTicks.push_back(chord.Tick);
        }

        NormalizeHarmony(harmony);
        return IndicesOfTicks(harmony, movedTicks);
    }
}
