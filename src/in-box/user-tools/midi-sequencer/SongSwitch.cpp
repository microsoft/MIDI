// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SongSwitch.h"

#include <algorithm>

namespace midisequencer
{
    _Use_decl_annotations_
    CommandResult PrepareSongTransition(
        std::function<bool()> const& finishEventList,
        std::function<bool()> const& finishMixer)
    {
        if (!finishEventList())
        {
            return CommandNotAvailable(L"CommandNotAvailablePendingEventList");
        }

        if (!finishMixer())
        {
            return CommandNotAvailable(L"CommandNotAvailablePendingMixerOffset");
        }

        return CommandDone();
    }

    _Use_decl_annotations_
    SongCloseCheck CheckSongClose(std::optional<SongCloseApproval> const& approval,
        std::function<CommandResult()> const& finishDrafts, std::function<SongCloseState()> const& readState)
    {
        auto result = finishDrafts();
        if (!result.IsDone()) { return { std::move(result), false }; }
        auto const state = readState();
        if (approval && approval->Document != state.Document)
        {
            return { CommandStale(StaleReason::DocumentChanged), false };
        }
        if (approval && approval->Discard && approval->Version != state.Version && state.Dirty)
        {
            return { CommandStale(StaleReason::VersionChanged), false };
        }
        return { CommandDone(), state.Dirty && !(approval && approval->Discard) };
    }

    _Use_decl_annotations_
    SongSwitchTicket SongSwitchRequests::Start(DocumentId openDocument) noexcept
    {
        return SongSwitchTicket{ ++m_latest, openDocument };
    }

    _Use_decl_annotations_
    CommandResult SongSwitchRequests::Check(SongSwitchTicket const& ticket, DocumentId openDocument, bool canReplace) const
    {
        if (ticket.Number != m_latest)
        {
            return CommandCanceled(CanceledReason::Superseded);
        }

        if (ticket.Document != openDocument)
        {
            return CommandStale(StaleReason::DocumentChanged);
        }

        if (!canReplace)
        {
            return CommandStale(StaleReason::VersionChanged);
        }

        return CommandDone();
    }

    _Use_decl_annotations_
    SongReplacedNotifier::Token SongReplacedNotifier::Add(Handler handler)
    {
        auto const token = m_next++;
        m_handlers.emplace_back(token, std::move(handler));
        return token;
    }

    _Use_decl_annotations_
    void SongReplacedNotifier::Remove(Token token) noexcept
    {
        std::erase_if(m_handlers, [token](auto const& entry) { return entry.first == token; });
    }

    _Use_decl_annotations_
    size_t SongReplacedNotifier::Raise(SongReplaced const& replaced) noexcept
    {
        // By token, because a handler may add or remove handlers while this runs.
        std::vector<Token> tokens{};

        try
        {
            tokens.reserve(m_handlers.size());

            for (auto const& entry : m_handlers)
            {
                tokens.push_back(entry.first);
            }
        }
        catch (...)
        {
            return m_handlers.size();
        }

        size_t failed{ 0 };

        for (auto const token : tokens)
        {
            try
            {
                auto const found = std::find_if(m_handlers.begin(), m_handlers.end(), [token](auto const& entry) { return entry.first == token; });

                if (found == m_handlers.end() || !found->second)
                {
                    continue;
                }

                // A copy, because the handler may remove itself.
                auto const handler = found->second;
                handler(replaced);
            }
            catch (...)
            {
                ++failed;
            }
        }

        return failed;
    }
}
