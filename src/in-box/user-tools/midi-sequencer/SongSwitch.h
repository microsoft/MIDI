// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The one way a window's song is replaced (design/migration/contracts.md, section 5). New, Open, a
// recent or dropped file, file activation, the sample, and the setlist's next and previous song all
// go through MainWindow::SwitchSong. What's here is the part that doesn't need the window: where
// the new song came from, the check an open makes when it has finished reading its file, and the
// notice that tells whoever shows the song that it was replaced. Free of pch.h and XAML like the
// rest of the model, so the unit tests use the same code.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "AppCommand.h"

namespace midisequencer
{
    enum class SongSource : uint8_t
    {
        // A new, empty song.
        New,

        // The sample song.
        Sample,

        // A song file: Open, a recent file, a dropped file or file activation.
        File,

        // The setlist's next or previous song. The setlist makes its own checks first, and keeps
        // its timing (section 5).
        Setlist,
    };

    // A song from a file has a path, may be from a newer version, and goes on the recent list.
    constexpr bool SongComesFromFile(_In_ SongSource source) noexcept
    {
        return source == SongSource::File || source == SongSource::Setlist;
    }

    // Finish pending edits before reading dirty/version or deciding whether to save or replace.
    // A refused Event list edit leaves the Mixer edit pending too.
    CommandResult PrepareSongTransition(
        _In_ std::function<bool()> const& finishEventList,
        _In_ std::function<bool()> const& finishMixer);

    struct SongCloseApproval
    {
        DocumentId Document{ NoDocument };
        uint64_t Version{};
        bool Discard{};
    };

    struct SongCloseState
    {
        DocumentId Document{ NoDocument };
        uint64_t Version{};
        bool Dirty{};
    };

    struct SongCloseCheck
    {
        CommandResult Result{};
        bool NeedsSave{};
    };

    // Read dirty/version only after every draft has finished, even for an approved close.
    SongCloseCheck CheckSongClose(
        _In_ std::optional<SongCloseApproval> const& approval,
        _In_ std::function<CommandResult()> const& finishDrafts,
        _In_ std::function<SongCloseState()> const& readState);

    // What an open knew when it started reading its file.
    struct SongSwitchTicket
    {
        uint64_t Number{ 0 };
        DocumentId Document{ NoDocument };
    };

    // Opens that read a file before they replace the song. When the read is done, the open asks
    // whether it may still go ahead. The latest open wins: one that started earlier and finishes
    // later changes nothing.
    class SongSwitchRequests
    {
    public:
        // When an open starts, before it reads anything.
        SongSwitchTicket Start(_In_ DocumentId openDocument) noexcept;

        // When the read is done, with nothing that waits between this and the switch. Done means
        // go ahead.
        //  - Canceled (Superseded) when another open started after this one.
        //  - Stale (DocumentChanged) when a different song was opened some other way meanwhile.
        //  - Stale (VersionChanged) when the song can't be replaced any more (canReplace is
        //    MainWindow::CanReplaceDocument, the check the open made before it started, made
        //    again now). The song was edited while the file was read, and those edits are kept.
        CommandResult Check(
            _In_ SongSwitchTicket const& ticket,
            _In_ DocumentId openDocument,
            _In_ bool canReplace) const;

    private:
        uint64_t m_latest{ 0 };
    };

    // Sent synchronously after the new song and its app-owned state are installed, so consumers
    // can release their old view state and show the new song before the switch returns.
    struct SongReplaced
    {
        DocumentId Before{ NoDocument };
        DocumentId After{ NoDocument };
        SongSource Source{ SongSource::New };
    };

    // The arrangement/editor, Mixer, Event list, toolbar and Stage view rebind through this
    // (section 5). MainWindow subscribes the existing views before its first switch; later pane
    // hosts can subscribe for their own lifetimes without changing the song-switch operation.
    class SongReplacedNotifier
    {
    public:
        using Handler = std::function<void(SongReplaced const&)>;
        using Token = uint64_t;

        // Returns what to give Remove. Never 0.
        Token Add(_In_ Handler handler);

        void Remove(_In_ Token token) noexcept;

        // Calls each handler in the order they were added. A handler removed by an earlier one
        // isn't called. One added meanwhile is called from the next time on. A handler that throws
        // doesn't stop the others. Returns how many threw, for the log.
        size_t Raise(_In_ SongReplaced const& replaced) noexcept;

    private:
        std::vector<std::pair<Token, Handler>> m_handlers{};
        Token m_next{ 1 };
    };
}
