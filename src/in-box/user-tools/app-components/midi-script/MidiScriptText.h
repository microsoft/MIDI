// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Turning a TextId into the text the person reads. The host's ITextProvider supplies the format
// text from its own resources. If it has none, the id's name stands in, so a missing resource
// shows up as "ScriptTooBig" rather than as an empty message.

#include <sal.h>

#include <initializer_list>
#include <string>
#include <string_view>

#include "MidiScriptTypes.h"

namespace midiscript
{
    std::wstring_view TextIdName(_In_ TextId id) noexcept;

    // Puts each argument where {0}, {1} and so on are. Can throw std::bad_alloc.
    std::wstring FormatText(_In_ std::wstring_view format, _In_ std::initializer_list<std::wstring_view> arguments);

    // provider may be null. Can throw std::bad_alloc.
    std::wstring MakeText(_In_opt_ ITextProvider* provider, _In_ TextId id, _In_ std::initializer_list<std::wstring_view> arguments);
}
