// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LyricStreams.h"

#include <algorithm>
#include <functional>
#include <utility>

namespace midisequencer
{
    namespace
    {
        constexpr wchar_t StreamIdPrefix[] = L"ly";
        constexpr uint8_t LastChannel = 15;

        std::vector<Lyric> const NoSyllables{};
        std::wstring const NoText{};

        bool HasStream(_In_ LyricsTrack const& lyrics, _In_ size_t stream) noexcept
        {
            return stream >= 1 && stream <= lyrics.Streams.size();
        }

        bool AnyStreamSends(_In_ LyricsTrack const& lyrics) noexcept
        {
            return std::any_of(lyrics.Streams.begin(), lyrics.Streams.end(), [](LyricStream const& stream) { return stream.Channel.has_value(); });
        }

        // Two singers reach the same place when they're the same track, or their tracks send to
        // the same group of the same endpoint.
        bool SameAddress(_In_ Sequence const& sequence, _In_ std::wstring const& first, _In_ std::wstring const& second)
        {
            if (first == second)
            {
                return true;
            }

            auto const* a = FindTrack(sequence, first);
            auto const* b = FindTrack(sequence, second);

            return a != nullptr && b != nullptr && !a->Destination.Endpoint.IsEmpty() &&
                a->Destination.Endpoint == b->Destination.Endpoint && a->Destination.Group == b->Destination.Group;
        }

        // Every stream that would send on a channel, in order. clash is told about each that shares
        // a channel and address with one before it, which then isn't added.
        std::vector<LyricSend> ChannelSends(
            _In_ Sequence const& sequence,
            _In_ LyricsTrack const& lyrics,
            _In_ std::function<void(LyricSend const& earlier, LyricSend const& later)> const& clash)
        {
            std::vector<LyricSend> sends{};

            auto const add = [&](size_t stream, std::wstring singer, uint8_t channel)
            {
                if (singer.empty())
                {
                    return;
                }

                LyricSend send{ stream, std::move(singer), channel };

                for (auto const& earlier : sends)
                {
                    if (earlier.Channel == send.Channel && SameAddress(sequence, earlier.TrackId, send.TrackId))
                    {
                        if (clash) { clash(earlier, send); }
                        return;
                    }
                }

                sends.push_back(std::move(send));
            };

            add(0, lyrics.TrackId, lyrics.Channel.value_or(0));

            for (size_t i = 0; i < lyrics.Streams.size(); ++i)
            {
                auto const& channel = lyrics.Streams[i].Channel;

                if (channel && *channel <= LastChannel)
                {
                    add(i + 1, LyricSingerTrackId(sequence, lyrics, i + 1), *channel);
                }
            }

            return sends;
        }
    }

    _Use_decl_annotations_
    size_t LyricSyllableCount(LyricsTrack const& lyrics) noexcept
    {
        auto count = lyrics.Syllables.size();

        for (auto const& stream : lyrics.Streams)
        {
            count += stream.Syllables.size();
        }

        return count;
    }

    _Use_decl_annotations_
    size_t LyricStreamCount(LyricsTrack const& lyrics) noexcept
    {
        return 1 + lyrics.Streams.size();
    }

    _Use_decl_annotations_
    std::vector<Lyric> const& LyricStreamSyllables(LyricsTrack const& lyrics, size_t stream) noexcept
    {
        if (stream == 0) { return lyrics.Syllables; }
        return HasStream(lyrics, stream) ? lyrics.Streams[stream - 1].Syllables : NoSyllables;
    }

    _Use_decl_annotations_
    std::wstring const& LyricStreamLanguage(LyricsTrack const& lyrics, size_t stream) noexcept
    {
        if (stream == 0) { return lyrics.Language; }
        return HasStream(lyrics, stream) ? lyrics.Streams[stream - 1].Language : NoText;
    }

    _Use_decl_annotations_
    std::wstring const& LyricStreamRubyLanguage(LyricsTrack const& lyrics, size_t stream) noexcept
    {
        if (stream == 0) { return lyrics.RubyLanguage; }
        return HasStream(lyrics, stream) ? lyrics.Streams[stream - 1].RubyLanguage : NoText;
    }

    _Use_decl_annotations_
    std::wstring const& LyricStreamName(LyricsTrack const& lyrics, size_t stream) noexcept
    {
        if (stream == 0) { return lyrics.Name; }
        return HasStream(lyrics, stream) ? lyrics.Streams[stream - 1].Name : NoText;
    }

    _Use_decl_annotations_
    std::wstring const& LyricStreamId(LyricsTrack const& lyrics, size_t stream) noexcept
    {
        if (stream == 0) { return lyrics.Id; }
        return HasStream(lyrics, stream) ? lyrics.Streams[stream - 1].Id : NoText;
    }

    _Use_decl_annotations_
    std::optional<size_t> FindLyricStream(LyricsTrack const& lyrics, std::wstring_view id) noexcept
    {
        if (id.empty())
        {
            return std::nullopt;
        }

        if (lyrics.Id == id)
        {
            return size_t{ 0 };
        }

        for (size_t i = 0; i < lyrics.Streams.size(); ++i)
        {
            if (lyrics.Streams[i].Id == id)
            {
                return i + 1;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::wstring LyricSingerTrackId(Sequence const& sequence, LyricsTrack const& lyrics, size_t stream)
    {
        if (HasStream(lyrics, stream))
        {
            auto const& own = lyrics.Streams[stream - 1].TrackId;

            if (!own.empty())
            {
                if (auto const* track = FindTrack(sequence, own); track != nullptr && !track->IsFolder)
                {
                    return own;
                }
            }
        }

        return lyrics.TrackId;
    }

    _Use_decl_annotations_
    void EnsureLyricStreamIds(LyricsTrack& lyrics)
    {
        if (lyrics.Id.empty())
        {
            lyrics.Id = NewId(StreamIdPrefix);
        }

        for (auto& stream : lyrics.Streams)
        {
            if (stream.Id.empty())
            {
                stream.Id = NewId(StreamIdPrefix);
            }
        }
    }

    _Use_decl_annotations_
    bool AddLyricStream(LyricsTrack& lyrics, std::wstring language)
    {
        if (LyricStreamCount(lyrics) >= MaximumLyricStreams)
        {
            return false;
        }

        EnsureLyricStreamIds(lyrics);

        LyricStream stream{};
        stream.Id = NewId(StreamIdPrefix);
        stream.Language = std::move(language);
        lyrics.Streams.push_back(std::move(stream));
        return true;
    }

    _Use_decl_annotations_
    bool DuplicateLyricStream(LyricsTrack& lyrics, size_t stream, SequenceLimits const& limits)
    {
        if (stream >= LyricStreamCount(lyrics) || LyricStreamCount(lyrics) >= MaximumLyricStreams ||
            LyricSyllableCount(lyrics) + LyricStreamSyllables(lyrics, stream).size() > limits.MaximumLyrics)
        {
            return false;
        }

        EnsureLyricStreamIds(lyrics);

        // Built whole before it's added, since adding it can move the stream it copies.
        LyricStream copy{};
        copy.Id = NewId(StreamIdPrefix);
        copy.Name = LyricStreamName(lyrics, stream);
        copy.Language = LyricStreamLanguage(lyrics, stream);
        copy.RubyLanguage = LyricStreamRubyLanguage(lyrics, stream);
        copy.Syllables = LyricStreamSyllables(lyrics, stream);
        copy.TrackId = stream == 0 ? std::wstring{} : lyrics.Streams[stream - 1].TrackId;
        lyrics.Streams.push_back(std::move(copy));
        return true;
    }

    _Use_decl_annotations_
    bool RemoveLyricStream(LyricsTrack& lyrics, size_t stream) noexcept
    {
        if (!HasStream(lyrics, stream))
        {
            return false;
        }

        lyrics.Streams.erase(lyrics.Streams.begin() + static_cast<ptrdiff_t>(stream - 1));
        return true;
    }

    _Use_decl_annotations_
    bool SetLyricStreamAsPrimary(LyricsTrack& lyrics, size_t stream, Sequence const& sequence)
    {
        if (!HasStream(lyrics, stream))
        {
            return false;
        }

        EnsureLyricStreamIds(lyrics);

        // The main words' channel is implied while other streams send. Spelled out, it moves with
        // them, so every stream still goes out where it did.
        if (!lyrics.Channel && AnyStreamSends(lyrics))
        {
            lyrics.Channel = uint8_t{ 0 };
        }

        auto const newSinger = LyricSingerTrackId(sequence, lyrics, stream);
        auto oldSinger = lyrics.TrackId;

        // The other streams sung by the main words' singer stay with that singer.
        if (newSinger != oldSinger)
        {
            for (size_t i = 0; i < lyrics.Streams.size(); ++i)
            {
                if (i + 1 != stream && LyricSingerTrackId(sequence, lyrics, i + 1) == oldSinger)
                {
                    lyrics.Streams[i].TrackId = oldSinger;
                }
            }
        }

        auto& other = lyrics.Streams[stream - 1];

        std::swap(lyrics.Id, other.Id);
        std::swap(lyrics.Name, other.Name);
        std::swap(lyrics.Language, other.Language);
        std::swap(lyrics.RubyLanguage, other.RubyLanguage);
        std::swap(lyrics.Syllables, other.Syllables);
        std::swap(lyrics.Channel, other.Channel);
        std::swap(lyrics.Unknown, other.Unknown);

        lyrics.TrackId = newSinger;
        other.TrackId = oldSinger == newSinger ? std::wstring{} : std::move(oldSinger);
        return true;
    }

    _Use_decl_annotations_
    LyricsTrack LyricsWithOnlyStream(LyricsTrack const& lyrics, size_t stream)
    {
        LyricsTrack one{};
        one.Language = LyricStreamLanguage(lyrics, stream);
        one.RubyLanguage = LyricStreamRubyLanguage(lyrics, stream);
        one.Syllables = LyricStreamSyllables(lyrics, stream);
        one.Name = LyricStreamName(lyrics, stream);
        one.Id = LyricStreamId(lyrics, stream);
        one.TrackId = HasStream(lyrics, stream) && !lyrics.Streams[stream - 1].TrackId.empty() ? lyrics.Streams[stream - 1].TrackId : lyrics.TrackId;
        return one;
    }

    _Use_decl_annotations_
    std::vector<LyricSend> LyricStreamsToSend(Sequence const& sequence, LyricsTrack const& lyrics)
    {
        if (!AnyStreamSends(lyrics))
        {
            std::vector<LyricSend> sends{};

            if (!lyrics.TrackId.empty())
            {
                sends.push_back(LyricSend{ 0, lyrics.TrackId, std::nullopt });
            }

            return sends;
        }

        return ChannelSends(sequence, lyrics, nullptr);
    }

    _Use_decl_annotations_
    std::optional<LyricChannelClash> FindLyricChannelClash(Sequence const& sequence, LyricsTrack const& lyrics)
    {
        if (!AnyStreamSends(lyrics))
        {
            return std::nullopt;
        }

        std::optional<LyricChannelClash> found{};

        ChannelSends(sequence, lyrics, [&found](LyricSend const& earlier, LyricSend const& later)
        {
            if (!found)
            {
                found = LyricChannelClash{ earlier.Stream, later.Stream, earlier.Channel.value_or(0) };
            }
        });

        return found;
    }

    _Use_decl_annotations_
    LyricStreamsProblem CheckLyricStreams(Sequence const& sequence, LyricsTrack const& lyrics, SequenceLimits const& limits)
    {
        if (LyricStreamCount(lyrics) > MaximumLyricStreams)
        {
            return LyricStreamsProblem::TooManyStreams;
        }

        if (LyricSyllableCount(lyrics) > limits.MaximumLyrics)
        {
            return LyricStreamsProblem::TooManyWords;
        }

        for (size_t stream = 0; stream < LyricStreamCount(lyrics); ++stream)
        {
            for (auto const& syllable : LyricStreamSyllables(lyrics, stream))
            {
                if (syllable.Text.size() > limits.MaximumTextLength || syllable.Ruby.size() > limits.MaximumTextLength)
                {
                    return LyricStreamsProblem::TextTooLong;
                }
            }
        }

        auto const badChannel = [](std::optional<uint8_t> const& channel) { return channel && *channel > LastChannel; };

        if (badChannel(lyrics.Channel) ||
            std::any_of(lyrics.Streams.begin(), lyrics.Streams.end(), [&](LyricStream const& stream) { return badChannel(stream.Channel); }))
        {
            return LyricStreamsProblem::BadChannel;
        }

        if (FindLyricChannelClash(sequence, lyrics))
        {
            return LyricStreamsProblem::ChannelClash;
        }

        return LyricStreamsProblem::None;
    }

    _Use_decl_annotations_
    std::vector<size_t> ShownLyricStreams(LyricsTrack const& lyrics, std::vector<std::wstring> const& shown)
    {
        std::vector<size_t> streams{ 0 };

        for (size_t i = 0; i < lyrics.Streams.size(); ++i)
        {
            if (std::find(shown.begin(), shown.end(), lyrics.Streams[i].Id) != shown.end())
            {
                streams.push_back(i + 1);
            }
        }

        return streams;
    }

    _Use_decl_annotations_
    LyricsTrack EditedLyricStreams(LyricsTrack edited, std::vector<std::optional<std::wstring>> const& texts,
        Sequence const& sequence, LyricPlacement placement, int64_t beatStart)
    {
        auto const edit = [&](std::vector<Lyric>& syllables, size_t stream)
        {
            if (stream >= texts.size() || !texts[stream])
            {
                return;
            }

            auto const singer = LyricSingerTrackId(sequence, edited, stream);
            syllables = EditedLyricWords(std::wstring_view{ *texts[stream] }, syllables, sequence, singer, placement, beatStart);
        };

        edit(edited.Syllables, 0);

        for (size_t i = 0; i < edited.Streams.size(); ++i)
        {
            edit(edited.Streams[i].Syllables, i + 1);
        }

        return edited;
    }

    _Use_decl_annotations_
    uint16_t LyricChannelsSentBy(Sequence const& sequence, std::wstring_view trackId)
    {
        if (!sequence.Lyrics || trackId.empty() || !AnyStreamSends(*sequence.Lyrics))
        {
            return 0;
        }

        uint16_t channels{ 0 };

        for (auto const& send : LyricStreamsToSend(sequence, *sequence.Lyrics))
        {
            if (send.Channel && send.TrackId == trackId)
            {
                channels |= static_cast<uint16_t>(1u << *send.Channel);
            }
        }

        return channels;
    }

    _Use_decl_annotations_
    std::optional<uint8_t> ChannelOfLyric(uint32_t word) noexcept
    {
        // Flex Data, channel addressed, status bank 2.
        auto const status = word & 0xFF;

        if ((word & 0xF030FF00u) != 0xD0000200u || status < 1 || status > 4)
        {
            return std::nullopt;
        }

        return static_cast<uint8_t>((word >> 16) & 0x0F);
    }
}
