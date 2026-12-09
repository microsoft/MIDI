// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommandBindings.h"

#include <winrt/Microsoft.UI.Xaml.h>

namespace midisequencer
{
    // UI-thread shell actions. Close before the shell releases its host windows.
    class ShellInformationCommands
    {
    public:
        ShellInformationCommands();
        ~ShellInformationCommands();
        ShellInformationCommands(ShellInformationCommands const&) = delete;
        ShellInformationCommands& operator=(ShellInformationCommands const&) = delete;

        void OpenHelp(_In_ CommandCompletion complete) const;
        void ShowAbout(_In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root, _In_ CommandCompletion complete) const;
        void DismissForRoot(_In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root) noexcept;
        void Close() noexcept;

    private:
        struct State;
        static winrt::fire_and_forget OpenHelpAsync(_In_ std::shared_ptr<State> state, _In_ CommandCompletion complete);
        static winrt::fire_and_forget ShowAboutAsync(
            _In_ std::shared_ptr<State> state,
            _In_ winrt::Microsoft::UI::Xaml::XamlRoot root,
            _In_ CommandCompletion complete);
        void DismissAbout() noexcept;

        std::shared_ptr<State> m_state;
    };
}
