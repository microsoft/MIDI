// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The colored pictures beside the pages in a tool's left menu, drawn the way Windows Settings
// draws its own. The pictures are in NavIconPictures.h. Each one is redrawn for the light or dark
// theme and for the display scale. In high contrast the items get back the one-color icons from
// their XAML, because those follow the system colors.

namespace midiapp
{
    class NavIcons
    {
    public:
        NavIcons();

        // Remembers the item's icon from the XAML as its high contrast icon. picture is one of
        // the navpictures, which live for the whole run.
        void Add(_In_ winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem const& item, _In_ char const* picture);

        // Draws the pictures now and again whenever the theme, high contrast or the scale
        // changes. Call it once root is loaded; root's theme is the one the pictures follow.
        void Start(_In_ winrt::Microsoft::UI::Xaml::FrameworkElement const& root) noexcept;

    private:
        struct State;
        std::shared_ptr<State> m_state{};
    };
}
