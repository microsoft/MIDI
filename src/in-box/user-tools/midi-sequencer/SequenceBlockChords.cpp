// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequenceBlockChords.h"
#include "GeneratorKinds.h"
#include "Harmony.h"
#include "LiveTranspose.h"
#include "SequenceArpeggiator.h"
#include "SequenceGenerator.h"
#include "SequenceHumanize.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <map>
#include <optional>

namespace midisequencer
{
    namespace
    {
        // How many hits one call looks at, at most, so a file can't make it spin.
        constexpr size_t MostHits = 4096;

        // How far ahead, in steps, a chord on another track is followed to where it changes.
        constexpr int64_t TrackLookahead = 16;

        // What Random picks with, among the generators' purposes (GeneratorKinds.h).
        constexpr uint64_t RandomPurpose = 97;

        bool IsHit(_In_ wchar_t c) noexcept
        {
            return c == L'X' || c == L'x';
        }

        // The chord sounding at a tick, as Block chords plays it.
        struct HeldChord
        {
            int64_t Start{ 0 };                 // where it started and where it stops, on this pass's clock
            int64_t End{ 0 };
            std::vector<uint8_t> Classes{};     // root first
            uint8_t Root{ 0 };
            uint8_t Bass{ 0 };
            std::vector<uint8_t> Written{};
        };

        // The note of a pitch class nearest above, or at, a note.
        int32_t AtOrAbove(_In_ int32_t note, _In_ uint8_t pitchClass) noexcept
        {
            return note + (static_cast<int32_t>(pitchClass) - note % 12 + 12) % 12;
        }

        // The third of a chord, or a sus chord's second or fourth, as a pitch class; 12 or more when
        // there isn't one.
        uint8_t ThirdOf(_In_ std::vector<uint8_t> const& classes, _In_ uint8_t root) noexcept
        {
            for (auto const above : { 4, 3, 5, 2 })
            {
                auto const pc = static_cast<uint8_t>((root + above) % 12);

                if (std::find(classes.begin(), classes.end(), pc) != classes.end())
                {
                    return pc;
                }
            }

            return 12;
        }

        // Every pitch class of some notes once, from the lowest note's up.
        std::vector<uint8_t> ClassesFrom(_In_ std::vector<uint8_t> const& sorted)
        {
            std::vector<uint8_t> classes{};

            if (sorted.empty())
            {
                return classes;
            }

            auto const root = static_cast<uint8_t>(sorted.front() % 12);

            for (uint8_t above = 0; above < 12; ++above)
            {
                auto const pc = static_cast<uint8_t>((root + above) % 12);

                if (std::any_of(sorted.begin(), sorted.end(), [pc](uint8_t n) { return n % 12 == pc; }))
                {
                    classes.push_back(pc);
                }
            }

            return classes;
        }
    }

    _Use_decl_annotations_
    uint8_t TransposeInRange(int32_t note, int32_t semitones) noexcept
    {
        auto moved = note + semitones;

        while (moved > 127)
        {
            moved -= 12;
        }

        while (moved < 0)
        {
            moved += 12;
        }

        return static_cast<uint8_t>(moved);
    }

    _Use_decl_annotations_
    int32_t OctaveBounceSemitones(GeneratorSettings const& generator, uint64_t hit) noexcept
    {
        return generator.OctaveBounce && hit % 2 == 1 ? 12 : 0;
    }

    GeneratorSettings MakeBlockChordsGenerator()
    {
        GeneratorSettings generator{};
        generator.Type = GeneratorType::BlockChords;
        generator.StepTicks = TicksPerQuarterNote / 2;
        generator.NoteLength = 100;
        generator.ArpSource = ArpeggiatorSource::Chords;
        generator.VelocityLow = 36000;
        generator.VelocityHigh = 52000;
        return generator;
    }

    _Use_decl_annotations_
    std::wstring CleanBlockPattern(std::wstring_view pattern)
    {
        std::wstring clean{};

        for (auto const c : pattern)
        {
            if (clean.size() >= MaximumBlockPattern)
            {
                break;
            }

            if (IsHit(c) || c == L'-')
            {
                clean.push_back(c);
            }
            else if (c == L'.')
            {
                clean.push_back(L'-');
            }
        }

        return clean;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> VoiceBlockChord(BlockVoicing voicing, std::vector<uint8_t> const& classes, uint8_t bass, std::vector<uint8_t> const& written)
    {
        if (voicing == BlockVoicing::AsWritten || classes.empty())
        {
            auto notes = written;
            std::sort(notes.begin(), notes.end());
            notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
            return notes;
        }

        // Close: the root from middle C up to B, and each note after it the next one up.
        std::vector<int32_t> stack{};
        auto previous = 60 + static_cast<int32_t>(classes.front() % 12);
        stack.push_back(previous);

        for (size_t i = 1; i < classes.size(); ++i)
        {
            auto next = AtOrAbove(previous, static_cast<uint8_t>(classes[i] % 12));

            if (next == previous)
            {
                next += 12;
            }

            stack.push_back(next);
            previous = next;
        }

        if (voicing == BlockVoicing::Open)
        {
            for (size_t i = 1; i < stack.size(); i += 2)
            {
                stack[i] += 12;
            }
        }
        else if (voicing == BlockVoicing::Drop2 && stack.size() >= 2)
        {
            stack[stack.size() - 2] -= 12;
        }

        std::sort(stack.begin(), stack.end());

        // A slash chord's bass goes under everything.
        if (bass % 12 != classes.front() % 12)
        {
            auto below = stack.front() - 1;
            below -= (below % 12 - static_cast<int32_t>(bass % 12) + 12) % 12;
            stack.insert(stack.begin(), below);
        }

        std::vector<uint8_t> notes{};

        for (auto const note : stack)
        {
            notes.push_back(TransposeInRange(note, 0));
        }

        std::sort(notes.begin(), notes.end());
        notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
        return notes;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> PickBlockNotes(BlockPlay play, std::vector<uint8_t> const& voiced, uint8_t root, uint8_t third, uint8_t bass, uint64_t turn, uint64_t roll)
    {
        if (voiced.empty())
        {
            return {};
        }

        // The lowest note of a pitch class, from a note up when it can.
        auto const lowestOf = [&voiced](uint8_t pitchClass, int32_t from) -> std::optional<uint8_t>
        {
            std::optional<uint8_t> any{};

            for (auto const note : voiced)
            {
                if (note % 12 == pitchClass % 12)
                {
                    if (note >= from)
                    {
                        return note;
                    }

                    any = any.has_value() ? any : std::optional<uint8_t>{ note };
                }
            }

            return any;
        };

        auto const rootNote = lowestOf(root, 0).value_or(voiced.front());

        switch (play)
        {
        case BlockPlay::Root:
            return { rootNote };

        case BlockPlay::Highest:
            return { voiced.back() };

        case BlockPlay::Lowest:
            return { voiced.front() };

        case BlockPlay::Random:
            return { voiced[static_cast<size_t>(roll % voiced.size())] };

        case BlockPlay::RootAndFifth:
        {
            auto const fifth = TransposeInRange(rootNote, 7);
            return fifth > rootNote ? std::vector<uint8_t>{ rootNote, fifth } : std::vector<uint8_t>{ fifth, rootNote };
        }

        case BlockPlay::Bass:
            return { lowestOf(bass, 0).value_or(rootNote) };

        case BlockPlay::Third:
            if (third > 11)
            {
                return { rootNote };
            }

            return { lowestOf(third, rootNote).value_or(rootNote) };

        case BlockPlay::WithoutRoot:
        {
            std::vector<uint8_t> notes{};
            std::copy_if(voiced.begin(), voiced.end(), std::back_inserter(notes), [root](uint8_t n) { return n % 12 != root % 12; });
            return notes;
        }

        case BlockPlay::EachInTurn:
            return { voiced[static_cast<size_t>(turn % voiced.size())] };

        default:
            return voiced;
        }
    }

    _Use_decl_annotations_
    void ForEachBlockChordNote(
        Sequence const& sequence,
        Clip const& clip,
        int64_t passStart,
        int64_t passEnd,
        uint64_t pass,
        int64_t fromTick,
        int64_t toTick,
        std::function<void(Note const&)> const& add,
        std::function<int64_t(int64_t)> const* songTick,
        int32_t harmonyShift)
    {
        if (!IsBlockChords(clip))
        {
            return;
        }

        auto const& generator = *clip.Generator;
        auto const fromTrack = generator.ArpSource == ArpeggiatorSource::Track;

        if (!fromTrack && (!sequence.Harmony || sequence.Harmony->Chords.empty()))
        {
            return;
        }

        Track const* source{ nullptr };

        if (fromTrack)
        {
            source = FindTrack(sequence, generator.ArpTrackId);

            if (source == nullptr || source->IsFolder)
            {
                return;
            }
        }

        auto const windowStart = std::max(fromTick, passStart);
        auto const windowEnd = std::min(toTick, passEnd);

        if (windowStart >= windowEnd)
        {
            return;
        }

        auto const stepTicks = std::max<int64_t>(1, generator.StepTicks);
        auto const steps = GeneratorStepCount(clip);
        auto const pattern = CleanBlockPattern(generator.BlockPattern);
        auto const transpose = static_cast<int32_t>(std::clamp(generator.Transpose, MinimumTranspose, MaximumTranspose));
        auto const rollPass = generator.ChangesEachPass ? pass : 0;
        auto const channel = static_cast<uint8_t>(generator.Channel & 0x0F);
        auto const toSong = [songTick](int64_t tick) { return songTick != nullptr ? (*songTick)(tick) : tick; };

        // Another track's notes, kept for the call, since chord changes are looked for step by step.
        std::map<int64_t, std::vector<uint8_t>> heard{};

        auto const soundingAt = [&](int64_t tick) -> std::vector<uint8_t> const&
        {
            if (auto const found = heard.find(tick); found != heard.end())
            {
                return found->second;
            }

            std::vector<uint8_t> numbers{};

            for (auto const& note : NotesSoundingAt(sequence, *source, tick).Notes)
            {
                numbers.push_back(note.Number);
            }

            std::sort(numbers.begin(), numbers.end());
            numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
            return heard.emplace(tick, std::move(numbers)).first->second;
        };

        auto const chordAt = [&](int64_t tick) -> std::optional<HeldChord>
        {
            HeldChord held{};

            if (!fromTrack)
            {
                auto const song = toSong(tick);
                auto const found = ChordAt(*sequence.Harmony, song);

                if (found == nullptr)
                {
                    return std::nullopt;
                }

                // Live transpose moves the chord it reads, and the chord is voiced from that.
                auto const moved = TransposedChord(*found, harmonyShift);
                auto const playing = &moved;

                held.Start = tick - (song - playing->Tick);
                held.End = tick + (playing->Tick + playing->Length - song);
                held.Classes = ChordPitchClasses(*playing);
                held.Root = static_cast<uint8_t>(playing->Root % 12);
                held.Bass = static_cast<uint8_t>(playing->Bass.value_or(playing->Root) % 12);
                held.Written = ChordNotes(*playing);
            }
            else
            {
                auto const sounding = NotesSoundingAt(sequence, *source, tick);

                if (sounding.Notes.empty())
                {
                    return std::nullopt;
                }

                held.Written = soundingAt(tick);
                held.Classes = ClassesFrom(held.Written);
                held.Root = held.Classes.front();
                held.Bass = held.Root;
                held.Start = std::min(tick, sounding.StartTick);

                // It lasts until the notes sounding change, looked for a step at a time.
                held.End = std::min(passEnd, tick + TrackLookahead * stepTicks);

                for (auto later = passStart + ((tick - passStart) / stepTicks + 1) * stepTicks; later < held.End; later += stepTicks)
                {
                    if (soundingAt(later) != held.Written)
                    {
                        held.End = later;
                        break;
                    }
                }
            }

            held.Start = std::max(held.Start, passStart);
            held.End = std::min(held.End, passEnd);
            return held;
        };

        // The first tick at or after this one where a chord starts, or where the pass starts with one
        // already sounding.
        auto const nextChordStart = [&](int64_t tick) -> int64_t
        {
            if (tick <= passStart && chordAt(passStart).has_value())
            {
                return passStart;
            }

            if (!fromTrack)
            {
                auto const song = toSong(tick);
                auto const& chords = sequence.Harmony->Chords;
                auto const found = std::lower_bound(chords.begin(), chords.end(), song, [](ChordEvent const& chord, int64_t at) { return chord.Tick < at; });
                return found == chords.end() ? passEnd : std::min(passEnd, tick + (found->Tick - song));
            }

            // Another track's chord changes are looked for on the steps.
            for (auto at = passStart + ((std::max(tick, passStart + 1) - passStart + stepTicks - 1) / stepTicks) * stepTicks; at < passEnd; at += stepTicks)
            {
                auto const now = soundingAt(at);

                if (!now.empty() && now != soundingAt(at - stepTicks))
                {
                    return at;
                }

                if ((at - passStart) / stepTicks >= steps)
                {
                    break;
                }
            }

            return passEnd;
        };

        // The first tick at or after this one where the rhythm plays.
        auto const nextBeat = [&](int64_t tick) -> int64_t
        {
            auto const song = toSong(tick);

            if (song < 0)
            {
                return tick - song;
            }

            auto const position = BarPositionAtTick(sequence.Meter, song);

            if (generator.BlockHits == BlockRhythm::Bar)
            {
                auto const barStart = TickAtBar(sequence.Meter, position.Bar);
                return barStart == song ? tick : tick + (TickAtBar(sequence.Meter, position.Bar + 1) - song);
            }

            return position.TicksIntoBeat == 0 ? tick : tick + (TicksPerBeat(MeterAtTick(sequence.Meter, song)) - position.TicksIntoBeat);
        };

        auto const nextRhythm = [&](int64_t tick) -> int64_t
        {
            switch (generator.BlockHits)
            {
            case BlockRhythm::ChordChange:
                return nextChordStart(tick);

            case BlockRhythm::Beat:
            case BlockRhythm::Bar:
                return std::min(passEnd, nextBeat(tick));

            default:
            {
                auto step = (std::max(tick, passStart) - passStart + stepTicks - 1) / stepTicks;

                if (generator.BlockHits == BlockRhythm::Pattern)
                {
                    if (pattern.empty() || std::none_of(pattern.begin(), pattern.end(), IsHit))
                    {
                        return passEnd;
                    }

                    while (!IsHit(pattern[static_cast<size_t>(step) % pattern.size()]))
                    {
                        ++step;
                    }
                }

                return step < steps ? std::min(passEnd, passStart + step * stepTicks) : passEnd;
            }
            }
        };

        struct Hit
        {
            int64_t Tick{ 0 };
            bool Soft{ false };
        };

        // Hits from where the chord a little before the window's start began, so Each in turn counts
        // from there, to the first past the window, so a held note knows where it stops. Humanize
        // can move a hit into the window from a little either side of it.
        HumanizeContext const humanize{ &sequence, songTick, nullptr };
        Humanizer const human{ generator.Humanize, clip.Seed, rollPass, passStart, passEnd, &humanize };
        auto const reach = human.Reach();
        auto const lookFrom = std::max(passStart, windowStart - reach);
        auto const lookTo = windowEnd + reach;
        auto const hitKey = [passStart](int64_t tick) { return static_cast<uint64_t>(tick - passStart); };

        auto const first = chordAt(lookFrom);
        auto const from = first.has_value() ? first->Start : lookFrom;
        std::vector<Hit> hits{};

        auto const collect = [&](auto const& next, bool fromPattern)
        {
            auto tick = from;

            for (size_t guard = 0; guard < MostHits && tick < passEnd; ++guard)
            {
                auto const at = next(tick);

                if (at >= passEnd)
                {
                    break;
                }

                auto const soft = fromPattern && pattern[static_cast<size_t>((at - passStart) / stepTicks) % pattern.size()] == L'x';
                hits.push_back({ at, soft });

                if (at >= lookTo)
                {
                    break;
                }

                tick = at + 1;
            }
        };

        collect(nextRhythm, generator.BlockHits == BlockRhythm::Pattern);

        if (generator.BlockOnChange && generator.BlockHits != BlockRhythm::ChordChange)
        {
            collect(nextChordStart, false);
        }

        // One hit a tick, a full one before a soft one.
        std::stable_sort(hits.begin(), hits.end(), [](Hit const& a, Hit const& b) { return a.Tick != b.Tick ? a.Tick < b.Tick : (!a.Soft && b.Soft); });
        hits.erase(std::unique(hits.begin(), hits.end(), [](Hit const& a, Hit const& b) { return a.Tick == b.Tick; }), hits.end());

        int64_t chordStart{ -1 };
        uint64_t turn{ 0 };

        for (size_t i = 0; i < hits.size(); ++i)
        {
            auto const& hit = hits[i];
            auto const chord = chordAt(hit.Tick);

            if (!chord.has_value())
            {
                continue;
            }

            if (chord->Start != chordStart)
            {
                chordStart = chord->Start;
                turn = 0;
            }
            else
            {
                ++turn;
            }

            auto const placed = human.Place(hit.Tick, hitKey(hit.Tick));

            if (placed < windowStart || placed >= windowEnd)
            {
                continue;
            }

            std::vector<uint8_t> voiced{};

            for (auto const note : VoiceBlockChord(generator.BlockVoice, chord->Classes, chord->Bass, chord->Written))
            {
                voiced.push_back(TransposeInRange(note, transpose));
            }

            std::sort(voiced.begin(), voiced.end());
            voiced.erase(std::unique(voiced.begin(), voiced.end()), voiced.end());

            auto const shift = [transpose](uint8_t pc) { return static_cast<uint8_t>(((pc + transpose) % 12 + 12) % 12); };
            auto const third = ThirdOf(chord->Classes, chord->Root);
            auto const roll = GeneratorRoll(clip.Seed, rollPass, static_cast<uint64_t>(hit.Tick - passStart), RandomPurpose);
            auto const notes = PickBlockNotes(generator.BlockNotes, voiced, shift(chord->Root), third > 11 ? third : shift(third), shift(chord->Bass), turn, roll);

            int64_t end{ 0 };

            if (generator.BlockHold)
            {
                // Until the next hit, where it lands.
                end = i + 1 < hits.size() ? human.Place(hits[i + 1].Tick, hitKey(hits[i + 1].Tick)) : passEnd;
            }
            else
            {
                auto const song = toSong(hit.Tick);
                auto const unit =
                    generator.BlockHits == BlockRhythm::ChordChange ? chord->End - hit.Tick :
                    generator.BlockHits == BlockRhythm::Beat ? TicksPerBeat(MeterAtTick(sequence.Meter, std::max<int64_t>(0, song))) :
                    generator.BlockHits == BlockRhythm::Bar ? TicksPerBar(MeterAtTick(sequence.Meter, std::max<int64_t>(0, song))) :
                    stepTicks;

                // A moved hit keeps its length.
                end = placed + std::max<int64_t>(1, unit * generator.NoteLength / 100);
            }

            end = std::min({ end, std::max(chord->End, placed + 1), passEnd });
            auto const length = std::max<int64_t>(1, end - placed);

            // The octave bounce counts the chord's hits, so each chord starts low.
            auto const bounce = OctaveBounceSemitones(generator, turn);

            for (auto const number : notes)
            {
                Note note{};
                note.Tick = placed;
                note.Length = length;
                note.Channel = channel;
                note.Number = bounce != 0 ? TransposeInRange(number, bounce) : number;
                note.Velocity = human.Velocity(std::max<uint16_t>(512, hit.Soft ? generator.VelocityLow : generator.VelocityHigh), hitKey(hit.Tick));
                note.ReleaseVelocity = 0x8000;
                add(note);
            }
        }
    }

    _Use_decl_annotations_
    bool IsBlockChords(Clip const& clip) noexcept
    {
        return clip.Kind == ClipKind::Generator && clip.Generator.has_value() && clip.Generator->Type == GeneratorType::BlockChords;
    }

    _Use_decl_annotations_
    bool HasChordsToPlay(Sequence const& sequence, Clip const& clip, int64_t passStart, int64_t passEnd)
    {
        if (clip.Kind != ClipKind::Generator || !clip.Generator.has_value())
        {
            return false;
        }

        auto const& generator = *clip.Generator;

        if (generator.ArpSource == ArpeggiatorSource::Held)
        {
            return true;
        }

        // Block chords hitting the whole chord every step plays something wherever there's a chord.
        auto probe = clip;
        probe.Generator = MakeBlockChordsGenerator();
        probe.Generator->ArpSource = generator.ArpSource;
        probe.Generator->ArpTrackId = generator.ArpTrackId;
        probe.Generator->StepTicks = generator.StepTicks;
        probe.Generator->BlockHits = BlockRhythm::Step;
        probe.Generator->BlockNotes = BlockPlay::FullChord;

        auto found = false;
        ForEachBlockChordNote(sequence, probe, passStart, passEnd, 0, passStart, passEnd, [&found](Note const&) { found = true; });
        return found;
    }
}
