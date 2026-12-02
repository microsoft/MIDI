// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

// Windows MIDI Services sample code
//
// FOCUS OF THIS SAMPLE: copying and pasting MIDI notes on the Windows clipboard
// in the formats Windows MIDI Sequencer writes and reads.
//
//   "MIDI 2.0 Clip File"   the bytes of a MIDI Clip File (.midi2): MIDI 2.0 notes, timed
//   "Standard MIDI File"   the bytes of a format 0 Standard MIDI File (.mid): MIDI 1.0 notes, timed
//   CF_UNICODETEXT         one Universal MIDI Packet a line, as hex words: no times
//
// The formats are described at https://microsoft.github.io/MIDI/kb/midi-clipboard-formats/
//
// This is plain Win32. It doesn't need the Windows MIDI Services SDK or WinRT,
// it never connects to the MIDI service, and it makes no sound.
//
//   midi-clipboard-cpp copy     puts two notes on the clipboard in all three formats
//   midi-clipboard-cpp paste    reads the "MIDI 2.0 Clip File" on the clipboard
//   midi-clipboard-cpp show     prints the bytes "copy" would write, and checks the
//                               reader against them, without touching the clipboard
//   midi-clipboard-cpp          copy, then paste
//
// Try "copy", then paste into Windows MIDI Sequencer. Or copy notes in Windows
// MIDI Sequencer, then run "paste".
//
// EVERYTHING ON THE CLIPBOARD CAME FROM SOME OTHER APP. The reader below treats
// it as untrusted: it caps sizes and counts, checks every length, and keeps what
// it read when the data ends early.

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <deque>
#include <map>
#include <span>
#include <string>
#include <tuple>
#include <vector>

namespace
{
    // Registered clipboard format names. Register them with these exact names.
    constexpr wchar_t ClipFileFormatName[] = L"MIDI 2.0 Clip File";
    constexpr wchar_t StandardMidiFileFormatName[] = L"Standard MIDI File";

    // Limits for reading. Anything bigger isn't read at all.
    constexpr size_t MaximumClipboardBytes = 16 * 1024 * 1024;
    constexpr size_t MaximumMessages = 4'000'000;
    constexpr size_t MaximumNotes = 500'000;
    constexpr size_t MaximumNameBytes = 4096;

    constexpr uint16_t TicksPerQuarterNote = 960;

    struct Note
    {
        uint64_t Tick{ 0 };             // from the start of the copy
        uint64_t Length{ 0 };
        uint8_t Group{ 0 };             // 0 to 15 (people count these from 1)
        uint8_t Channel{ 0 };           // 0 to 15 (people count these from 1)
        uint8_t Number{ 60 };           // 60 is middle C
        uint16_t Velocity{ 0xC000 };    // 16 bits
        uint8_t AttributeType{ 0 };     // 0 = no attribute
        uint16_t AttributeData{ 0 };
        uint16_t ReleaseVelocity{ 0x8000 };
    };

    // ---- writing ----------------------------------------------------------

    void AppendWord(std::vector<uint8_t>& bytes, uint32_t word)
    {
        // A clip file is big endian.
        bytes.push_back(static_cast<uint8_t>(word >> 24));
        bytes.push_back(static_cast<uint8_t>(word >> 16));
        bytes.push_back(static_cast<uint8_t>(word >> 8));
        bytes.push_back(static_cast<uint8_t>(word));
    }

    // A Delta Clockstamp holds 20 bits. A longer gap is a full one, then a NOOP,
    // then the rest (M2-116-U section 3.2.2).
    void AppendDelta(std::vector<uint8_t>& bytes, uint64_t ticks)
    {
        while (ticks > 0xFFFFF)
        {
            AppendWord(bytes, 0x004FFFFF);
            AppendWord(bytes, 0x00000000);
            ticks -= 0xFFFFF;
        }

        AppendWord(bytes, 0x00400000 | static_cast<uint32_t>(ticks));
    }

    struct NoteMessage
    {
        uint64_t Tick{ 0 };
        bool On{ false };
        size_t Index{ 0 };
        uint32_t Words[2]{};
    };

    // Every note on and note off, in the order all three formats use: by time,
    // and at one time note offs first, so a note that ends where the same note
    // starts again pairs up right.
    std::vector<NoteMessage> NoteMessages(std::vector<Note> const& notes)
    {
        std::vector<NoteMessage> messages{};

        for (size_t i = 0; i < notes.size(); ++i)
        {
            auto const& note = notes[i];
            auto const address = (static_cast<uint32_t>(note.Group & 0x0F) << 24) |
                (static_cast<uint32_t>(note.Channel & 0x0F) << 16) |
                (static_cast<uint32_t>(note.Number & 0x7F) << 8);

            NoteMessage on{ note.Tick, true, i };
            on.Words[0] = 0x40900000 | address | note.AttributeType;
            on.Words[1] = (static_cast<uint32_t>(note.Velocity) << 16) | note.AttributeData;
            messages.push_back(on);

            NoteMessage off{ note.Tick + std::max<uint64_t>(1, note.Length), false, i };
            off.Words[0] = 0x40800000 | address;
            off.Words[1] = static_cast<uint32_t>(note.ReleaseVelocity) << 16;
            messages.push_back(off);
        }

        std::stable_sort(messages.begin(), messages.end(), [](NoteMessage const& a, NoteMessage const& b)
        {
            return std::tie(a.Tick, a.On, a.Index) < std::tie(b.Tick, b.On, b.Index);
        });

        return messages;
    }

    // Tempo and time signature go in the header for reference. The name is UTF-8.
    std::vector<uint8_t> WriteClipFile(std::vector<Note> const& notes, std::string const& nameUtf8, double beatsPerMinute, uint8_t numerator, uint8_t denominatorPowerOfTwo)
    {
        std::vector<uint8_t> bytes{ 'S', 'M', 'F', '2', 'C', 'L', 'I', 'P' };

        // DCS 0, then Delta Clockstamp Ticks Per Quarter Note.
        AppendDelta(bytes, 0);
        AppendWord(bytes, 0x00300000 | TicksPerQuarterNote);

        // Clip Configuration Header: Set Tempo (10 ns units per quarter note),
        // then Set Time Signature. Both are Flex Data sent to the whole group.
        AppendDelta(bytes, 0);
        AppendWord(bytes, 0xD0100000);
        AppendWord(bytes, static_cast<uint32_t>(6.0e9 / beatsPerMinute + 0.5));
        AppendWord(bytes, 0);
        AppendWord(bytes, 0);

        AppendDelta(bytes, 0);
        AppendWord(bytes, 0xD0100001);
        AppendWord(bytes, (static_cast<uint32_t>(numerator) << 24) | (static_cast<uint32_t>(denominatorPowerOfTwo) << 16) | (8u << 8));
        AppendWord(bytes, 0);
        AppendWord(bytes, 0);

        // Start of Clip. Time 0 is the start of the first copied note.
        AppendDelta(bytes, 0);
        AppendWord(bytes, 0xF0200000);
        AppendWord(bytes, 0);
        AppendWord(bytes, 0);
        AppendWord(bytes, 0);

        // MIDI Clip Name: Flex Data text, status bank 1, status 3, 12 bytes a packet.
        auto const packets = (nameUtf8.size() + 11) / 12;

        for (size_t packet = 0; packet < packets; ++packet)
        {
            uint32_t form{ 0 };                 // 0 = complete in one packet

            if (packets > 1)
            {
                form = packet == 0 ? 1u : (packet + 1 == packets ? 3u : 2u);
            }

            uint32_t words[4]{ 0xD0100103 | (form << 22), 0, 0, 0 };

            for (size_t i = 0; i < 12; ++i)
            {
                auto const at = packet * 12 + i;
                auto const value = at < nameUtf8.size() ? static_cast<uint8_t>(nameUtf8[at]) : 0u;
                words[1 + i / 4] |= static_cast<uint32_t>(value) << (24 - 8 * (i % 4));
            }

            AppendDelta(bytes, 0);

            for (auto const word : words)
            {
                AppendWord(bytes, word);
            }
        }

        uint64_t last{ 0 };

        for (auto const& message : NoteMessages(notes))
        {
            AppendDelta(bytes, message.Tick - last);
            AppendWord(bytes, message.Words[0]);
            AppendWord(bytes, message.Words[1]);
            last = message.Tick;
        }

        // End of Clip, at the end of the last note. Nothing follows it.
        AppendDelta(bytes, 0);
        AppendWord(bytes, 0xF0210000);
        AppendWord(bytes, 0);
        AppendWord(bytes, 0);
        AppendWord(bytes, 0);

        return bytes;
    }

    void AppendVariableLength(std::vector<uint8_t>& bytes, uint32_t value)
    {
        uint8_t groups[5]{};
        int count{ 0 };

        do
        {
            groups[count++] = static_cast<uint8_t>(value & 0x7F);
            value >>= 7;
        } while (value != 0 && count < 5);

        while (count-- > 0)
        {
            bytes.push_back(static_cast<uint8_t>(groups[count] | (count > 0 ? 0x80 : 0x00)));
        }
    }

    // A format 0 Standard MIDI File for apps that only know MIDI 1.0. Group and
    // note attributes don't fit, and 16-bit velocities become 7-bit (M2-115).
    std::vector<uint8_t> WriteStandardMidiFile(std::vector<Note> const& notes, std::string const& nameUtf8, double beatsPerMinute, uint8_t numerator, uint8_t denominatorPowerOfTwo)
    {
        std::vector<uint8_t> track{};

        if (!nameUtf8.empty())
        {
            track.insert(track.end(), { 0x00, 0xFF, 0x03 });
            AppendVariableLength(track, static_cast<uint32_t>(nameUtf8.size()));
            track.insert(track.end(), nameUtf8.begin(), nameUtf8.end());
        }

        track.insert(track.end(), { 0x00, 0xFF, 0x58, 0x04, numerator, denominatorPowerOfTwo, 0x18, 0x08 });

        auto const microseconds = static_cast<uint32_t>(60'000'000.0 / beatsPerMinute + 0.5);
        track.insert(track.end(), { 0x00, 0xFF, 0x51, 0x03,
            static_cast<uint8_t>(microseconds >> 16), static_cast<uint8_t>(microseconds >> 8), static_cast<uint8_t>(microseconds) });

        uint64_t last{ 0 };

        for (auto const& message : NoteMessages(notes))
        {
            auto const channel = static_cast<uint8_t>((message.Words[0] >> 16) & 0x0F);
            auto const number = static_cast<uint8_t>((message.Words[0] >> 8) & 0x7F);
            auto velocity = static_cast<uint8_t>(message.Words[1] >> 25);

            // A MIDI 1.0 note on at velocity 0 is a note off, so the quietest note on is 1.
            if (message.On && velocity == 0)
            {
                velocity = 1;
            }

            AppendVariableLength(track, static_cast<uint32_t>(std::min<uint64_t>(message.Tick - last, 0x0FFFFFFF)));
            track.push_back(static_cast<uint8_t>((message.On ? 0x90 : 0x80) | channel));
            track.push_back(number);
            track.push_back(velocity);
            last = message.Tick;
        }

        track.insert(track.end(), { 0x00, 0xFF, 0x2F, 0x00 });

        std::vector<uint8_t> bytes{ 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1,
            static_cast<uint8_t>(TicksPerQuarterNote >> 8), static_cast<uint8_t>(TicksPerQuarterNote & 0xFF),
            'M', 'T', 'r', 'k' };

        AppendWord(bytes, static_cast<uint32_t>(track.size()));
        bytes.insert(bytes.end(), track.begin(), track.end());
        return bytes;
    }

    // What Windows MIDI Monitor's "Copy as UMP words" writes: one message a line.
    std::wstring WriteUmpWordText(std::vector<Note> const& notes)
    {
        std::wstring text{};
        wchar_t line[32]{};

        for (auto const& message : NoteMessages(notes))
        {
            swprintf_s(line, L"%08X %08X\r\n", message.Words[0], message.Words[1]);
            text += line;
        }

        return text;
    }

    // ---- reading ----------------------------------------------------------

    // Words in a Universal MIDI Packet, from its message type (M2-104-UM).
    uint32_t UmpWordCount(uint32_t firstWord)
    {
        static constexpr uint8_t counts[16]{ 1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4 };
        return counts[firstWord >> 28];
    }

    // M2-115 Min-Center-Max upscaling, for MIDI 1.0 notes in a clip file.
    uint16_t Scale7To16(uint8_t value)
    {
        value &= 0x7F;
        auto const shifted = static_cast<uint16_t>(value << 9);

        if (value <= 64)
        {
            return shifted;
        }

        auto const repeat = static_cast<uint16_t>(value & 0x3F);
        return static_cast<uint16_t>(shifted | (repeat << 3) | (repeat >> 3));
    }

    enum class ReadStatus
    {
        Read,
        NotAClipFile,
        TooLarge,
    };

    struct PastedClip
    {
        ReadStatus Status{ ReadStatus::NotAClipFile };
        uint16_t TicksPerQuarterNote{ 960 };
        double BeatsPerMinute{ 0 };     // 0 when the header had no Set Tempo
        std::string NameUtf8{};
        std::vector<Note> Notes{};      // in the file's ticks, from Start of Clip
        uint64_t EndTick{ 0 };
        bool Truncated{ false };        // the data ended before End of Clip
        size_t SkippedNotes{ 0 };       // over MaximumNotes
    };

    PastedClip ReadClipFile(std::span<uint8_t const> bytes)
    {
        PastedClip pasted{};

        if (bytes.size() > MaximumClipboardBytes)
        {
            pasted.Status = ReadStatus::TooLarge;
            return pasted;
        }

        static constexpr uint8_t header[8]{ 'S', 'M', 'F', '2', 'C', 'L', 'I', 'P' };

        if (bytes.size() < sizeof(header) || !std::equal(std::begin(header), std::end(header), bytes.begin()))
        {
            return pasted;
        }

        pasted.Status = ReadStatus::Read;

        auto readWord = [&bytes](size_t at)
        {
            return (static_cast<uint32_t>(bytes[at]) << 24) | (static_cast<uint32_t>(bytes[at + 1]) << 16) |
                (static_cast<uint32_t>(bytes[at + 2]) << 8) | static_cast<uint32_t>(bytes[at + 3]);
        };

        // Note ons still waiting for their note off, oldest first, by group, channel and note.
        std::map<uint32_t, std::deque<size_t>> open{};

        bool inClip{ false };
        bool ended{ false };
        uint64_t tick{ 0 };            // 64 bits: a hostile file can add up to far more than 32
        uint64_t clipStart{ 0 };
        size_t messages{ 0 };
        size_t position{ sizeof(header) };
        std::string name{};

        while (!ended)
        {
            if (position + 4 > bytes.size())
            {
                pasted.Truncated = true;
                break;
            }

            uint32_t words[4]{ readWord(position) };
            auto const count = UmpWordCount(words[0]);

            // Every length is a claim to check against the bytes that are really there.
            if (position + static_cast<size_t>(count) * 4 > bytes.size())
            {
                pasted.Truncated = true;
                break;
            }

            for (uint32_t i = 1; i < count; ++i)
            {
                words[i] = readWord(position + static_cast<size_t>(i) * 4);
            }

            position += static_cast<size_t>(count) * 4;

            if (++messages > MaximumMessages)
            {
                pasted.Truncated = true;
                break;
            }

            auto const messageType = words[0] >> 28;
            auto const status4 = (words[0] >> 20) & 0x0F;

            if (messageType == 0x0)
            {
                if (status4 == 0x4)
                {
                    tick += words[0] & 0xFFFFF;                         // Delta Clockstamp
                }
                else if (status4 == 0x3)
                {
                    auto const ticks = static_cast<uint16_t>(words[0] & 0xFFFF);
                    pasted.TicksPerQuarterNote = ticks == 0 ? uint16_t{ 960 } : ticks;  // 0 is reserved
                }

                continue;
            }

            if (messageType == 0xF)
            {
                auto const status = (words[0] >> 16) & 0x3FF;

                if (status == 0x20 && !inClip)
                {
                    inClip = true;
                    clipStart = tick;
                }
                else if (status == 0x21 && inClip)
                {
                    ended = true;
                }

                continue;
            }

            // Set Tempo in the Clip Configuration Header, for reference.
            if (!inClip && messageType == 0xD && (words[0] & 0xFFFF) == 0x0000 && words[1] != 0)
            {
                pasted.BeatsPerMinute = 6.0e9 / static_cast<double>(words[1]);
                continue;
            }

            if (!inClip)
            {
                continue;
            }

            auto const at = tick - clipStart;

            // MIDI Clip Name: Flex Data, status bank 1, status 3. Form 0 and 1 start
            // the text, and 0 and 3 finish it.
            if (messageType == 0xD && ((words[0] >> 8) & 0xFF) == 0x01 && (words[0] & 0xFF) == 0x03)
            {
                auto const form = (words[0] >> 22) & 0x03;

                if (form == 0 || form == 1)
                {
                    name.clear();
                }

                for (size_t i = 0; i < 12; ++i)
                {
                    auto const value = static_cast<char>((words[1 + i / 4] >> (24 - 8 * (i % 4))) & 0xFF);

                    if (value == 0)
                    {
                        break;
                    }

                    if (name.size() < MaximumNameBytes)
                    {
                        name.push_back(value);
                    }
                }

                if ((form == 0 || form == 3) && pasted.NameUtf8.empty())
                {
                    pasted.NameUtf8 = name;
                }

                continue;
            }

            // Notes: MIDI 2.0 (message type 4) and MIDI 1.0 (message type 2).
            // Everything else is skipped.
            if ((messageType != 0x4 && messageType != 0x2) || (status4 != 0x9 && status4 != 0x8))
            {
                continue;
            }

            Note note{};
            note.Tick = at;
            note.Group = static_cast<uint8_t>((words[0] >> 24) & 0x0F);
            note.Channel = static_cast<uint8_t>((words[0] >> 16) & 0x0F);
            note.Number = static_cast<uint8_t>((words[0] >> 8) & 0x7F);

            auto const key = (static_cast<uint32_t>(note.Group) << 11) | (static_cast<uint32_t>(note.Channel) << 7) | note.Number;
            bool isOn{ false };
            uint16_t velocity{ 0 };

            if (messageType == 0x4)
            {
                // A MIDI 2.0 note on at velocity 0 is still a note on.
                isOn = status4 == 0x9;
                velocity = static_cast<uint16_t>(words[1] >> 16);
                note.AttributeType = static_cast<uint8_t>(words[0] & 0xFF);
                note.AttributeData = static_cast<uint16_t>(words[1] & 0xFFFF);
            }
            else
            {
                // A MIDI 1.0 note on at velocity 0 is a note off.
                auto const velocity7 = static_cast<uint8_t>(words[0] & 0x7F);
                isOn = status4 == 0x9 && velocity7 > 0;
                velocity = isOn || status4 == 0x8 ? Scale7To16(velocity7) : uint16_t{ 0 };
            }

            if (isOn)
            {
                if (pasted.Notes.size() >= MaximumNotes)
                {
                    ++pasted.SkippedNotes;
                    continue;
                }

                note.Velocity = velocity;
                open[key].push_back(pasted.Notes.size());
                pasted.Notes.push_back(note);
            }
            else if (auto found = open.find(key); found != open.end() && !found->second.empty())
            {
                auto& started = pasted.Notes[found->second.front()];
                started.Length = std::max<uint64_t>(1, at - started.Tick);
                started.ReleaseVelocity = velocity;
                found->second.pop_front();
            }
        }

        // With no End of Clip, the clip ends where the data ends.
        pasted.EndTick = tick > clipStart ? tick - clipStart : 0;

        if (!ended)
        {
            pasted.Truncated = true;
        }

        // A note with no note off ends at End of Clip.
        for (auto const& [key, waiting] : open)
        {
            for (auto const index : waiting)
            {
                auto& note = pasted.Notes[index];
                note.Length = pasted.EndTick > note.Tick ? pasted.EndTick - note.Tick : 1;
            }
        }

        return pasted;
    }

    // ---- the Windows clipboard --------------------------------------------

    // Another app can have the clipboard open for a moment, so try a few times.
    bool OpenClipboardWithRetry(HWND owner)
    {
        for (int attempt = 0; attempt < 10; ++attempt)
        {
            if (OpenClipboard(owner))
            {
                return true;
            }

            Sleep(50);
        }

        return false;
    }

    bool SetClipboardBytes(UINT format, void const* data, size_t size)
    {
        auto const memory = GlobalAlloc(GMEM_MOVEABLE, size);

        if (memory == nullptr)
        {
            return false;
        }

        auto const locked = GlobalLock(memory);

        if (locked == nullptr)
        {
            GlobalFree(memory);
            return false;
        }

        memcpy(locked, data, size);
        GlobalUnlock(memory);

        // Once SetClipboardData succeeds, the clipboard owns the memory.
        if (SetClipboardData(format, memory) == nullptr)
        {
            GlobalFree(memory);
            return false;
        }

        return true;
    }

    // Two notes, a quarter note each at 960 ticks per quarter note: middle C, then E.
    std::vector<Note> const SampleNotes{
        Note{ 0, 960, 0, 0, 60, 0xC000, 0, 0, 0x8000 },
        Note{ 960, 960, 0, 0, 64, 0xA000, 0, 0, 0x8000 },
    };

    std::string const SampleName{ "Two notes" };

    void PrintHex(char const* title, std::vector<uint8_t> const& bytes)
    {
        printf("%s, %zu bytes:", title, bytes.size());

        for (size_t i = 0; i < bytes.size(); ++i)
        {
            printf(i % 16 == 0 ? "\n  %02X" : " %02X", bytes[i]);
        }

        printf("\n");
    }

    // Prints what "copy" would put on the clipboard, and checks the reader
    // against it, without touching the clipboard.
    int Show()
    {
        auto const clipFile = WriteClipFile(SampleNotes, SampleName, 120.0, 4, 2);
        PrintHex("MIDI 2.0 Clip File", clipFile);
        PrintHex("Standard MIDI File", WriteStandardMidiFile(SampleNotes, SampleName, 120.0, 4, 2));

        // printf turns \n into CR LF itself, so leave out the text's own CRs here.
        auto text = WriteUmpWordText(SampleNotes);
        std::erase(text, L'\r');
        printf("Text:\n%ls", text.c_str());

        auto const pasted = ReadClipFile(clipFile);
        auto ok = pasted.Status == ReadStatus::Read && !pasted.Truncated && pasted.NameUtf8 == SampleName &&
            pasted.Notes.size() == SampleNotes.size() && pasted.EndTick == 1920;

        for (size_t i = 0; ok && i < SampleNotes.size(); ++i)
        {
            auto const& a = SampleNotes[i];
            auto const& b = pasted.Notes[i];
            ok = a.Tick == b.Tick && a.Length == b.Length && a.Number == b.Number && a.Velocity == b.Velocity && a.ReleaseVelocity == b.ReleaseVelocity;
        }

        // Cut short at every length: the reader has to stop cleanly every time.
        for (size_t size = 0; ok && size < clipFile.size(); ++size)
        {
            auto const part = ReadClipFile(std::span<uint8_t const>{ clipFile.data(), size });
            ok = size < 8 ? part.Status == ReadStatus::NotAClipFile : (part.Status == ReadStatus::Read && part.Truncated);
        }

        // Damage each byte in turn: the reader has to cope with whatever it finds.
        for (size_t at = 8; ok && at < clipFile.size(); ++at)
        {
            auto damaged = clipFile;
            damaged[at] ^= 0xFF;
            ok = ReadClipFile(damaged).Status == ReadStatus::Read;
        }

        printf("Read back: %s\n", ok ? "every check passed" : "FAILED");
        return ok ? 0 : 1;
    }

    int Copy(HWND owner, UINT clipFileFormat, UINT standardMidiFileFormat)
    {
        auto const clipFile = WriteClipFile(SampleNotes, SampleName, 120.0, 4, 2);
        auto const standardMidiFile = WriteStandardMidiFile(SampleNotes, SampleName, 120.0, 4, 2);
        auto const text = WriteUmpWordText(SampleNotes);

        if (!OpenClipboardWithRetry(owner))
        {
            printf("Couldn't open the clipboard.\n");
            return 1;
        }

        // Put all three on at once, so every app finds the best one it knows.
        auto const ok = EmptyClipboard() &&
            SetClipboardBytes(clipFileFormat, clipFile.data(), clipFile.size()) &&
            SetClipboardBytes(standardMidiFileFormat, standardMidiFile.data(), standardMidiFile.size()) &&
            SetClipboardBytes(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t));

        CloseClipboard();

        if (!ok)
        {
            printf("Couldn't copy the notes.\n");
            return 1;
        }

        printf("Copied 2 notes: %zu bytes of clip file, %zu bytes of Standard MIDI File, and text.\n", clipFile.size(), standardMidiFile.size());
        return 0;
    }

    int Paste(HWND owner, UINT clipFileFormat)
    {
        if (!OpenClipboardWithRetry(owner))
        {
            printf("Couldn't open the clipboard.\n");
            return 1;
        }

        std::vector<uint8_t> bytes{};
        bool tooLarge{ false };

        if (auto const memory = GetClipboardData(clipFileFormat); memory != nullptr)
        {
            // GlobalSize can be larger than the data. The reader goes by End of Clip.
            auto const size = GlobalSize(memory);

            if (size > MaximumClipboardBytes)
            {
                tooLarge = true;
            }
            else if (auto const locked = static_cast<uint8_t const*>(GlobalLock(memory)); locked != nullptr)
            {
                bytes.assign(locked, locked + size);
                GlobalUnlock(memory);
            }
        }

        CloseClipboard();

        if (tooLarge)
        {
            printf("The clip file on the clipboard is too large to read.\n");
            return 1;
        }

        auto const pasted = ReadClipFile(bytes);

        if (pasted.Status != ReadStatus::Read)
        {
            printf("There's no MIDI 2.0 Clip File on the clipboard.\n");
            return 1;
        }

        printf("Clip \"%s\", %u ticks per quarter note", pasted.NameUtf8.c_str(), pasted.TicksPerQuarterNote);

        if (pasted.BeatsPerMinute > 0)
        {
            printf(", copied at %.2f BPM", pasted.BeatsPerMinute);
        }

        printf(", %zu notes, %llu ticks long%s\n", pasted.Notes.size(), pasted.EndTick, pasted.Truncated ? " (the data ended early)" : "");

        for (auto const& note : pasted.Notes)
        {
            printf("  tick %6llu  length %6llu  group %2u  channel %2u  note %3u  velocity 0x%04X  release 0x%04X\n",
                note.Tick, note.Length, note.Group + 1u, note.Channel + 1u, note.Number, note.Velocity, note.ReleaseVelocity);
        }

        if (pasted.SkippedNotes > 0)
        {
            printf("%zu notes were left out.\n", pasted.SkippedNotes);
        }

        return 0;
    }
}

int wmain(int argc, wchar_t* argv[])
{
    SetConsoleOutputCP(CP_UTF8);

    std::wstring const command{ argc > 1 ? argv[1] : L"" };

    if (!command.empty() && command != L"copy" && command != L"paste" && command != L"show")
    {
        printf("Usage: midi-clipboard-cpp [copy | paste | show]\n");
        return 2;
    }

    if (command == L"show")
    {
        return Show();
    }

    auto const clipFileFormat = RegisterClipboardFormatW(ClipFileFormatName);
    auto const standardMidiFileFormat = RegisterClipboardFormatW(StandardMidiFileFormatName);

    if (clipFileFormat == 0 || standardMidiFileFormat == 0)
    {
        printf("Couldn't register the clipboard formats.\n");
        return 1;
    }

    // SetClipboardData needs a window to own the clipboard. A message-only window is enough.
    auto const owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (owner == nullptr)
    {
        printf("Couldn't create a window to own the clipboard.\n");
        return 1;
    }

    int result{ 0 };

    if (command.empty() || command == L"copy")
    {
        result = Copy(owner, clipFileFormat, standardMidiFileFormat);
    }

    if (result == 0 && (command.empty() || command == L"paste"))
    {
        result = Paste(owner, clipFileFormat);
    }

    DestroyWindow(owner);
    return result;
}
