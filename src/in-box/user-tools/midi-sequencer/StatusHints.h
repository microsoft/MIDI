// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "ActionHintAttach.h"
#include "StringResources.h"
#include <optional>
#include <string_view>

namespace midisequencer::status
{
    using Context = docking::ui::ActionHintContext;
    using Hints = std::vector<commandkit::ActionHint>;

    inline commandkit::ActionHint Gesture(_In_ std::wstring_view gesture, _In_ std::wstring_view action)
    {
        return { {}, std::wstring{ resources::GetString(gesture) }, std::wstring{ resources::GetString(action) } };
    }

    std::optional<Hints> Native(_In_ Context const& context);
}
