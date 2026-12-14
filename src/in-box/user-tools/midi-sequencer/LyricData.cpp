// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Lyrics read back from MIDI 2.0 Lyric Data and Ruby Data messages (M2-104 sections 7.5.10 to
// 7.5.13), the way a MIDI Clip File carries them. Everything here comes from a file, so counts
// and lengths are capped.

#include "Lyrics.h"
#include "LyricStreams.h"

#include <algorithm>
#include <map>

namespace midisequencer
{
    namespace
    {
        constexpr uint32_t FlexDataMessageType = 0xD;
        constexpr uint32_t LyricStatusBank = 0x02;
        constexpr uint8_t LyricsStatus = 0x01;
        constexpr uint8_t LyricsLanguageStatus = 0x02;
        constexpr uint8_t RubyStatus = 0x03;
        constexpr uint8_t RubyLanguageStatus = 0x04;
        constexpr size_t TextBytesPerPacket = 12;

        // No syllable or language tag needs more than this.
        constexpr size_t MaximumTextBytes = 4096;

        enum class PacketFormat : uint32_t
        {
            Complete = 0,
            Start = 1,
            Continue = 2,
            End = 3,
        };

        LyricEnd Stronger(_In_ LyricEnd a, _In_ LyricEnd b) noexcept
        {
            return static_cast<uint8_t>(a) >= static_cast<uint8_t>(b) ? a : b;
        }

        bool IsLyricMessage(_In_ ClipEvent const& event) noexcept
        {
            auto const word0 = event.Words[0];
            auto const status = word0 & 0xFF;

            return event.WordCount == 4 && (word0 >> 28) == FlexDataMessageType && ((word0 >> 20) & 3) <= 1 && ((word0 >> 8) & 0xFF) == LyricStatusBank &&
                status >= LyricsStatus && status <= RubyLanguageStatus;
        }

        PacketFormat FormOf(_In_ ClipEvent const& event) noexcept
        {
            return static_cast<PacketFormat>((event.Words[0] >> 22) & 0x03);
        }

        // Keep groups apart while reassembling a file, even when they use the same channel.
        constexpr uint32_t GroupAddress = 0x10;
        uint32_t AddressOf(_In_ ClipEvent const& event) noexcept
        {
            auto const word0 = event.Words[0];
            auto const group = (word0 >> 24) & 0x0F;
            return (group << 5) | (((word0 >> 20) & 0x03) == 1 ? GroupAddress : (word0 >> 16) & 0x0F);
        }

        // One message's text, from a Complete message or from Start, Continue and End.
        struct MessageText
        {
            int64_t Tick{ 0 };
            uint8_t Status{ 0 };
            std::string Bytes{};

            // A Complete message with no text, which keeps the syllable before sounding.
            bool Melisma{ false };
        };

        std::vector<MessageText> CollectTexts(_In_ std::vector<ClipEvent> const& events, _In_ uint32_t address, _In_ size_t maximum)
        {
            std::vector<MessageText> texts{};
            std::map<uint8_t, MessageText> open{};

            for (auto const& event : events)
            {
                if (texts.size() >= maximum)
                {
                    break;
                }

                if (!IsLyricMessage(event) || AddressOf(event) != address)
                {
                    continue;
                }

                auto const status = static_cast<uint8_t>(event.Words[0] & 0xFF);
                auto const form = FormOf(event);

                if (form == PacketFormat::Complete || form == PacketFormat::Start)
                {
                    open[status] = MessageText{ event.Tick, status, std::string{}, false };
                }

                auto const found = open.find(status);

                // A Continue or an End with no Start before it.
                if (found == open.end())
                {
                    continue;
                }

                auto& text = found->second;
                auto const before = text.Bytes.size();

                // A 0 byte ends the text, and the rest of the message is padding.
                for (size_t i = 0; i < TextBytesPerPacket; ++i)
                {
                    auto const value = static_cast<char>((event.Words[1 + i / 4] >> (24 - 8 * (i % 4))) & 0xFF);

                    if (value == 0)
                    {
                        break;
                    }

                    if (text.Bytes.size() < MaximumTextBytes)
                    {
                        text.Bytes.push_back(value);
                    }
                }

                if (form == PacketFormat::Complete || form == PacketFormat::End)
                {
                    text.Melisma = form == PacketFormat::Complete && text.Bytes.size() == before;
                    texts.push_back(std::move(text));
                    open.erase(found);
                }
            }

            return texts;
        }

        // The breaks at the start of a text, which belong to the syllable before it.
        LyricEnd TakeLeadingBreaks(_Inout_ std::wstring& text)
        {
            LyricEnd end{ LyricEnd::None };
            size_t lead{ 0 };

            for (; lead < text.size(); ++lead)
            {
                auto const c = text[lead];

                if (c == L'\n')
                {
                    end = LyricEnd::Paragraph;
                }
                else if (c == L'\r')
                {
                    end = Stronger(end, LyricEnd::Line);
                }
                else if (c == L' ' || c == L'\t')
                {
                    end = Stronger(end, LyricEnd::Word);
                }
                else
                {
                    break;
                }
            }

            text.erase(0, lead);
            return end;
        }

        // What follows the text: a space ends a word, a carriage return a line, and a carriage
        // return and a line feed a verse.
        LyricEnd TakeEnd(_Inout_ std::wstring& text)
        {
            LyricEnd end{ LyricEnd::None };

            while (!text.empty())
            {
                auto const c = text.back();

                if (c == L'\n')
                {
                    end = LyricEnd::Paragraph;
                }
                else if (c == L'\r')
                {
                    end = Stronger(end, LyricEnd::Line);
                }
                else if (c == L' ' || c == L'\t')
                {
                    end = Stronger(end, LyricEnd::Word);
                }
                else
                {
                    break;
                }

                text.pop_back();
            }

            return end;
        }

        void AddSyllable(_Inout_ std::vector<Lyric>& syllables, _In_ MessageText const& message, _In_ size_t maximum)
        {
            if (message.Melisma)
            {
                if (syllables.size() < maximum)
                {
                    syllables.push_back(Lyric{ std::max<int64_t>(0, message.Tick), std::wstring{}, LyricEnd::None });
                }

                return;
            }

            auto text = FromUtf8(message.Bytes);
            auto const before = TakeLeadingBreaks(text);

            if (before != LyricEnd::None && !syllables.empty())
            {
                syllables.back().End = Stronger(syllables.back().End, before);
            }

            auto const end = TakeEnd(text);

            // Only a break: the end of the word a melisma finished, or of a line.
            if (text.empty())
            {
                if (!syllables.empty())
                {
                    syllables.back().End = Stronger(syllables.back().End, end);
                }

                return;
            }

            if (syllables.size() < maximum)
            {
                syllables.push_back(Lyric{ std::max<int64_t>(0, message.Tick), std::move(text), end });
            }
        }
    }

    static LyricStream ReadLyricAddress(_In_ Clip const& clip, _In_ uint32_t address, _In_ size_t maximum, _In_ size_t maximumText)
    {
        LyricStream lyrics{};
        std::vector<std::pair<int64_t, std::wstring>> rubies{};

        for (auto const& message : CollectTexts(clip.Events, address, maximum * 4))
        {
            switch (message.Status)
            {
            case LyricsStatus:
                AddSyllable(lyrics.Syllables, message, maximum);
                break;

            case LyricsLanguageStatus:
                if (lyrics.Language.empty())
                {
                    lyrics.Language = FromUtf8(message.Bytes);
                }
                break;

            case RubyStatus:
            {
                auto ruby = FromUtf8(message.Bytes);
                TakeLeadingBreaks(ruby);
                TakeEnd(ruby);

                if (!message.Melisma && !ruby.empty() && rubies.size() < maximum)
                {
                    rubies.emplace_back(message.Tick, std::move(ruby));
                }

                break;
            }

            case RubyLanguageStatus:
                if (lyrics.RubyLanguage.empty())
                {
                    lyrics.RubyLanguage = FromUtf8(message.Bytes);
                }
                break;

            default:
                break;
            }
        }

        auto& syllables = lyrics.Syllables;
        std::stable_sort(syllables.begin(), syllables.end(), [](Lyric const& a, Lyric const& b) { return a.Tick < b.Tick; });

        // Ruby reads the syllable being sung when it arrives: the one at its tick, or before it.
        for (auto& [tick, ruby] : rubies)
        {
            auto const after = std::upper_bound(syllables.begin(), syllables.end(), tick,
                [](int64_t value, Lyric const& syllable) { return value < syllable.Tick; });

            if (after != syllables.begin())
            {
                auto& read = *(after - 1);

                if (read.Ruby.size() < maximumText)
                {
                    read.Ruby += ruby;
                }
            }
        }

        return lyrics;
    }

    _Use_decl_annotations_
    std::optional<LyricsTrack> TakeLyricsFromClip(Clip& clip, SequenceLimits const& limits)
    {
        std::map<uint32_t, size_t> counts{};
        for (auto const& event : clip.Events)
        {
            auto const form = FormOf(event);
            if (IsLyricMessage(event) && (event.Words[0] & 0xFF) == LyricsStatus && (form == PacketFormat::Complete || form == PacketFormat::Start))
            {
                ++counts[AddressOf(event)];
            }
        }
        if (counts.empty()) { return std::nullopt; }

        auto const busiest = std::max_element(counts.begin(), counts.end(),
            [](auto const& a, auto const& b) { return a.second < b.second; })->first;

        // A channel brings every channel in its group that has words, lowest first: what this app
        // sends for a song with more than one stream.
        std::vector<uint32_t> addresses{};
        auto const groupAddressed = (busiest & 0x10u) != 0;

        if (groupAddressed)
        {
            addresses.push_back(busiest);
        }
        else
        {
            for (uint32_t channel = 0; channel < 16; ++channel)
            {
                if (auto const candidate = (busiest & ~0x1Fu) | channel; counts.contains(candidate))
                {
                    addresses.push_back(candidate);
                }
            }
        }

        LyricsTrack lyrics{};
        std::vector<uint32_t> taken{};

        for (auto const address : addresses)
        {
            if (taken.size() >= MaximumLyricStreams)
            {
                break;
            }

            auto part = ReadLyricAddress(clip, address, limits.MaximumLyrics - LyricSyllableCount(lyrics), limits.MaximumTextLength);

            if (part.Syllables.empty())
            {
                continue;
            }

            std::optional<uint8_t> channel{};
            if (!groupAddressed) { channel = static_cast<uint8_t>(address & 0x0Fu); }

            if (taken.empty())
            {
                lyrics.Syllables = std::move(part.Syllables);
                lyrics.Language = std::move(part.Language);
                lyrics.RubyLanguage = std::move(part.RubyLanguage);
                lyrics.Channel = channel;
            }
            else
            {
                part.Id = NewId(L"ly");
                part.Channel = channel;
                lyrics.Streams.push_back(std::move(part));
            }

            taken.push_back(address);
        }

        if (taken.empty()) { return std::nullopt; }

        std::erase_if(clip.Events, [&taken](ClipEvent const& event)
        {
            return IsLyricMessage(event) && std::find(taken.begin(), taken.end(), AddressOf(event)) != taken.end();
        });

        NormalizeLyrics(lyrics, limits);
        return lyrics;
    }
}
