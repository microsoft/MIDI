// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A song's sets of words (LyricsTrack and its Streams): finding, adding, swapping and checking
// them, and which ones a track sends. No XAML here, so the tests compile it unchanged.
//
// The main words are stream 0 everywhere a number is used. LyricsTrack::Streams[k] is stream k + 1.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Lyrics.h"
#include "SequenceModel.h"

namespace midisequencer
{
    // Every syllable in every stream.
    size_t LyricSyllableCount(_In_ LyricsTrack const& lyrics) noexcept;

    // 1 + Streams.size().
    size_t LyricStreamCount(_In_ LyricsTrack const& lyrics) noexcept;

    // Stream 0 is the main words.
    std::vector<Lyric> const& LyricStreamSyllables(_In_ LyricsTrack const& lyrics, _In_ size_t stream) noexcept;
    std::wstring const& LyricStreamLanguage(_In_ LyricsTrack const& lyrics, _In_ size_t stream) noexcept;
    std::wstring const& LyricStreamRubyLanguage(_In_ LyricsTrack const& lyrics, _In_ size_t stream) noexcept;
    std::wstring const& LyricStreamName(_In_ LyricsTrack const& lyrics, _In_ size_t stream) noexcept;
    std::wstring const& LyricStreamId(_In_ LyricsTrack const& lyrics, _In_ size_t stream) noexcept;

    // The stream with this ID, or nothing.
    std::optional<size_t> FindLyricStream(_In_ LyricsTrack const& lyrics, _In_ std::wstring_view id) noexcept;

    // The track that sings a stream: its own track when it names one that's still in the song,
    // otherwise the main words' track. Empty when no one sings it.
    std::wstring LyricSingerTrackId(_In_ Sequence const& sequence, _In_ LyricsTrack const& lyrics, _In_ size_t stream);

    // Gives the main words an ID, if they have none, so swapping keeps it.
    void EnsureLyricStreamIds(_Inout_ LyricsTrack& lyrics);

    // A new, empty stream at the end. False, with nothing added, when the song has as many as it
    // can hold.
    bool AddLyricStream(_Inout_ LyricsTrack& lyrics, _In_ std::wstring language);

    // A copy of a stream at the end, with a new ID and no channel, so it doesn't send on top of
    // the one it was copied from. False when the song is full, or adding its words would pass the
    // limit.
    bool DuplicateLyricStream(_Inout_ LyricsTrack& lyrics, _In_ size_t stream, _In_ SequenceLimits const& limits);

    // Removes stream 1 or later. The main words aren't removed this way.
    bool RemoveLyricStream(_Inout_ LyricsTrack& lyrics, _In_ size_t stream) noexcept;

    // Swaps a stream with the main words, keeping every syllable and both IDs. The new main words
    // are sung by the stream's singer. The old main words keep their singer, or none when it's
    // the same track, and so do the other streams that singer sang.
    bool SetLyricStreamAsPrimary(_Inout_ LyricsTrack& lyrics, _In_ size_t stream, _In_ Sequence const& sequence);

    // Only one stream, as the main words, for formats that hold one set of words.
    LyricsTrack LyricsWithOnlyStream(_In_ LyricsTrack const& lyrics, _In_ size_t stream);

    // A stream sent while the song plays.
    struct LyricSend
    {
        size_t Stream{ 0 };
        std::wstring TrackId{};

        // None sends to the whole group, as a song with one set of words always has.
        std::optional<uint8_t> Channel{};
    };

    // Which streams send, from which track and on which channel. With no stream given a channel,
    // only the main words send, to the whole group. Otherwise the main words send on their
    // channel (the first one when none is set) and every stream with a channel sends on it. A
    // stream that would share a channel with one before it at the same address is left out.
    std::vector<LyricSend> LyricStreamsToSend(_In_ Sequence const& sequence, _In_ LyricsTrack const& lyrics);

    // Two streams that would send on the same channel to the same place.
    struct LyricChannelClash
    {
        size_t First{ 0 };
        size_t Second{ 0 };
        uint8_t Channel{ 0 };
    };

    std::optional<LyricChannelClash> FindLyricChannelClash(_In_ Sequence const& sequence, _In_ LyricsTrack const& lyrics);

    enum class LyricStreamsProblem : uint8_t
    {
        None,
        TooManyStreams,
        TooManyWords,
        TextTooLong,
        BadChannel,
        ChannelClash,
    };

    // What's wrong with lyrics a person is about to apply, so the editor can say so rather than
    // cut anything off.
    LyricStreamsProblem CheckLyricStreams(_In_ Sequence const& sequence, _In_ LyricsTrack const& lyrics, _In_ SequenceLimits const& limits);

    // The streams to show, in order: the main words, then every stream whose ID is in shown.
    std::vector<size_t> ShownLyricStreams(_In_ LyricsTrack const& lyrics, _In_ std::vector<std::wstring> const& shown);

    // The lyrics editor's result. texts has one entry per stream: new text for a stream whose
    // words were changed, nothing to keep its syllables as they are. Changed words are placed on
    // the notes of the stream's own singer. Streams are kept even when they end up empty, so
    // CheckLyricStreams sees what the person typed.
    LyricsTrack EditedLyricStreams(
        _In_ LyricsTrack edited,
        _In_ std::vector<std::optional<std::wstring>> const& texts,
        _In_ Sequence const& sequence,
        _In_ LyricPlacement placement,
        _In_ int64_t beatStart);

    // The channels whose Lyric Data a track's own clips can't send because the lyrics track sends
    // on them from this track: bit n for channel n. 0 when the lyrics track sends to the whole group
    // or not from this track.
    uint16_t LyricChannelsSentBy(_In_ Sequence const& sequence, _In_ std::wstring_view trackId);

    // The channel of a channel-addressed Lyric Data, Lyrics Language, Ruby Data or Ruby Language
    // message (Flex Data, status bank 2, status 1 to 4). Nothing for any other message, or one
    // sent to the whole group.
    std::optional<uint8_t> ChannelOfLyric(_In_ uint32_t word) noexcept;
}
