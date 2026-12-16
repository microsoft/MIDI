// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What the request form holds. CiPageForm.cpp builds it, and CiPageProfile.cpp fills it in with
// the values a profile's specification gives a request.

#include "CiPage.h"
#include "MidiCiPropertyEditor.h"

namespace midiexplorer
{
    struct CiPage::Form
    {
        // null for a custom message, which has no catalog entry
        ci::MessageDefinition const* Message{ nullptr };

        // The key of the profile request this form was opened from, such as "profile:20:00:details",
        // or empty for a plain message. The form points into the catalog, so a reload reopens it
        // from this.
        std::wstring RequestKey{};

        controls::ComboBox To{ nullptr };
        controls::ComboBox DeviceId{ nullptr };
        controls::ComboBox Version{ nullptr };

        enum class Input : uint8_t
        {
            Number,
            Choice,
            Flags,
            Hex,
            Text,
        };

        struct Field
        {
            ci::FieldDefinition const* Definition{ nullptr };
            Input Kind{ Input::Number };
            controls::NumberBox Number{ nullptr };
            controls::ComboBox Choice{ nullptr };
            std::vector<std::pair<controls::CheckBox, uint32_t>> Flags{};
            controls::TextBox Text{ nullptr };
        };

        std::vector<Field> Fields{};

        // Property Exchange
        bool IsPropertyExchange{ false };
        uint8_t RequestId{ 0 };
        controls::TextBlock RequestIdText{ nullptr };
        controls::NumberBox RequestIdBox{ nullptr };
        controls::ComboBox Resource{ nullptr };
        controls::TextBox ResId{ nullptr };
        controls::NumberBox Offset{ nullptr };
        controls::NumberBox Limit{ nullptr };
        controls::ComboBox Command{ nullptr };
        controls::CheckBox EditHeader{ nullptr };
        controls::TextBox Header{ nullptr };
        controls::TextBox Body{ nullptr };

        // a Set request's body as fields
        controls::StackPanel BodyFields{ nullptr };
        controls::TextBlock BodySource{ nullptr };
        ci::PropertyEditModel Model{};
        bool HasModel{ false };
        bool ShowFields{ true };
        bool ModeChosen{ false };

        // what was filled in, so a body the customer changed isn't replaced
        std::wstring PrefilledBody{};

        // a custom message
        controls::TextBox SubId2{ nullptr };
        controls::TextBox Data{ nullptr };

        controls::TextBlock Preview{ nullptr };
        controls::TextBlock Problem{ nullptr };
        controls::Button Send{ nullptr };
        controls::Button Edit{ nullptr };

        std::vector<std::vector<uint8_t>> LastPayloads{};
    };
}
