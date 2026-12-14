// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommandBindings.h"

#include <map>
#include <memory>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace midisequencer
{
    enum class NativeTextCommand
    {
        Undo,
        Redo,
        Cut,
        Copy,
        Paste,
        Delete,
        SelectAll,
    };

    // UI-thread shell state. A command keeps only its lease and id, never a control.
    // Moving focus to a menu is allowed; changing or unloading its target is not.
    class NativeTextCommands
    {
    public:
        explicit NativeTextCommands(_In_ std::function<void(CommandResult const&)> report);
        ~NativeTextCommands();
        NativeTextCommands(NativeTextCommands const&) = delete;
        NativeTextCommands& operator=(NativeTextCommands const&) = delete;

        // Observes native keyboard/context-menu Copy and Cut as well as command invocations.
        // Attach each host before showing it, then release it before closing or disconnecting.
        void ObserveRoot(_In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root);
        void ReleaseRoot(_In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root) noexcept;
        // Null means the focused control has no supported native text operations.
        std::shared_ptr<NativeTextCommandTarget const> Capture(_In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root);
        CommandEnablement Enablement(
            _In_ NativeTextCommand command,
            _In_ std::shared_ptr<NativeTextCommandTarget const> const& lease) const;
        void Run(
            _In_ NativeTextCommand command,
            _In_ std::shared_ptr<NativeTextCommandTarget const> lease,
            _In_ CommandCompletion complete) const noexcept;
        void Clear() noexcept;

    private:
        struct State;
        struct Target;
        struct Resolution;
        static bool OwnsRoot(_In_ State const& state, _In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root);
        static void ObserveTree(_In_ std::shared_ptr<State> const& state, _In_ winrt::Microsoft::UI::Xaml::DependencyObject const& element);
        static void ObserveControl(_In_ std::shared_ptr<State> const& state, _In_ winrt::Microsoft::UI::Xaml::Controls::TextBox const& control);
        static std::shared_ptr<NativeTextCommandTarget const> CaptureControl(
            _In_ std::shared_ptr<State> const& state, _In_ winrt::Microsoft::UI::Xaml::Controls::TextBox const& control);
        static Resolution Resolve(_In_ std::shared_ptr<State> const& state, _In_ std::shared_ptr<NativeTextCommandTarget const> const& lease);
        static void Complete(_In_ std::shared_ptr<State> const& state, _In_ CommandResult result, _In_ CommandCompletion const& complete) noexcept;
        static void Invoke(_In_ std::shared_ptr<State> state, _In_ NativeTextCommand command,
            _In_ std::shared_ptr<NativeTextCommandTarget const> lease, _In_ CommandCompletion complete) noexcept;
        static winrt::fire_and_forget PublishSelectionAsync(_In_ std::shared_ptr<State> state, _In_ bool cut,
            _In_ std::shared_ptr<NativeTextCommandTarget const> lease, _In_ CommandCompletion complete);

        std::shared_ptr<State> m_state{};
    };
}
