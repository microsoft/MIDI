// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "MidiScriptReview.h"
#include <vector>

namespace midisequencer
{
    // The local picker and the saved device assignment use the same rules. Neither accepts a path.
    bool IsInputScriptName(_In_ std::wstring_view name) noexcept;
    std::vector<std::wstring> ListInputScripts(_In_ std::filesystem::path const& folder);
    MidiScriptSource ReadInputScript(_In_ std::filesystem::path const& folder, _In_ std::wstring const& name);
}
