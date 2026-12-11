// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerAutomation.h"
#include <stdexcept>

namespace midisequencer
{
    _Use_decl_annotations_
    bool RegisterSequenceInspection(commandkit::CommandRegistry& registry,
        std::function<SequenceInspection()> snapshot,
        std::function<std::wstring(std::wstring_view)> text)
    {
        if (!snapshot || !text) { throw std::invalid_argument("Incomplete sequence inspection callbacks."); }
        commandkit::CommandInfo info;
        info.id = SequenceInspectionCommandId;
        info.name = text(L"CommandNameInspectSequence");
        info.group = text(L"CommandGroupSequence");
        info.description = text(L"CommandDescriptionInspectSequence");
        info.lineName = L"InspectSequence";
        info.insideOther = true;
        info.recordable = false;
        return registry.Register(std::move(info),
            [snapshot, text](commandkit::Context& context) -> commandkit::Task
            {
                auto const value = snapshot();
                if (value.Document == NoDocument)
                {
                    context.Withdraw(text(NoSongMessageKey));
                    co_return commandkit::Value{};
                }
                co_return commandkit::Record{
                    { L"target", std::to_wstring(value.Document) },
                    { L"documentVersion", std::to_wstring(value.Version) },
                    { L"name", value.Name },
                    { L"trackCount", value.Tracks },
                    { L"clipCount", value.Clips },
                    { L"sceneCount", value.Scenes },
                    { L"selection", commandkit::Record{
                        { L"trackId", value.SelectedTrack },
                        { L"placementCount", value.SelectedPlacements } } },
                    { L"readOnly", value.ReadOnly },
                    { L"canUndo", value.CanUndo },
                    { L"canRedo", value.CanRedo } };
            },
            [snapshot, text] { return snapshot().Document == NoDocument ? text(NoSongMessageKey) : std::wstring{}; });
    }

    _Use_decl_annotations_
    std::wstring_view McpCommandRefusalKey(commandkit::CommandInfo const& command) noexcept
    {
        if (command.hasDialog) { return L"CommandRequestNever"; }
        if (command.id == SequenceInspectionCommandId)
        {
            return command.changesProject ? L"McpCommandNotSupported" : std::wstring_view{};
        }
        auto const mapped = FindCommand(command.id);
        if (!mapped || mapped->HasDialog || mapped->ReplacesSong || mapped->AcceptsPath)
        {
            return L"McpCommandNotSupported";
        }
        // These handlers use the application journal: history, track edits, selection edits,
        // and the Key and chords row's presence/visibility. Metadata flags alone prove nothing.
        switch (mapped->Operation)
        {
        case ApplicationCommand::Undo:
        case ApplicationCommand::Redo:
        case ApplicationCommand::AddTrack:
        case ApplicationCommand::Duplicate:
        case ApplicationCommand::Delete:
        case ApplicationCommand::DeleteArrangementSelection:
        case ApplicationCommand::SetKeyAndChordsShown:
            return {};
        default:
            return L"McpCommandNotSupported";
        }
    }

    _Use_decl_annotations_
    commandkit::RequestPolicy MakeMcpRequestPolicy(std::function<std::wstring()> currentTarget,
        std::function<CommandContext()> readContext,
        std::function<std::wstring(std::wstring_view)> text)
    {
        if (!readContext) { throw std::invalid_argument("Missing MCP command context."); }
        auto policy = MakeRequestPolicy(RequestLevel::Edit, std::move(currentTarget), text);
        policy.allow = [readContext = std::move(readContext), text = std::move(text)](commandkit::CommandInfo const& info)
        {
            auto const key = McpCommandRefusalKey(info);
            if (!key.empty()) { return text(key); }
            if (info.id == SequenceInspectionCommandId) { return std::wstring{}; }
            auto const context = readContext();
            if (context.Document == NoDocument) { return text(NoSongMessageKey); }
            if (context.Focus == FocusedPart::Text) { return text(L"McpTypingHasFocus"); }
            if (context.GestureActive) { return text(GestureMessageKey); }
            return std::wstring{};
        };
        return policy;
    }
}
