// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Small pieces the MIDI-CI page files share: files, text, and the few controls built over and
// over in code.

#include "MidiCiCatalog.h"

namespace midiapp::ci
{
    struct DecodedField;
}

namespace midiexplorer
{
    // The Tag of the "Custom message" request, which has no catalog entry.
    inline constexpr wchar_t CustomMessageId[] = L"*custom";

    // The Tag of a request a profile's specification gives starts with this, then the profile's
    // bank and number in hex and the request's id: "profile:20:00:details".
    inline constexpr wchar_t ProfileRequestKeyPrefix[] = L"profile:";

    std::wstring LoadResourceText(_In_ uint16_t resourceId) noexcept;
    std::wstring Utf8ToWide(_In_ std::string_view text);
    std::string WideToUtf8(_In_ std::wstring_view text);

    // A string from the app's resources, or empty when there is none, so a catalog title falls
    // back to its own words rather than showing a key.
    std::wstring TryGetString(_In_ std::wstring_view key) noexcept;

    // catalogs and name lists are small, so anything over 8 MB isn't one
    std::wstring ReadUtf8File(_In_ std::filesystem::path const& path, _In_ size_t maximumBytes = 8 * 1024 * 1024) noexcept;

    // "7E 31 00 01 01", "7e,31,0,1,1" or "0x7E 0x31 ..."
    bool ParseHex(_In_ std::wstring_view text, _Out_ std::vector<uint8_t>& bytes);
    bool WriteUtf8File(_In_ std::filesystem::path const& path, _In_ std::wstring_view text) noexcept;

    // %LOCALAPPDATA%\Microsoft\MIDI\Explorer\MidiSysExIds.json, where a refreshed list is kept
    std::filesystem::path RefreshedSysExIdPath() noexcept;

    // Documents\MIDI-CI Catalogs, where device makers put catalog files of their own
    std::filesystem::path ExtraCatalogFolder() noexcept;

    controls::TextBlock MakeLabel(_In_ winrt::hstring const& text, _In_ double fontSize = 13.0, _In_opt_ wchar_t const* brushKey = nullptr);
    controls::TextBlock MakeMono(_In_ winrt::hstring const& text, _In_ double fontSize = 12.0, _In_opt_ wchar_t const* brushKey = nullptr);
    // A pill, or with square set a small square-cornered tag. Drawn as a shape, not a Border: a
    // Border snaps its corner radius to whole pixels with its bounds, so at 125% or 150% scaling
    // the curve comes out stepped. The PREVIEW badge in the title bar is drawn the same way.
    controls::Grid MakeChip(_In_ winrt::hstring const& text, _In_opt_ wchar_t const* brushKey = nullptr, _In_ bool square = false);

    // the text inside a chip from MakeChip
    controls::TextBlock ChipLabel(_In_ controls::Grid const& chip) noexcept;
    // a group of requests: a row with a chevron that folds the group away or opens it
    controls::ListViewItem MakeRequestSectionHeader(_In_ winrt::hstring const& text, _In_ bool offered, _In_ bool expanded, _In_ int32_t section);

    // section headings are capitals in the design; LCMapStringEx gets it right in any language
    std::wstring UpperCase(_In_ std::wstring const& text);
    controls::Button MakeSmallButton(_In_ winrt::hstring const& text, _In_ wchar_t const* glyph);

    // The theme brush key for a kind of field, shared by the Fields and SysEx tabs.
    wchar_t const* KindBrushKey(_In_ ::midiapp::ci::FieldKind kind) noexcept;

    void CopyText(_In_ std::wstring const& text) noexcept;

    // A choice of two or more, as joined buttons: the ends rounded, the inside edges square, the
    // chosen one lit. The same look as Windows MIDI Sequencer's "Same / Changes".
    xaml::FrameworkElement MakeSegmented(_In_ winrt::hstring const& name, _In_ std::vector<winrt::hstring> const& labels, _In_ size_t selected, _In_ std::function<void(size_t)> const& choose);

    // 19819 as "19,819", with the separator the customer's Windows uses
    std::wstring GroupedNumber(_In_ uint64_t number) noexcept;

    // A graph of a list's numbers, for a field the catalog says to draw as a curve, drawn the way
    // MIDI Patchbay draws a response curve. It is only to look at. Null when the field isn't drawn,
    // which is most of them. CiPagePlot.cpp.
    xaml::FrameworkElement MakeFieldPlot(_In_ ::midiapp::ci::DecodedField const& field, _In_ winrt::hstring const& title);

    // Lookups that give the fallback when the key is missing or holds another type. The JSON comes
    // from devices and from what people type, so a wrong type is expected, and Windows.Data.Json's
    // own GetNamed* throws on one.
    std::wstring JsonString(_In_opt_ json::JsonObject const& object, _In_ std::wstring_view key) noexcept;
    double JsonNumber(_In_opt_ json::JsonObject const& object, _In_ std::wstring_view key, _In_ double fallback) noexcept;
    json::JsonArray JsonArrayOrNull(_In_opt_ json::JsonObject const& object, _In_ std::wstring_view key) noexcept;
}
