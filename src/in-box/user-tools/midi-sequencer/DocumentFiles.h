// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// File helpers defined in MainWindowDocument.cpp, for the window's other files that read and write files.

#include <sal.h>

#include <cstdint>
#include <string>
#include <vector>

#include "MidiAppFileIo.h"
#include "SequenceModel.h"

namespace winrt::midisequencer::implementation::documentfiles
{
    std::wstring FileStem(_In_ std::wstring const& path);
    std::wstring SafeFileName(_In_ std::wstring name);
    bool IsDefaultTempo(_In_ ::midisequencer::Sequence const& sequence) noexcept;
}
