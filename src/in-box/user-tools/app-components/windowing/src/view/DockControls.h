// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The library's own controls, built in code: a tab, the strip that holds a group's tabs, and the
// splitter between docked groups. Each has a UI Automation peer, so screen readers see a tab
// list with tabs (selected one, position in the list) and splitters with a value they can read
// and change.

#pragma once

#include "Appearance.h"
#include "DockLayout.h"

namespace docking::ui
{
    class DockManager;

    // A tab in a group's header, or (with an edge) on the strip of a group collapsed to that edge
    // of its window, where it has no close button and reads top to bottom on the side edges.
    struct DockTab : controls::ContentControlT<DockTab>
    {
        DockTab(_In_ DockManager* manager, _In_ PaneId pane, _In_ NodeId group, _In_ Side edge = Side::Center);

        peers::AutomationPeer OnCreateAutomationPeer();
        void OnPointerPressed(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointerMoved(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointerReleased(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointerCaptureLost(_In_ input::PointerRoutedEventArgs const& args);
        void OnKeyDown(_In_ input::KeyRoutedEventArgs const& args);

        void SetSelected(_In_ bool selected);
        void SetInsertMark(_In_ bool before, _In_ bool after);

        // The pane's title and tooltip again, after DockManager::SetPaneTitle (DockManagerTitle.cpp).
        void RefreshTitle();

        DockManager* manager = nullptr;
        PaneId pane;
        NodeId group = NoNode;
        Side edge = Side::Center;
        bool selected = false;
        xaml::FrameworkElement strip{ nullptr };
        struct DockTabStrip* owner = nullptr;

        controls::Grid root{ nullptr };
        controls::FontIcon icon{ nullptr };
        controls::TextBlock text{ nullptr };
        xshapes::Rectangle accent{ nullptr };
        xshapes::Rectangle markBefore{ nullptr };
        xshapes::Rectangle markAfter{ nullptr };
        controls::Button close{ nullptr };
    };

    struct DockTabStrip : controls::StackPanelT<DockTabStrip>
    {
        DockTabStrip(_In_ DockManager* manager, _In_ NodeId group);
        peers::AutomationPeer OnCreateAutomationPeer();

        DockManager* manager = nullptr;
        NodeId group = NoNode;
        std::vector<winrt::com_ptr<DockTab>> tabs;

        // A collapsed-panes strip's name ("Left edge, collapsed panes"); a group's strip is named
        // for its panes.
        std::wstring label;
    };

    // The inner edge of a slid-out pane: drag it, or use the arrow keys, to change how far the
    // pane slides out. Screen readers see a splitter whose value is the size in pixels.
    struct DockSlideGrip : controls::ContentControlT<DockSlideGrip>
    {
        DockSlideGrip(_In_ DockManager* manager, _In_ NodeId group, _In_ Side edge, _In_ xaml::FrameworkElement panel, _In_ double size, _In_ std::wstring name);

        peers::AutomationPeer OnCreateAutomationPeer();
        void OnPointerPressed(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointerMoved(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointerReleased(_In_ input::PointerRoutedEventArgs const& args);
        void OnKeyDown(_In_ input::KeyRoutedEventArgs const& args);

        // Sets the size (clamped) on the panel; `done` also saves it in the layout.
        void Resize(_In_ double dips, _In_ bool done, _In_ bool fromPointer = false);

        DockManager* manager = nullptr;
        NodeId group = NoNode;
        Side edge = Side::Left;
        xaml::FrameworkElement panel{ nullptr };
        double size = 0;
        double maxSize = 2000;
        std::wstring name;
        bool dragging = false;
        double startPos = 0;
        double startSize = 0;
    };

    struct DockSplitter : controls::ContentControlT<DockSplitter>
    {
        DockSplitter(_In_ DockManager* manager, _In_ NodeId split, _In_ size_t index, _In_ Orientation orientation, _In_ std::wstring name);

        peers::AutomationPeer OnCreateAutomationPeer();
        void OnPointerPressed(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointerMoved(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointerReleased(_In_ input::PointerRoutedEventArgs const& args);
        void OnKeyDown(_In_ input::KeyRoutedEventArgs const& args);
        void OnGotFocus(_In_ xaml::RoutedEventArgs const& args);
        void OnLostFocus(_In_ xaml::RoutedEventArgs const& args);

        // The first child's share of the two children beside this splitter, 0 to 100.
        double Percent() const;
        bool SetPercent(_In_ double percent);
        void RaiseValueChanged(_In_ double oldValue);

        // The gap it sits in (0 draws a 1 epx divider) and how wide it is to the pointer: the hit area
        // reaches past the gap, invisibly, over the edges of the panes beside it. Touch and pen get
        // at least 16 epx (SplitterHitWidth) while the manager says the last input was one of them.
        void SetGap(_In_ double gapWidth, _In_ double hitWidth);
        void ApplyHitWidth(_In_ bool touch);

        DockManager* manager = nullptr;
        NodeId split = NoNode;
        size_t index = 0;
        Orientation orientation = Orientation::Horizontal;
        std::wstring name;
        xshapes::Rectangle line{ nullptr };
        bool dragging = false;
        double lastPos = 0;
        double sizeDips = 0;
        double gap = 4;
        double densityHitWidth = 8;
    };

    // A built group: its header, tab strip, buttons, and the border its pane's content sits in.
    struct GroupView
    {
        NodeId id = NoNode;
        controls::Grid root{ nullptr };
        controls::Grid header{ nullptr };
        xshapes::Rectangle focusLine{ nullptr };
        winrt::com_ptr<DockTabStrip> strip;
        controls::ScrollViewer tabScroller{ nullptr };
        controls::Border body{ nullptr };
        controls::Button menu{ nullptr };
        controls::Button close{ nullptr };
        controls::Button edge{ nullptr };
        bool focused = false;

        // Some tabs don't fit and are only in the menu (FitTabStrip); shared with the handlers.
        std::shared_ptr<bool> overflow = std::make_shared<bool>(false);

        void SetFocused(_In_ bool value);
    };

    // DockTabFit.cpp: fits a group's tab row to its width whenever the width changes, and the menu
    // that lists every tab when some don't fit.
    void InstallTabFitting(_Inout_ GroupView& view, _In_ DensitySizes const& sizes);
    void ShowTabOverflowMenu(_Inout_ DockManager& manager, _In_ NodeId group, _In_ xaml::FrameworkElement const& anchor);

    // Sizes a split's rows or columns to its real size (ResolveSplit): weights, each child at least
    // its minimum, and minimums shrunk together when they don't fit, so it never runs past its edge.
    // Children marked in "fit" (bars) are as big as their content and the rest share what's left.
    void FitSplit(_In_ controls::Grid const& grid, _In_ Node const& node, _In_ std::vector<double> const& minimums, _In_ double gap, _In_ std::vector<bool> const& fit = {});

    // Styles from the library's resource dictionary (DockResources.cpp). They use theme
    // resources, so light, dark, and high contrast all follow Windows.
    xaml::Style DockStyle(_In_ wchar_t const* key);
    void InstallDockResources();

    // The appearance dictionary in the app's resources (DockAppearance.cpp): installs it the first
    // time, then writes the appearance's resolved values into it.
    void InstallAppearanceResources(_In_ Appearance const& appearance);

    // Where resource problems go (DockOptions::reportError), besides the trace.
    void SetResourceErrorReporter(_In_ std::function<void(std::wstring const&)> reporter);
    void ReportResourceError(_In_ std::wstring const& text);

    // Smooth rounded corners at any scale: a composition clip that follows the element's size.
    void RoundCorners(_In_ xaml::FrameworkElement const& element, _In_ double radius);

    // A resource by key from the app's resources, searching merged and theme dictionaries.
    foundation::IInspectable FindAppResource(_In_ wchar_t const* key);

    controls::FontIcon MakeIcon(_In_ wchar_t const* glyph, _In_ double size = 12);

    // Where a context request came from, relative to element: the pointer for a right-click or a
    // press and hold, or nothing for Shift+F10 and the Menu key.
    std::optional<foundation::Point> ContextPoint(_In_ xaml::UIElement const& element, _In_ input::ContextRequestedEventArgs const& args);

    // An edge as commands write it (Left, Right, Top, Bottom), and as a collapsed-panes strip is named.
    wchar_t const* EdgeName(_In_ Side edge);
    std::wstring EdgeLabel(_In_ Side edge);

    // An edge as menus show it.
    std::wstring EdgeText(_In_ Side edge);

    // Where a pane goes, as announcements say it: beside a group ("left of Explorer, Main window"),
    // or along an edge of a window ("along the top of the Main window").
    std::wstring WhereBeside(_In_ Side side, _In_ std::wstring const& group, _In_ std::wstring const& window);
    std::wstring WhereAlongEdge(_In_ Side edge, _In_ std::wstring const& window);
}
