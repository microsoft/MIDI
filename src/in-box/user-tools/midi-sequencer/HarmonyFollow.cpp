// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "HarmonyFollow.h"
#include "Harmony.h"
#include "GeneratorListen.h"
#include "LivePreview.h"
#include "LiveTranspose.h"
#include "SequenceGenerator.h"
#include "SequenceHumanize.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// windows.h renames GetObject, which Windows.Data.Json uses.
#undef GetObject

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdlib>

namespace midisequencer
{
    namespace
    {
        // The semitones of a scale above its root, lowest first.
        std::vector<uint8_t> ScaleSteps(ScaleKind scale)
        {
            auto steps = ScaleNotes(0, scale, 0, 11);

            if (steps.empty() || steps.front() != 0)
            {
                steps.insert(steps.begin(), 0);
            }

            return steps;
        }

        bool SameKey(KeyChange const& a, KeyChange const& b) noexcept
        {
            return a.Root % 12 == b.Root % 12 && a.Scale == b.Scale;
        }
    }

    _Use_decl_annotations_
    uint8_t MoveByScaleSteps(uint8_t note, KeyChange const& from, KeyChange const& to) noexcept
    {
        try
        {
            if (SameKey(from, to))
            {
                return note;
            }

            auto const fromSteps = ScaleSteps(from.Scale);
            auto const toSteps = ScaleSteps(to.Scale);

            auto const relative = static_cast<int>(note) - static_cast<int>(from.Root % 12);
            auto const octave = relative >= 0 ? relative / 12 : -((-relative + 11) / 12);
            auto const within = relative - octave * 12;

            // The scale step at or below the note, and how far above it the note is.
            size_t degree{ 0 };

            for (size_t i = 0; i < fromSteps.size(); ++i)
            {
                if (fromSteps[i] <= within)
                {
                    degree = i;
                }
            }

            auto const alteration = within - static_cast<int>(fromSteps[degree]);

            // The same step in the new scale. A scale with fewer notes takes the nearest one at or
            // below the step's own distance from the root, so C–E–G into C major pentatonic stays
            // C–E–G, and F (not in it) goes to E.
            size_t toDegree{ 0 };

            if (toSteps.size() == fromSteps.size())
            {
                toDegree = degree;
            }
            else
            {
                for (size_t i = 0; i < toSteps.size(); ++i)
                {
                    if (toSteps[i] <= fromSteps[degree])
                    {
                        toDegree = i;
                    }
                }
            }

            // The root moves the smaller way round: -6 to +5 semitones.
            auto const rootMove = ((static_cast<int>(to.Root % 12) - static_cast<int>(from.Root % 12)) % 12 + 18) % 12 - 6;

            auto const moved = static_cast<int>(from.Root % 12) + rootMove + octave * 12 + static_cast<int>(toSteps[toDegree]) + alteration;
            return static_cast<uint8_t>(std::clamp(moved, 0, 127));
        }
        catch (...)
        {
            return note;
        }
    }

    _Use_decl_annotations_
    uint8_t NearestChordTone(uint8_t note, ChordEvent const& chord)
    {
        auto tones = ChordPitchClasses(chord);

        if (chord.Bass.has_value())
        {
            tones.push_back(static_cast<uint8_t>(*chord.Bass % 12));
        }

        int best{ note };
        int bestDistance{ INT_MAX };

        for (int candidate = std::max(0, note - 6); candidate <= std::min(127, note + 6); ++candidate)
        {
            if (std::find(tones.begin(), tones.end(), static_cast<uint8_t>(candidate % 12)) == tones.end())
            {
                continue;
            }

            auto const distance = std::abs(candidate - static_cast<int>(note));

            // Lower first, so the lower one wins a tie.
            if (distance < bestDistance)
            {
                best = candidate;
                bestDistance = distance;
            }
        }

        return static_cast<uint8_t>(best);
    }

    _Use_decl_annotations_
    bool StartsBeat(std::vector<MeterChange> const& meter, int64_t tick) noexcept
    {
        return tick >= 0 && BarPositionAtTick(meter, tick).TicksIntoBeat == 0;
    }

    _Use_decl_annotations_
    std::optional<KeyChange> SongKeyAt(Sequence const& sequence, int64_t tick) noexcept
    {
        if (!sequence.Harmony)
        {
            return std::nullopt;
        }

        if (auto const key = KeyAt(*sequence.Harmony, tick); key != nullptr)
        {
            return *key;
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool GeneratorUsesKey(GeneratorType type) noexcept
    {
        switch (type)
        {
        case GeneratorType::ChanceMelody:
        case GeneratorType::Life:
        case GeneratorType::Learn:
        case GeneratorType::Words:
        case GeneratorType::Evolve:
        case GeneratorType::Infinity:
        case GeneratorType::LSystem:
        case GeneratorType::ChangeRinging:
            return true;
        default:
            return false;
        }
    }

    _Use_decl_annotations_
    std::optional<GeneratorSettings> GeneratorInSongKey(Sequence const& sequence, GeneratorSettings const& generator, int64_t tick, LiveHarmony const& live)
    {
        if (!generator.SongKey || !GeneratorUsesKey(generator.Type))
        {
            return std::nullopt;
        }

        auto const key = PlayingKeyAt(sequence, live, tick, true);

        if (!key || (key->Root % 12 == generator.ScaleRoot % 12 && key->Scale == generator.Scale))
        {
            return std::nullopt;
        }

        auto moved = generator;
        moved.ScaleRoot = static_cast<uint8_t>(key->Root % 12);
        moved.Scale = key->Scale;
        return moved;
    }

    _Use_decl_annotations_
    bool FollowsSongKey(Clip const& clip) noexcept
    {
        if (clip.Kind == ClipKind::Generator && clip.Generator.has_value())
        {
            return clip.Generator->SongKey && GeneratorUsesKey(clip.Generator->Type);
        }

        return ClipFollowsKey(clip);
    }

    _Use_decl_annotations_
    std::optional<Clip> ClipInSongKey(Sequence const& sequence, Clip const& clip, int64_t songTick, LiveHarmony const& live)
    {
        if (clip.Kind != ClipKind::Generator || !clip.Generator.has_value())
        {
            return std::nullopt;
        }

        auto moved = GeneratorInSongKey(sequence, *clip.Generator, songTick, live);

        if (!moved)
        {
            return std::nullopt;
        }

        auto copy = clip;
        copy.Generator = std::move(*moved);
        return copy;
    }

    _Use_decl_annotations_
    bool GeneratorReadsSongKey(Sequence const& sequence, Clip const& clip, int64_t songTick, LiveHarmony const& live) noexcept
    {
        return clip.Kind == ClipKind::Generator && clip.Generator.has_value() && clip.Generator->SongKey &&
            GeneratorUsesKey(clip.Generator->Type) && PlayingKeyAt(sequence, live, songTick, false).has_value();
    }

    _Use_decl_annotations_
    Note AsPlayed(Sequence const& sequence, Clip const& clip, Note note, int64_t songTick, LiveHarmony const& live) noexcept
    {
        try
        {
            if (auto const move = FollowKeyMove(sequence, clip, songTick, live); move.has_value())
            {
                note.Number = MoveByScaleSteps(note.Number, move->first, move->second);
            }
            else if (clip.Kind == ClipKind::Generator && clip.Generator.has_value() && clip.Generator->ChordTones &&
                GeneratorUsesKey(clip.Generator->Type) && HasChordsToRead(sequence, live) && StartsBeat(sequence.Meter, songTick))
            {
                if (auto const chord = PlayingChordAt(sequence, live, songTick); chord.has_value())
                {
                    note.Number = NearestChordTone(note.Number, *chord);
                }
            }
        }
        catch (...)
        {
        }

        return note;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> PlayedNumbers(Sequence const& sequence, Clip const& clip, int64_t passStart, LivePlayContext const* live)
    {
        std::vector<uint8_t> numbers{};

        if (clip.Kind != ClipKind::Notes || !ClipFollowsKey(clip))
        {
            return numbers;
        }

        numbers.reserve(clip.Notes.size());

        // Playback moves a notes clip into the key as written, then moves it for live transpose.
        auto const start = live != nullptr && live->PassStart.has_value() ? *live->PassStart : passStart;
        auto const rules = live != nullptr ? LiveRulesFor(sequence, clip, start, live->Harmony) : ClipLiveRules{};

        for (auto const& note : clip.Notes)
        {
            auto const number = AsPlayed(sequence, clip, note, start + note.Tick).Number;
            numbers.push_back(live != nullptr ? LiveHeardNumber(sequence, rules, *live, number, start + note.Tick) : number);
        }

        return numbers;
    }

    _Use_decl_annotations_
    uint64_t ShownPlacementPass(Clip const& clip, int64_t placementTick, int64_t placementLength, int64_t position) noexcept
    {
        if (!clip.Loop || clip.Length <= 0 || placementTick < 0 || position < placementTick || position - placementTick >= placementLength)
        {
            return 0;
        }

        return static_cast<uint64_t>((position - placementTick) / clip.Length);
    }

    _Use_decl_annotations_
    std::optional<DrawingPass> PlacementDrawingPass(Clip const& clip, Placement const& placement, uint64_t pass) noexcept
    {
        auto const length = placement.Length > 0 ? placement.Length : clip.Length;
        if (clip.Length <= 0 || placement.Tick < 0 || length > INT64_MAX - placement.Tick || (!clip.Loop && pass != 0) ||
            pass > static_cast<uint64_t>((length - 1) / clip.Length))
        {
            return std::nullopt;
        }
        auto const offset = static_cast<int64_t>(pass) * clip.Length;
        return DrawingPass{ placement.Tick + offset, std::min(clip.Length, length - offset) };
    }

    _Use_decl_annotations_
    std::vector<Note> GeneratorDrawingNotes(Sequence const& song, Clip const& clip, std::optional<Placement> const& placement,
        uint64_t pass, uint64_t variation, LivePlayContext const* live)
    {
        if (clip.Kind != ClipKind::Generator || !clip.Generator || clip.Length <= 0) { return {}; }
        auto const launched = live != nullptr && live->PassStart.has_value();
        DrawingPass span{ 0, clip.Length };
        if (launched)
        {
            // A launched clip's pass, where it is in the song while playing.
            span.Start = *live->PassStart;
        }
        else if (placement)
        {
            auto const placed = PlacementDrawingPass(clip, *placement, pass);
            if (!placed) { return {}; }
            span = *placed;
        }
        else
        {
            // Track listening without a placement previews the source side by side with the clip.
            if (pass > static_cast<uint64_t>((INT64_MAX - clip.Length) / clip.Length)) { return {}; }
            span.Start = static_cast<int64_t>(pass) * clip.Length;
        }

        // While playing, the pass as playback makes it (SequenceRender.cpp) and moves it.
        auto const inSong = placement.has_value() || launched;
        LivePlayContext const asWritten{};
        auto const& context = live != nullptr ? *live : asWritten;
        auto const rules = inSong ? LiveRulesFor(song, clip, span.Start, context.Harmony) : ClipLiveRules{};

        auto const inKey = inSong ? ClipInSongKey(song, clip, span.Start, rules.Key) : std::nullopt;
        std::function<Note(Note const&)> const prepare = [&](Note const& note) { return AsPlayed(song, clip, note, note.Tick, rules.Key); };
        HumanizeContext const human{ &song, nullptr, clip.Generator->ChordTones ? &prepare : nullptr };
        ListenContext const listen{ &song };
        std::vector<Note> notes;
        auto const end = span.Start + span.Length;
        ForEachGeneratorNote(inKey ? *inKey : clip, span.Start, end, variation, span.Start, end, true, [&](Note note)
        {
            if (inSong) { note.Number = LiveHeardNumber(song, rules, context, note.Number, note.Tick); }
            note.Length = std::min(note.Length, end - note.Tick);
            note.Tick -= span.Start;
            notes.push_back(note);
        }, &listen, inSong ? &human : nullptr);
        return notes;
    }

    _Use_decl_annotations_
    void StartInSongKey(Clip& clip, Sequence const& sequence, int64_t tick)
    {
        auto const key = SongKeyAt(sequence, tick);

        if (!key)
        {
            return;
        }

        if (clip.Kind == ClipKind::Generator && clip.Generator.has_value() && GeneratorUsesKey(clip.Generator->Type))
        {
            clip.Generator->SongKey = true;
            clip.Generator->ScaleRoot = static_cast<uint8_t>(key->Root % 12);
            clip.Generator->Scale = key->Scale;
            RefreshGeneratorPreview(clip);
        }
        else if (clip.Kind == ClipKind::Pattern && clip.Pattern.has_value() && clip.Pattern->Mode == PatternMode::Melodic)
        {
            clip.FollowKey = true;
            clip.WrittenRoot = static_cast<uint8_t>(key->Root % 12);
            clip.WrittenScale = key->Scale;
        }
    }

    _Use_decl_annotations_
    Clip ChordsAsNotes(std::vector<ChordEvent> const& chords, uint16_t velocity)
    {
        Clip clip{};
        clip.Kind = ClipKind::Notes;
        clip.Loop = false;
        clip.Length = TicksPerQuarterNote * 4;

        if (chords.empty())
        {
            return clip;
        }

        auto const start = std::min_element(chords.begin(), chords.end(), [](ChordEvent const& a, ChordEvent const& b) { return a.Tick < b.Tick; })->Tick;
        int64_t end{ start + 1 };

        for (auto const& chord : chords)
        {
            for (auto const number : ChordNotes(chord))
            {
                Note note{};
                note.Tick = chord.Tick - start;
                note.Length = std::max<int64_t>(1, chord.Length);
                note.Number = number;
                note.Velocity = velocity;
                clip.Notes.push_back(note);
            }

            end = std::max(end, chord.Tick + std::max<int64_t>(1, chord.Length));
        }

        std::stable_sort(clip.Notes.begin(), clip.Notes.end(), [](Note const& a, Note const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
        });

        clip.Length = end - start;
        return clip;
    }

    _Use_decl_annotations_
    std::vector<KeyCandidate> FindKeys(std::vector<Note> const& notes, size_t count)
    {
        // Krumhansl and Kessler's ratings of how well each note fits a key, from its root up.
        static constexpr std::array<double, 12> MajorProfile{ 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static constexpr std::array<double, 12> MinorProfile{ 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

        std::array<double, 12> durations{};

        for (auto const& note : notes)
        {
            durations[note.Number % 12] += static_cast<double>(std::max<int64_t>(1, note.Length));
        }

        auto const correlate = [&durations](std::array<double, 12> const& profile, uint8_t root)
        {
            double meanX{ 0 };
            double meanY{ 0 };

            for (size_t i = 0; i < 12; ++i)
            {
                meanX += durations[(root + i) % 12];
                meanY += profile[i];
            }

            meanX /= 12.0;
            meanY /= 12.0;

            double top{ 0 };
            double sumX{ 0 };
            double sumY{ 0 };

            for (size_t i = 0; i < 12; ++i)
            {
                auto const x = durations[(root + i) % 12] - meanX;
                auto const y = profile[i] - meanY;
                top += x * y;
                sumX += x * x;
                sumY += y * y;
            }

            return sumX <= 0.0 || sumY <= 0.0 ? 0.0 : top / std::sqrt(sumX * sumY);
        };

        auto const spread = std::any_of(durations.begin(), durations.end(), [&durations](double d) { return d != durations[0]; });

        if (notes.empty() || !spread || count == 0)
        {
            return {};
        }

        std::vector<KeyCandidate> candidates{};

        for (uint8_t root = 0; root < 12; ++root)
        {
            candidates.push_back(KeyCandidate{ KeyChange{ 0, root, ScaleKind::Major }, correlate(MajorProfile, root) });
            candidates.push_back(KeyCandidate{ KeyChange{ 0, root, ScaleKind::NaturalMinor }, correlate(MinorProfile, root) });
        }

        std::stable_sort(candidates.begin(), candidates.end(), [](KeyCandidate const& a, KeyCandidate const& b) { return a.Score > b.Score; });
        candidates.resize(std::min(count, candidates.size()));
        return candidates;
    }

    _Use_decl_annotations_
    bool ClipFollowsKey(Clip const& clip) noexcept
    {
        if (!clip.FollowKey)
        {
            return false;
        }

        if (clip.Kind == ClipKind::Notes)
        {
            return true;
        }

        return clip.Kind == ClipKind::Pattern && clip.Pattern.has_value() && clip.Pattern->Mode == PatternMode::Melodic;
    }

    _Use_decl_annotations_
    std::optional<std::pair<KeyChange, KeyChange>> FollowKeyMove(Sequence const& sequence, Clip const& clip, int64_t tick, LiveHarmony const& live) noexcept
    {
        if (!ClipFollowsKey(clip))
        {
            return std::nullopt;
        }

        auto const key = PlayingKeyAt(sequence, live, tick, false);
        KeyChange const written{ 0, clip.WrittenRoot, clip.WrittenScale };

        if (!key || SameKey(*key, written))
        {
            return std::nullopt;
        }

        return std::pair{ written, *key };
    }
}
