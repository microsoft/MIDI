// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Connects a WinUI element to the status bar's action hints (CommandKit's ActionHints.h): the
// element's hints show while a mouse or pen is over it. Touch is ignored, because a finger isn't
// over anything until it presses.
//
// - The handlers see events other controls already handled, so a Button's hints show even though
//   the Button marks its pointer events handled.
// - Pointer events go up from a child to the elements around it. An element only leaves when the
//   pointer is outside its own bounds, not when it leaves a child.
// - The element leaves when it's unloaded or collapsed, and an element that never says it left is
//   dropped the next time the pointer enters something (ActionHints::Enter's pointerEvent).
// - Move-only. Destroying it, or Detach, removes the handlers and the element's hints at once,
//   even while the pointer is over the element. It holds the element and the hints weakly, so it
//   never keeps either alive.
// - UI thread only.

#pragma once

#include "ActionHints.h"

#include <cstdint>
#include <memory>

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Xaml.h>

namespace docking::ui
{
    struct ActionHintContext
    {
        winrt::Windows::Foundation::Point Position{};
        winrt::Microsoft::UI::Xaml::UIElement Element{ nullptr };
        winrt::Microsoft::UI::Xaml::DependencyObject Source{ nullptr };
        bool Control{};
        bool Shift{};
        bool Alt{};
        bool Focused{};
        bool FocusWithin{};
        bool LeftButton{};
        bool RightButton{};
    };

    class ActionHintAttachment
    {
    public:
        using ContextProvider = std::function<std::vector<commandkit::ActionHint>(ActionHintContext const&)>;

        ActionHintAttachment() noexcept = default;

        // Does nothing (Attached is false) if the hints are closed or the element is null.
        ActionHintAttachment(
            _In_ std::shared_ptr<commandkit::ActionHints> const& hints,
            _In_ winrt::Microsoft::UI::Xaml::UIElement const& element,
            _In_ commandkit::ActionHints::Provider provider);
        // Observes movement and refreshes after keys/focus change in the element's current window.
        // Position is relative to the element; modifiers and focus are read when the provider runs.
        // Observation never handles an event, captures a pointer, or changes focus.
        ActionHintAttachment(
            _In_ std::shared_ptr<commandkit::ActionHints> const& hints,
            _In_ winrt::Microsoft::UI::Xaml::UIElement const& element,
            _In_ ContextProvider provider);
        ~ActionHintAttachment();

        ActionHintAttachment(_Inout_ ActionHintAttachment&& other) noexcept;
        ActionHintAttachment& operator=(_Inout_ ActionHintAttachment&& other) noexcept;
        ActionHintAttachment(ActionHintAttachment const&) = delete;
        ActionHintAttachment& operator=(ActionHintAttachment const&) = delete;

        void Detach() noexcept;
        bool Attached() const noexcept;

    private:
        struct State;
        std::shared_ptr<State> m_state{};
    };
}
