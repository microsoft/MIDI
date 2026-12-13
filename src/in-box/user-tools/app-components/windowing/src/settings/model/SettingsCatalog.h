// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The settings catalog: every area, tab, and setting in the app's Settings window, and search over
// them. Plain C++. The app supplies the content.
//
// Ids are stable English words, never what the tree shows: an area is "editing", a tab is
// "editing.grid", a setting is "editing.gridSize". Macros, toolbar buttons, and scripts use them,
// so they work in any language and after a tab is renamed. A command line can also take the shown
// path ("Editing > Grid > Grid size"), which PathOf writes and FindByPath reads.

#pragma once

#include <sal.h>

#include "Value.h"

#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace settingskit
{
    enum class Kind
    {
        Switch,  // on or off
        Choice,  // one of choices
        Number,  // min to max, in steps
        Text,
        Color,   // "#AARRGGBB"
        Font,    // a font family; empty is Default
        File,
        Folder,
    };

    struct Choice
    {
        commandkit::Value value; // what's kept: text, or a number for a number with named steps
        std::wstring label;      // what the list shows
    };

    struct Setting
    {
        std::wstring id;          // "editing.gridSize"
        std::wstring tab;         // "editing.grid"
        std::wstring label;       // "Grid size"
        std::wstring description; // one or two plain sentences; search reads it
        std::vector<std::wstring> keywords; // other apps' words for it
        std::wstring group;       // a heading inside the tab, if any

        Kind kind = Kind::Switch;
        std::vector<Choice> choices;
        double min = 0;
        double max = 0;
        double step = 1;
        std::wstring unit;        // "beats", "epx", "%"
        std::wstring zeroLabel;   // what a number of 0 reads as, when 0 means something ("Default")
        commandkit::Value defaultValue;

        // Only a person in the Settings window can change it, never a script, a macro, the
        // command line, or another program, so nothing can give itself access.
        bool permission = false;

        // Shown, kept, and undoable, but nothing in the app uses it yet.
        bool placeholder = false;

        // Changing it interrupts something for a moment; its description says what.
        bool briefInterruption = false;

        // A choice shown as a slider with a stop for each choice, not a list.
        bool slider = false;
    };

    struct Tab
    {
        std::wstring id;      // "editing.grid"
        std::wstring area;    // "editing"
        std::wstring title;   // "Grid"
        std::wstring note;    // what goes here, shown while the tab has nothing built yet

        // The app draws this tab itself ("fonts", "panes"); empty means a list of its settings.
        std::wstring custom;
    };

    struct Area
    {
        std::wstring id;      // "editing" or "editing.snap"
        std::wstring title;   // "Editing" or "Snap"
        std::wstring parent;  // "" or "editing"; at most two levels
        std::wstring glyph;   // Segoe Fluent Icons
    };

    struct SearchResult
    {
        enum class Match { Name, Description, Keyword, Choice };

        Setting const* setting = nullptr;
        Match match = Match::Name;
        std::wstring matched; // the text the match is in (the name, the description, the keyword...)
        size_t start = 0;     // where in matched
        size_t length = 0;
    };

    // A page found by its name. A page the app draws itself may have no settings for search to
    // find, so its name is how search gets there.
    struct PageResult
    {
        Tab const* tab = nullptr;
        size_t start = 0;     // where in the tab's title
        size_t length = 0;
    };

    // One thing a search found: a setting, or a page.
    using Found = std::variant<SearchResult, PageResult>;

    // Where a search result goes: the tab to show, and the setting to mark there (empty for a page).
    struct SearchTarget
    {
        std::wstring tab;
        std::wstring setting;
    };

    class Catalog
    {
    public:
        // In the order they're shown. A tab's area and a setting's tab must already be added.
        bool AddArea(_In_ Area area);
        bool AddTab(_In_ Tab tab);
        bool AddSetting(_In_ Setting setting);

        std::deque<Area> const& Areas() const noexcept { return m_areas; }
        std::vector<Area const*> Children(_In_ std::wstring_view parent) const;
        std::vector<Tab const*> TabsOf(_In_ std::wstring_view area) const;
        std::vector<Setting const*> SettingsOf(_In_ std::wstring_view tab) const;
        std::vector<Setting const*> All() const;

        _Ret_maybenull_ Area const* FindArea(_In_ std::wstring_view id) const;
        _Ret_maybenull_ Tab const* FindTab(_In_ std::wstring_view id) const;
        _Ret_maybenull_ Setting const* Find(_In_ std::wstring_view id) const;

        // "Editing > Grid" for a tab, "Editing > Snap > Markers" for a tab in a child area, and
        // the tab's path with " > Grid size" for a setting.
        std::wstring PathOf(_In_ Tab const& tab) const;
        std::wstring PathOf(_In_ Setting const& setting) const;

        // A setting by id or by its shown path, ignoring case and spaces around the ">".
        _Ret_maybenull_ Setting const* FindByPath(_In_ std::wstring_view text) const;
        _Ret_maybenull_ Tab const* FindTabByPath(_In_ std::wstring_view text) const;

        // Every setting that matches, names first, then descriptions, then keywords and the names
        // in a setting's list; in catalog order within each. Ignores case. Empty text finds nothing.
        std::vector<SearchResult> Search(_In_ std::wstring_view text) const;

        // Every tab whose title matches, in catalog order. Ignores case. Empty text finds nothing.
        std::vector<PageResult> SearchPages(_In_ std::wstring_view text) const;

        // What the Settings window lists: Search's settings in its order, then SearchPages' pages,
        // so a page found by its name never moves a setting from its place.
        std::vector<Found> SearchAll(_In_ std::wstring_view text) const;

    private:
        // Deques, so pointers handed out stay good when more are added (an app may add settings
        // after its panes are registered).
        std::deque<Area> m_areas;
        std::deque<Tab> m_tabs;
        std::deque<Setting> m_settings;
    };

    // Where a found setting or page goes: its tab, and for a setting, the setting itself. Empty
    // when the result has no setting or page.
    SearchTarget TargetOf(_In_ Found const& found);

    // What FindChoice and FindFont return when nothing holds the value.
    inline constexpr size_t NoChoice = static_cast<size_t>(-1);

    // Where a value is in a list of choices: the first choice that holds it, with numbers compared
    // by value whatever their kind (12 finds 12.0). Found by value, never by label, because two
    // choices can read the same and a list has to show the one that was picked. NoChoice when no
    // choice holds it.
    size_t FindChoice(_In_ std::vector<Choice> const& choices, _In_ commandkit::Value const& value);

    // Where a font family is in a list of installed families: the same name exactly, or else the
    // first that differs only in case. NoChoice for an empty name (the default font) or a family
    // that isn't in the list.
    size_t FindFont(_In_ std::vector<std::wstring> const& families, _In_ std::wstring_view family);

    // A value as people read it: a choice's label, a number with its unit, On or Off.
    std::wstring Describe(_In_ Setting const& setting, _In_ commandkit::Value const& value);

    // Checks a value for a setting and turns it into the kind kept (text "256" into 256, "Touch"
    // into "touch"). Returns Nothing and sets why when it isn't one the setting takes.
    commandkit::Value Coerce(_In_ Setting const& setting, _In_ commandkit::Value const& value, _Inout_ std::wstring& why);

    // Case-insensitive find; npos when it isn't there.
    size_t FindIgnoringCase(_In_ std::wstring_view haystack, _In_ std::wstring_view needle) noexcept;
}
