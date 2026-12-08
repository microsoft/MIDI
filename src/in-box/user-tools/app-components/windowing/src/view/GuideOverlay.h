// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The dock guides and the drop preview, drawn in a window of their own that sits above every
// other window (the one being dragged included), lets the mouse through, and never takes focus.
// One overlay covers the window under the pointer; it moves as the pointer moves between windows
// and monitors.

#pragma once

#include "Geometry.h"

namespace docking::ui
{
    struct GuideColors
    {
        D2D1_COLOR_F accent{ 0.30f, 0.76f, 1.0f, 1.0f };
        D2D1_COLOR_F onAccent{ 0.0f, 0.14f, 0.23f, 1.0f };
        D2D1_COLOR_F plate{ 0.17f, 0.17f, 0.18f, 1.0f };
        D2D1_COLOR_F button{ 0.24f, 0.24f, 0.26f, 1.0f };
        D2D1_COLOR_F edge{ 0.40f, 0.40f, 0.43f, 1.0f };
        D2D1_COLOR_F part{ 0.48f, 0.48f, 0.52f, 1.0f };
        D2D1_COLOR_F focus{ 1.0f, 1.0f, 1.0f, 1.0f };
    };

    // Colors that follow the app's theme, Windows' accent color, and high contrast.
    GuideColors CurrentGuideColors(_In_ bool dark);

    struct OverlayScene
    {
        Rect area;
        std::vector<Guide> groupGuides;
        std::vector<Guide> edgeGuides;
        std::optional<Rect> diamond;
        std::optional<Guide> hot;
        std::optional<Guide> keyboardFocus;
        std::optional<Rect> preview;
        double scale = 1.0;
    };

    class GuideOverlay
    {
    public:
        GuideOverlay();
        ~GuideOverlay();

        void Show(_In_ OverlayScene const& scene, _In_ GuideColors const& colors);
        void Hide();
        bool Visible() const { return m_visible; }

    private:
        HWND m_hwnd = nullptr;
        bool m_visible = false;
        wil::com_ptr<ID2D1Factory> m_factory;
        wil::com_ptr<ID2D1DCRenderTarget> m_target;
    };
}
