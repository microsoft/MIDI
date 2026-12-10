// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A row of controls that wraps onto more rows when it's too narrow: a pane's toolbar, filter
// chips, a search box with its buttons. Part of ShortcutsView.lib; hosts can use it too
// (README.md, "WrapRow").

#pragma once

#include <sal.h>

#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace commandkit::ui
{
    // WinUI has no wrapping panel, so the controls are moved between plain Grids, one per row,
    // inside Root(), when the width changes. Use it on the UI thread only.
    //
    // The row owns where its controls sit: don't put them in another parent, and don't add one
    // twice. Each time the rows change, every control leaves its old row and joins a new one, so
    // a control that has focus can lose it; Arrange only changes the rows when a control moves to
    // another row (or force is set).
    //
    // Width only: the row is as tall as its rows. In a docked bar (PaneSpec::bar) the manager
    // follows that height by itself; a pane that needs room below the row reports it with
    // PaneSpec::contentMinHeight.
    class WrapRow
    {
    public:
        explicit WrapRow(_In_ double columnSpacing = 6, _In_ double rowSpacing = 6);

        winrt::Microsoft::UI::Xaml::Controls::StackPanel Root() const { return m_root; }

        // stretch: the control takes the rest of its row, at least minWidth wide. end: the control
        // sits at the right end of its row.
        void Add(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& element, _In_ double minWidth = 0, _In_ bool stretch = false, _In_ bool end = false);

        // Call when the width the row has changes, or a control's width does (force).
        void Arrange(_In_ double width, _In_ bool force = false);

        // Call when a control's width may have changed: the same width, measured again.
        void Rearrange() { Arrange(m_width); }

    private:
        struct Item
        {
            winrt::Microsoft::UI::Xaml::FrameworkElement element{ nullptr };
            double minWidth = 0;
            bool stretch = false;
            bool end = false;
        };

        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_root{ nullptr };
        std::vector<Item> m_items;
        std::vector<size_t> m_rowOf;
        double m_spacing = 6;
        double m_width = 0;
    };
}
