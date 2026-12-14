// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What the thing under the pointer does, for a status bar: "Click or Space: Play or stop".
//
// Plain C++ with no WinUI, like the rest of CommandKit. A view library connects it to elements
// (the docking library's ActionHintAttach.h does it for WinUI), and the app gives it one place to
// write, the sink, which is normally a line in its status bar.
//
// - Each element registers a provider. It's asked for the element's hints when the pointer
//   arrives, not when it registers, so the keys shown are always the ones in force after any
//   override, and a command that can't run right now is left out.
// - Elements nest. The deepest element the pointer is over wins. Leaving it shows the hints of
//   the one around it again.
// - Unregister and Close take effect at once, even while the pointer is over the element, and even
//   when a provider calls them while it's being asked: what that provider returns isn't shown.
// - Use it on the UI thread only, like the registry. Nothing here is thread safe.
// - The text isn't for screen readers: it changes every time the pointer moves. Don't write it to
//   a live region. Tooltips and AutomationProperties keep doing that job.

#pragma once

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace commandkit
{
    class CommandRegistry;

    struct ActionHint
    {
        // A command. Its keys are its effective shortcuts, and its full name is the action unless
        // action is set. A command that isn't registered, or can't run now, is left out.
        std::wstring commandId;

        // A pointer gesture, already in the app's language, such as "Drag" or "Double-click".
        std::wstring gesture;

        // What it does, such as "Move the clip". Empty for a command uses the command's name.
        std::wstring action;
    };

    class ActionHints
    {
    public:
        using Provider = std::function<std::vector<ActionHint>()>;
        using Sink = std::function<void(std::wstring const& text)>;

        // At most this many hints are shown for one element, and the text is cut at MaximumText
        // characters, so a provider can't fill the status bar.
        static constexpr size_t MaximumHints = 6;
        static constexpr size_t MaximumText = 300;

        // The registry must outlive this object, or Close must be called before the registry goes.
        explicit ActionHints(_In_ CommandRegistry& registry);
        ~ActionHints();
        ActionHints(ActionHints const&) = delete;
        ActionHints& operator=(ActionHints const&) = delete;

        // Where the text goes. It's called with empty text to clear the line.
        void SetSink(_In_ Sink sink);

        // A number for the element, never 0. The provider is only called while the pointer is over
        // the element. 0 after Close.
        int Register(_In_ Provider provider);
        void Unregister(_In_ int token) noexcept;

        // The pointer arrived at the element or left it. depth is how deep the element is in its
        // tree: of two elements the pointer is over, the deeper one's hints show, and of two at the
        // same depth, the one entered last. Unknown tokens are ignored.
        //
        // pointerEvent, when it isn't 0, is the same for every Enter one pointer movement causes
        // (in WinUI, the pointer point's FrameId). Elements entered by an earlier movement at the
        // same depth or deeper are then dropped, because they can't be around this one: the
        // pointer has left them even if they never said so, as an element that collapses or is
        // disabled under the pointer doesn't.
        void Enter(_In_ int token, _In_ size_t depth = 0, _In_ uint64_t pointerEvent = 0) noexcept;
        void Leave(_In_ int token) noexcept;

        // Asks the element under the pointer again, after something that changes which of its
        // commands can run. Changes to shortcuts and to which commands are registered don't need
        // this: they're seen without it.
        void Refresh() noexcept;

        // Clears the line and stops for good: later calls do nothing.
        void Close() noexcept;

        // What the sink was last given.
        std::wstring const& Shown() const noexcept;

        // The line for these hints, as the sink gets it: each hint as "keys: action", with its
        // gesture first, then its keys, apart by " or ", and the hints apart by " · ". Hints with
        // nothing to press or nothing to say are left out.
        std::wstring Text(_In_ std::vector<ActionHint> const& hints) const;

    private:
        struct State;
        std::shared_ptr<State> m_state;
    };
}
