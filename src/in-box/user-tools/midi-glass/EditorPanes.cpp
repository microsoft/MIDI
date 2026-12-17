// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What the editor remembers about where it was: the window, the zoom, and the height of the
// action list. The panes themselves are kept by the docking library (EditorWindowDocking.cpp).

#include "pch.h"
#include "ThemeBrushes.h"
#include "EditorWindow.xaml.h"

#include "AppSettings.h"

namespace winrt::midiglass::implementation
{
    namespace
    {
        constexpr double MinimumMessageListHeight = 48.0;
        constexpr double DefaultMessageListHeight = 150.0;
        constexpr double MessageListKeyboardStep = 32.0;

        // The same bounds the canvas enforces, so a remembered zoom cannot come back as one the
        // zoom buttons would refuse.
        constexpr double MinimumRememberedScale = glass::MinimumEditorZoom;
        constexpr double MaximumRememberedScale = glass::MaximumEditorZoom;

        // What the designer opens at the very first time, before there is anything to remember.
        constexpr int32_t DefaultEditorWidth = 1500;
        constexpr int32_t DefaultEditorHeight = 950;
    }

    _Use_decl_annotations_
    void EditorWindow::ResizeMessageList(double height)
    {
        auto const maximum = (std::max)(DefaultMessageListHeight, MidiPane().ActualHeight());
        height = std::clamp(height, MinimumMessageListHeight, maximum);

        MessageList().MaxHeight(height);
        MessageList().Height(height);
    }

    _Use_decl_annotations_
    void EditorWindow::OnMessageListResizeDelta(
        foundation::IInspectable const& sender,
        controls::Primitives::DragDeltaEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);

        try
        {
            ResizeMessageList(MessageList().ActualHeight() + args.VerticalChange());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to resize the action list.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnMessageListResizeKeyDown(
        foundation::IInspectable const& sender,
        xaml::Input::KeyRoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);

        try
        {
            auto const key = args.Key();

            if (key == winrt::Windows::System::VirtualKey::Up ||
                key == winrt::Windows::System::VirtualKey::Down)
            {
                ResizeMessageList(MessageList().ActualHeight() +
                    (key == winrt::Windows::System::VirtualKey::Down
                        ? MessageListKeyboardStep : -MessageListKeyboardStep));
                args.Handled(true);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to resize the action list with the keyboard.")
    }

    // A divider that looks exactly like the line beside it gives nobody a reason to try dragging
    // it, so it takes the system resize cursor.
    //
    // ProtectedCursor is protected on UIElement and so is not on the projected type, but the
    // interface that carries it is projected and the object implements it, so it can be reached
    // by QueryInterface without subclassing every divider.
    _Use_decl_annotations_
    void EditorWindow::InitializeSplitters()
    {
        try
        {
            auto const apply = [](xaml::UIElement const& element, bool horizontal)
                {
                    if (auto const protectedElement = element.try_as<xaml::IUIElementProtected>())
                    {
                        protectedElement.ProtectedCursor(
                            winrt::Microsoft::UI::Input::InputSystemCursor::Create(
                                horizontal
                                    ? winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast
                                    : winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeNorthSouth));
                    }
                };

            apply(MessageListSplitter(), false);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to give the dividers a resize cursor.")
    }

    // ---------------------------------------------------------------- remembering the place

    _Use_decl_annotations_
    void EditorWindow::RestoreWindowPlacement(int32_t cascadeOffset)
    {
        try
        {
            auto saved = ::midiglass::AppSettings::Current().EditorPlacement();

            // A cascade is only worth anything on a window that is not maximized, and only when
            // there is a saved position to move away from.
            if (saved.Valid && cascadeOffset > 0 && !saved.Maximized)
            {
                saved.X += cascadeOffset;
                saved.Y += cascadeOffset;
            }

            midiapp::WindowChrome::RestorePlacement(
                *this, saved, DefaultEditorWidth, DefaultEditorHeight);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to restore the editor window placement.")
    }

    // The zoom is part of where somebody left off, the same as the window position.
    void EditorWindow::RestoreEditorPanes()
    {
        try
        {
            auto const& settings = ::midiglass::AppSettings::Current();

            // Zero means Fit, which is what a layout opens at unless somebody chose otherwise.
            if (auto const zoom = settings.EditorZoomPercent(); zoom > 0)
            {
                m_zoomIsFit = false;
                m_canvasScale = std::clamp(zoom / 100.0, MinimumRememberedScale, MaximumRememberedScale);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to restore the editor panes.")
    }

    void EditorWindow::SaveEditorPlacement()
    {
        try
        {
            auto& settings = ::midiglass::AppSettings::Current();

            auto const placement = midiapp::WindowChrome::CapturePlacement(*this);

            if (placement.Valid)
            {
                settings.EditorPlacement(placement);
            }

            // The pane sizes from before the panes could move are left as they were: they're the
            // first sizes of the standard arrangement.
            settings.EditorPaneSizes(
                settings.EditorLeftPaneWidth(),
                settings.EditorInspectorWidth(),
                settings.EditorMonitorHeight(),
                m_zoomIsFit ? 0 : static_cast<int32_t>(std::lround(m_canvasScale * 100.0)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to remember where the editor was.")
    }
}
