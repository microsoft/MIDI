// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "SequenceSerializer.h"

namespace midisequencer
{
    // The bytes to save, captured on the document thread. Pack building and disk I/O run off it.
    struct SequenceFileSnapshot
    {
        std::string Json;
        std::vector<std::pair<std::wstring, std::shared_ptr<std::string const>>> Scripts;
    };

    std::wstring TrackScriptPath(_In_ std::wstring_view id);
    SequenceFileSnapshot SnapshotSequenceFile(_In_ Sequence const& sequence);
    bool SaveSequenceFile(_In_ std::wstring const& path, _In_ SequenceFileSnapshot const& snapshot, _Out_ bool& converted,
        _In_ std::wstring const& protectedOriginal = {});
    SequenceReadResult ReadSequencePack(_In_ std::span<uint8_t const> bytes, _Out_ Sequence& sequence, _In_ SequenceLimits const& limits);
    SequenceReadResult RecoverSequencePack(_In_ SequenceReadResult const& candidate, _Out_ Sequence& sequence, _In_ SequenceLimits const& limits = {});
}
