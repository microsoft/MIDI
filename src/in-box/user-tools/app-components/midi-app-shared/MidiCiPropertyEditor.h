// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A Property Exchange body as fields to edit, and back to JSON. A one-object body (DeviceInfo,
// say) is one row of named values; an array of objects (ProgramList, ChannelList) is a table.
// The catalog's resource entry names and orders the columns, and anything else in the body gets
// a column of its own, so a resource the catalog doesn't know can still be edited. Proposed API:
// Windows.Devices.Midi2.CapabilityInquiry.MidiPropertyEditModel. Plain C++ apart from
// Windows.Data.Json, no pch.

#include <sal.h>

#include <cstdint>
#include <string>
#include <vector>

#include <winrt/Windows.Data.Json.h>

#include "MidiCiCatalog.h"

namespace midiapp::ci
{
    enum class EditCellKind : uint8_t
    {
        // the key isn't there; text typed into it is read as whatever it looks like
        Missing,
        String,
        Number,
        Boolean,

        // an array or object, edited as JSON text
        Json,
    };

    struct EditCell
    {
        EditCellKind Kind{ EditCellKind::Missing };
        std::wstring Text{};
    };

    struct EditColumn
    {
        // the key in each object
        std::wstring Path{};

        // from the catalog; empty for a key only the body has, which is shown by its key
        std::wstring Title{};
        std::wstring TitleResource{};
    };

    struct PropertyEditModel
    {
        // an array of objects; otherwise one object, in one row
        bool IsTable{ false };

        std::vector<EditColumn> Columns{};

        // one cell per column in every row
        std::vector<std::vector<EditCell>> Rows{};
    };

    // Reads a body as fields. definition is the catalog's entry for the resource, or null. A null
    // body starts an empty one shaped by the definition. False when the body isn't an object or
    // an array of objects, which can only be edited as JSON.
    bool MakePropertyEditModel(
        _In_opt_ ResourceDefinition const* definition,
        _In_opt_ ::winrt::Windows::Data::Json::IJsonValue const& body,
        _Out_ PropertyEditModel& model) noexcept;

    // A new row for a table, every cell missing.
    void AddPropertyEditRow(_Inout_ PropertyEditModel& model);

    // The fields as compact JSON. A cell is read as its kind; one that doesn't read that way, such
    // as letters in a number, is written as a string so nothing typed is lost. An empty cell
    // leaves its key out, except a string, which becomes "".
    std::wstring PropertyEditModelJson(_In_ PropertyEditModel const& model);
}
