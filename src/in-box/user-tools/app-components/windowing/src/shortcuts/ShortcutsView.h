// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A view of an app's commands and their keyboard shortcuts, for a pane or a window: every command
// in a CommandRegistry in its group, with its keys and any conflict, and the picked command's
// description and shortcuts. Add shortcut takes the next key presses (one chord, or two in a row),
// says in words what they would take from other commands, and keeps them on Enter (Esc cancels).
// An app's policy (ShortcutsPolicy.h) can keep some commands' shortcuts as they are, and refuse
// keys a command can't have.
//
// Chips over the tree show All, Changed, Conflicts, or Unassigned commands. An app can add pages of
// its own, each with a chip after those, and its own details for each command.
//
// WinUI 3 controls built in code. The text is in Strings\en-US\ShortcutsView.resw, read through
// CommandKit's strings layer (Strings.h) with the map name ShortcutsView.

#pragma once

#include <sal.h>

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>

#include "CommandRegistry.h"
#include "ShortcutsPolicy.h"

namespace commandkit::ui
{
    class WrapRow;

    // What the view needs from the app.
    struct ShortcutsHost
    {
        // The commands and their shortcuts.
        commandkit::CommandRegistry* registry = nullptr;

        // A shortcut was added, removed, or reset; the app saves them.
        std::function<void()> shortcutsChanged;

        // Shows each command's line name (CommandInfo::lineName): a column in the tree, part of
        // what screen readers say for a row, and part of what the search looks through.
        bool showLineNames = false;

        // Adds the app's own details for the picked command, after its description and before
        // its shortcuts. Optional.
        std::function<void(winrt::Microsoft::UI::Xaml::Controls::Panel const& detail, commandkit::CommandInfo const& info)> addDetails;

        // Runs a command. With none, the details have no Run button.
        std::function<void(std::wstring const& commandId)> run;

        // The Run button's tooltip. Empty: "Runs the command now."
        std::wstring runToolTip;

        // The view's name for screen readers. Empty: "Commands".
        std::wstring name;

        // Which commands' shortcuts can change, and which new ones can't be kept. Empty: every
        // command's can change, and a new shortcut takes its keys from any other command.
        ShortcutsPolicy policy;
    };

    // A page of the app's own, shown in place of the column headings and the tree while its chip
    // is picked.
    struct ShortcutsPage
    {
        std::wstring label;   // the chip's text
        std::wstring glyph;   // a Segoe Fluent Icons glyph before the label, or empty
        std::wstring toolTip; // the chip's tooltip, or empty

        // Makes the page, once each time MakeRoot runs.
        std::function<winrt::Microsoft::UI::Xaml::FrameworkElement()> makeContent;

        // Fills the details half while the page shows. detail is empty when it's called.
        std::function<void(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& detail)> showDetail;

        // The page was just shown; it runs before showDetail. Optional.
        std::function<void()> shown;
    };

    class ShortcutsView
    {
    public:
        explicit ShortcutsView(_In_ ShortcutsHost host);
        ~ShortcutsView();
        ShortcutsView(ShortcutsView const&) = delete;
        ShortcutsView& operator=(ShortcutsView const&) = delete;

        // Adds a page, with its chip after the others. Call before MakeRoot. Returns the page's
        // index, which the page methods below take.
        size_t AddPage(_In_ ShortcutsPage page);

        // The view's content. Call again only if the old content can't be used.
        winrt::Microsoft::UI::Xaml::UIElement MakeRoot();

        // Shows a command's details, as if it were picked in the tree.
        void Select(_In_ std::wstring const& commandId);

        // Shows a page, as if its chip were picked.
        void ShowPage(_In_ size_t index);
        bool IsPageShown(_In_ size_t index) const;

        // Fills the details half again: the picked command's details, or the shown page's.
        void ShowDetail();

        // The text after a page chip's label, for a count; empty until the page sets it. Null
        // before MakeRoot makes the chips, which is before it makes the pages.
        winrt::Microsoft::UI::Xaml::Controls::TextBlock PageBadge(_In_ size_t index) const;

        // A chip's width changed (a badge's text did), so the chips may wrap differently.
        void ChipsChanged();

        winrt::Microsoft::UI::Xaml::FrameworkElement Root() const { return m_root; }
        winrt::Microsoft::UI::Xaml::Controls::StackPanel Detail() const { return m_detail; }
        winrt::Microsoft::UI::Xaml::Controls::TreeView Tree() const { return m_tree; }

        // The id of the command a row of Tree() shows, from the row's TreeViewItem; empty for a
        // group or anything else.
        std::wstring CommandIdOf(_In_ winrt::Microsoft::UI::Xaml::UIElement const& container) const;

    private:
        // The chips in order: the four lists, then one for each page.
        static constexpr size_t ShowAll = 0;
        static constexpr size_t ShowChanged = 1;
        static constexpr size_t ShowConflicts = 2;
        static constexpr size_t ShowUnassigned = 3;
        static constexpr size_t ShowFirstPage = 4;

        // ShortcutsView.cpp
        void ArrangeHalves();
        ShortcutsPage const* ShownPage() const;

        // ShortcutsTree.cpp
        winrt::Microsoft::UI::Xaml::FrameworkElement MakeLeft();
        winrt::Microsoft::UI::Xaml::DataTemplate RowTemplate(_In_ size_t tier);
        void SetColumns(_In_ double treeWidth);
        void QueueRebuild();
        void Rebuild();
        bool Matches(_In_ commandkit::CommandInfo const& info) const;
        void UpdateChips();
        void ApplyShow();
        void OnNodePicked(_In_ winrt::Windows::Foundation::IInspectable const& item);

        // ShortcutsDetail.cpp
        void StartCapture();
        void EndCapture(_In_ bool keep);
        void OnCapturedKey(_In_ commandkit::KeyChord chord);
        void UpdateCapture();
        void ShowShortcutNotes();
        std::wstring RefusalText(_In_ ShortcutRefusal const& refusal, _In_ std::wstring const& keys) const;
        void NotifyShortcutsChanged();

        // Work queued for later checks this, so it's skipped once the view is gone.
        std::shared_ptr<int> m_alive{ std::make_shared<int>(0) };

        ShortcutsHost m_host;
        std::vector<ShortcutsPage> m_pages;
        size_t m_show = ShowAll;
        std::wstring m_search;
        std::wstring m_selected;
        std::set<std::wstring> m_conflicted;  // commands that clash with another command; Windows key notes aren't in it
        int m_overridesListener = 0;
        int m_commandsListener = 0;
        bool m_queued = false;

        bool m_capturing = false;
        std::vector<commandkit::KeyChord> m_capture;

        winrt::Microsoft::UI::Xaml::Controls::Grid m_root{ nullptr };
        winrt::Microsoft::UI::Xaml::FrameworkElement m_left{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border m_divider{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid m_heads{ nullptr };
        std::unique_ptr<WrapRow> m_chipWrap;
        int m_narrow = -1;  // details under the tree (1) or beside it (0); -1 before the first arrange
        double m_detailWidth = 0;
        int m_tier = -1;    // which set of column widths the tree's rows use
        std::vector<winrt::Microsoft::UI::Xaml::DataTemplate> m_rowTemplates;  // one for each set of widths, made when first needed
        winrt::Microsoft::UI::Xaml::Controls::TreeView m_tree{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_detail{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_noCommand{ nullptr };  // centered over the details when nothing is picked
        std::vector<winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton> m_chips;
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_conflictCount{ nullptr };
        std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> m_badges;
        std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement> m_pageContent;
        winrt::Microsoft::UI::Xaml::Controls::Border m_captureBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_captureText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border m_conflictBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_conflictText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border m_noteBox{ nullptr };  // why the picked command's keys are marked, when not capturing
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_noteText{ nullptr };
    };
}
