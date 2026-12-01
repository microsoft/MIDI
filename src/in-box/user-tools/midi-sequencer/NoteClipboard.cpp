// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "NoteClipboard.h"

#include "CaptureImport.h"
#include "MidiClipFile.h"
#include "SequenceRender.h"
#include "StandardMidiFileBridge.h"

#include "midi_file_smf_reader.h"
#include "midi_file_smf_writer.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <format>
#include <tuple>
#include <unordered_map>

namespace midisequencer
{
    namespace
    {
        // A note on or a note off, in the order every form writes them: by time, and at one time
        // note offs first, so a note that ends where the same note starts again pairs up right.
        struct NoteMessage
        {
            int64_t Tick{ 0 };
            bool On{ false };
            size_t Index{ 0 };
            uint32_t Words[2]{};
        };

        int64_t StartOf(_In_ std::vector<Note> const& notes, _In_ NoteCopyContext const& context) noexcept
        {
            if (context.StartTick >= 0)
            {
                return context.StartTick;
            }

            int64_t start{ INT64_MAX };

            for (auto const& note : notes)
            {
                start = std::min(start, note.Tick);
            }

            return notes.empty() ? 0 : start;
        }

        // The notes from time 0, on the channel they play on, in a clip's order.
        std::vector<Note> NotesFromStart(_In_ std::vector<Note> const& notes, _In_ NoteCopyContext const& context)
        {
            auto const start = StartOf(notes, context);
            std::vector<Note> result{};
            result.reserve(notes.size());

            for (auto note : notes)
            {
                if (note.Tick < start)
                {
                    continue;
                }

                note.Tick -= start;
                note.Length = std::max<int64_t>(1, note.Length);

                if (context.Channel >= 0)
                {
                    note.Channel = static_cast<uint8_t>(context.Channel & 0x0F);
                }

                result.push_back(note);
            }

            std::stable_sort(result.begin(), result.end(), [](Note const& a, Note const& b)
            {
                return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
            });

            return result;
        }

        std::vector<NoteMessage> NoteMessages(_In_ std::vector<Note> const& notes, _In_ uint8_t group)
        {
            std::vector<NoteMessage> messages{};
            messages.reserve(notes.size() * 2);

            for (size_t i = 0; i < notes.size(); ++i)
            {
                NoteMessage on{};
                on.Tick = notes[i].Tick;
                on.On = true;
                on.Index = i;
                BuildNoteOn(notes[i], group, on.Words);
                messages.push_back(on);

                NoteMessage off{};
                off.Tick = notes[i].Tick + notes[i].Length;
                off.Index = i;
                BuildNoteOff(notes[i], group, off.Words);
                messages.push_back(off);
            }

            std::stable_sort(messages.begin(), messages.end(), [](NoteMessage const& a, NoteMessage const& b)
            {
                return std::tie(a.Tick, a.On, a.Index) < std::tie(b.Tick, b.On, b.Index);
            });

            return messages;
        }

        int64_t EndOf(_In_ std::vector<Note> const& notes) noexcept
        {
            int64_t end{ 0 };

            for (auto const& note : notes)
            {
                end = std::max(end, note.Tick + note.Length);
            }

            return end;
        }

        // Caps the count, and keeps every note inside a sequence.
        void Finish(_Inout_ PastedNotes& pasted)
        {
            auto const maximumTick = SequenceLimits{}.MaximumTick;
            std::vector<Note> kept{};
            kept.reserve(std::min(pasted.Notes.size(), MaximumPastedNotes));

            for (auto note : pasted.Notes)
            {
                if (note.Tick < 0 || note.Tick >= maximumTick || kept.size() >= MaximumPastedNotes)
                {
                    ++pasted.SkippedNotes;
                    continue;
                }

                note.Length = std::clamp<int64_t>(note.Length, 1, maximumTick - note.Tick);
                note.Channel &= 0x0F;
                note.Number &= 0x7F;
                note.Chance = 100;
                note.StrumOffset = 0;
                kept.push_back(note);
            }

            std::stable_sort(kept.begin(), kept.end(), [](Note const& a, Note const& b)
            {
                return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
            });

            pasted.Notes = std::move(kept);
            pasted.Length = std::clamp<int64_t>(std::max(pasted.Length, EndOf(pasted.Notes)), 0, maximumTick);
            pasted.Status = pasted.Notes.empty() ? PastedNotesStatus::NoNotes : PastedNotesStatus::Read;
        }
    }

    _Use_decl_annotations_
    CopiedNotes CopyNotes(std::vector<Note> const& notes, NoteCopyContext const& context)
    {
        CopiedNotes copied{};
        copied.ClipFile = WriteNotesClipFile(notes, context);
        copied.StandardMidiFile = WriteNotesStandardMidiFile(notes, context);
        copied.Text = WriteNotesText(notes, context);
        copied.Notes = NotesFromStart(notes, context);
        return copied;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> WriteNotesClipFile(std::vector<Note> const& notes, NoteCopyContext const& context)
    {
        auto const fromStart = NotesFromStart(notes, context);
        auto const group = static_cast<uint8_t>(context.Group & 0x0F);

        ClipFile file{};
        file.TicksPerQuarterNote = static_cast<uint16_t>(TicksPerQuarterNote);

        // The Clip Configuration Header: one Set Tempo, then one Set Time Signature, at the
        // header's start (M2-116-U 6.1). They aren't repeated after Start of Clip, because time 0
        // is the first note, which needn't be the start of a bar.
        uint32_t words[4]{};
        BuildSetTempo(context.BeatsPerMinute, group, words);
        file.Configuration.push_back(ClipEvent{ 0, { words[0], words[1], words[2], words[3] }, 4 });
        BuildSetTimeSignature(context.Meter, group, words);
        file.Configuration.push_back(ClipEvent{ 0, { words[0], words[1], words[2], words[3] }, 4 });

        AppendMetadataText(file.Events, 0, MetadataText::ClipName, context.Name, group);

        for (auto const& message : NoteMessages(fromStart, group))
        {
            file.Events.push_back(ClipEvent{ message.Tick, { message.Words[0], message.Words[1], 0, 0 }, 2 });
        }

        file.EndTick = EndOf(fromStart);
        return WriteClipFile(file);
    }

    _Use_decl_annotations_
    std::vector<uint8_t> WriteNotesStandardMidiFile(std::vector<Note> const& notes, NoteCopyContext const& context)
    {
        auto const fromStart = NotesFromStart(notes, context);
        auto const group = static_cast<uint8_t>(context.Group & 0x0F);

        midifile::MidiSequence file{};
        file.Format = midifile::SequenceFormat::SingleTrack;
        file.Division.TicksPerQuarterNote = static_cast<uint16_t>(TicksPerQuarterNote);

        midifile::Track track{};
        track.Name = ToUtf8(context.Name);
        file.Tracks.push_back(track);

        midifile::TempoChange tempo{};
        auto const bpm = std::isfinite(context.BeatsPerMinute) && context.BeatsPerMinute > 0 ? context.BeatsPerMinute : 120.0;
        tempo.MicrosecondsPerQuarterNote = static_cast<uint32_t>(std::clamp<long long>(
            std::llround(60000000.0 / bpm),
            midifile::MinimumMicrosecondsPerQuarterNote,
            midifile::MaximumMicrosecondsPerQuarterNote));
        file.TempoMap.push_back(tempo);

        midifile::TimeSignatureChange signature{};
        signature.Numerator = std::max<uint8_t>(1, context.Meter.Numerator);
        uint8_t power{ 0 };

        while (power < 5 && (1u << power) < context.Meter.Denominator)
        {
            ++power;
        }

        signature.DenominatorPowerOfTwo = power;
        file.TimeSignatureMap.push_back(signature);

        // The writer turns MIDI 2.0 notes into MIDI 1.0 ones (M2-115 scaling, and a note on that
        // scales to velocity 0 goes out at 1, since 0 would be a note off).
        auto const messages = NoteMessages(fromStart, group);
        file.Events.reserve(messages.size());
        file.EventBytes.reserve(messages.size() * 8);

        for (auto const& message : messages)
        {
            if (message.Tick > 0xFFFFFFF0)
            {
                continue;
            }

            midifile::SequenceEvent event{};
            event.Tick = static_cast<uint32_t>(message.Tick);
            event.TrackIndex = 0;
            event.Kind = midifile::EventKind::UniversalPacket;
            event.Channel = static_cast<uint8_t>((message.Words[0] >> 16) & 0x0F);
            event.ByteOffset = static_cast<uint32_t>(file.EventBytes.size());
            event.ByteCount = 8;

            auto const* bytes = reinterpret_cast<uint8_t const*>(message.Words);
            file.EventBytes.insert(file.EventBytes.end(), bytes, bytes + 8);
            file.Events.push_back(event);
        }

        file.Finalize();

        midifile::WriteOptions options{};
        options.SingleTrack = true;

        std::vector<uint8_t> bytes{};

        if (!midifile::WriteStandardMidiFile(file, bytes, options).Succeeded())
        {
            bytes.clear();
        }

        return bytes;
    }

    _Use_decl_annotations_
    std::wstring WriteNotesText(std::vector<Note> const& notes, NoteCopyContext const& context)
    {
        auto const fromStart = NotesFromStart(notes, context);

        // What MIDI Monitor's Copy as UMP words writes: a message a line, its words as eight hex
        // digits each, with a space between them.
        std::wstring text{};
        text.reserve(fromStart.size() * 2 * 19);

        for (auto const& message : NoteMessages(fromStart, static_cast<uint8_t>(context.Group & 0x0F)))
        {
            text.append(std::format(L"{:08X} {:08X}\r\n", message.Words[0], message.Words[1]));
        }

        return text;
    }

    _Use_decl_annotations_
    PastedNotes ReadNotesClipFile(std::span<uint8_t const> bytes)
    {
        PastedNotes pasted{};

        if (bytes.size() > MaximumNoteClipboardBytes)
        {
            pasted.Status = PastedNotesStatus::TooLarge;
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
            pasted.Status = PastedNotesStatus::TooLarge;
            return pasted;
        }

        auto imported = ImportClipFile(file);

        pasted.Notes = std::move(imported.Content.Notes);
        pasted.Length = imported.Content.Length;
        pasted.Truncated = read.Truncated;
        Finish(pasted);
        return pasted;
    }

    _Use_decl_annotations_
    PastedNotes ReadNotesStandardMidiFile(std::span<uint8_t const> bytes)
    {
        PastedNotes pasted{};

        if (bytes.size() > MaximumNoteClipboardBytes)
        {
            pasted.Status = PastedNotesStatus::TooLarge;
            return pasted;
        }

        midifile::ReadLimits limits{};
        limits.MaximumFileBytes = MaximumNoteClipboardBytes;

        midifile::MidiSequence file{};
        auto const read = midifile::ParseStandardMidiFile(bytes, file, limits);

        switch (read.Status)
        {
        case midifile::ReadStatus::Success:
            break;

        case midifile::ReadStatus::FileTooLarge:
        case midifile::ReadStatus::TooMuchData:
            pasted.Status = PastedNotesStatus::TooLarge;
            return pasted;

        case midifile::ReadStatus::NoPlayableData:
            pasted.Status = PastedNotesStatus::NoNotes;
            return pasted;

        default:
            return pasted;
        }

        StandardMidiFileImportOptions options{};
        options.StartupFromFile = false;
        options.MarkersAsTags = false;

        auto imported = ImportStandardMidiFile(file, std::wstring{}, options);

        // Every track's clip starts at the start of the file, so the notes are already from time 0.
        for (auto& clip : imported.Clips)
        {
            for (auto const& note : clip.Notes)
            {
                if (pasted.Notes.size() >= MaximumPastedNotes)
                {
                    ++pasted.SkippedNotes;
                    continue;
                }

                pasted.Notes.push_back(note);
            }
        }

        pasted.Truncated = read.Truncated;
        Finish(pasted);
        return pasted;
    }

    _Use_decl_annotations_
    PastedNotes ReadNotesText(std::wstring_view text, int64_t stepTicks)
    {
        PastedNotes pasted{};

        if (text.size() > MaximumNoteClipboardBytes)
        {
            pasted.Status = PastedNotesStatus::TooLarge;
            return pasted;
        }

        auto const step = std::max<int64_t>(1, stepTicks);

        size_t skipped{ 0 };
        auto const messages = ReadUmpWordText(text, skipped);

        // Notes still waiting for their note off, by channel and number, oldest first.
        std::unordered_map<uint32_t, std::deque<size_t>> open{};
        int64_t at{ 0 };

        for (auto const& message : messages)
        {
            auto const word0 = message.Words[0];
            auto const type = word0 >> 28;
            auto const status = (word0 >> 20) & 0x0F;

            if ((type != 0x2 && type != 0x4) || (status != 0x8 && status != 0x9) || message.WordCount < (type == 0x4 ? 2 : 1))
            {
                continue;
            }

            auto const channel = static_cast<uint8_t>((word0 >> 16) & 0x0F);
            auto const number = static_cast<uint8_t>((word0 >> 8) & 0x7F);
            auto const key = (static_cast<uint32_t>(channel) << 7) | number;

            // A MIDI 1.0 note on at velocity 0 is a note off. A MIDI 2.0 one is a note on.
            auto const midi1Velocity = static_cast<uint8_t>(word0 & 0x7F);
            auto const isOn = status == 0x9 && (type == 0x4 || midi1Velocity > 0);
            auto const velocity = type == 0x4 ? static_cast<uint16_t>(message.Words[1] >> 16) : static_cast<uint16_t>(ScaleUp(midi1Velocity, 7, 16));

            if (isOn)
            {
                Note note{};
                note.Tick = at;
                note.Length = step;
                note.Channel = channel;
                note.Number = number;
                note.Velocity = velocity;
                note.ReleaseVelocity = 0x8000;

                if (type == 0x4)
                {
                    note.AttributeType = static_cast<uint8_t>(word0 & 0xFF);
                    note.AttributeData = static_cast<uint16_t>(message.Words[1] & 0xFFFF);
                }

                open[key].push_back(pasted.Notes.size());
                pasted.Notes.push_back(note);
                at += step;
            }
            else if (auto found = open.find(key); found != open.end() && !found->second.empty())
            {
                pasted.Notes[found->second.front()].ReleaseVelocity = status == 0x8 ? velocity : uint16_t{ 0 };
                found->second.pop_front();
            }
        }

        pasted.Truncated = messages.size() >= 1000000;
        Finish(pasted);
        return pasted;
    }

    _Use_decl_annotations_
    std::vector<Note> PlacePastedNotes(std::vector<Note> const& notes, int64_t tick)
    {
        auto const maximumTick = SequenceLimits{}.MaximumTick;
        std::vector<Note> placed{};
        placed.reserve(notes.size());

        for (auto note : notes)
        {
            if (note.Tick < 0 || tick > maximumTick - note.Tick || note.Tick + tick >= maximumTick || note.Tick + tick < 0)
            {
                continue;
            }

            note.Tick += tick;
            note.Length = std::clamp<int64_t>(note.Length, 1, maximumTick - note.Tick);
            placed.push_back(note);
        }

        std::stable_sort(placed.begin(), placed.end(), [](Note const& a, Note const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
        });

        return placed;
    }
}
