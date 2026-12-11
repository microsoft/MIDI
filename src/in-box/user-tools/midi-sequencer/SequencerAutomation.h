// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommand.h"
#include "CommandRegistry.h"

namespace midisequencer
{
    inline constexpr wchar_t SequenceInspectionCommandId[]{ L"sequence.inspect" };

    struct SequenceInspection
    {
        DocumentId Document{ NoDocument };
        uint64_t Version{};
        std::wstring Name;
        int64_t Tracks{}, Clips{}, Scenes{}, SelectedPlacements{};
        std::wstring SelectedTrack;
        bool ReadOnly{}, CanUndo{}, CanRedo{};
    };

    bool RegisterSequenceInspection(
        _Inout_ commandkit::CommandRegistry& registry,
        _In_ std::function<SequenceInspection()> snapshot,
        _In_ std::function<std::wstring(std::wstring_view)> text);

    std::wstring_view McpCommandRefusalKey(_In_ commandkit::CommandInfo const& command) noexcept;
    commandkit::RequestPolicy MakeMcpRequestPolicy(
        _In_ std::function<std::wstring()> currentTarget,
        _In_ std::function<CommandContext()> readContext,
        _In_ std::function<std::wstring(std::wstring_view)> text);
}
