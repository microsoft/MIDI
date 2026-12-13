// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppearanceSettings.h"
#include "ThemeColor.h"

#include <winrt/Microsoft.UI.Xaml.h>

namespace themeengine { struct ThemeDefinition; }
namespace settingskit::ui { class SettingsPage; class CustomTab; }

namespace midisequencer
{
    struct SettingsOutputSnapshot
    {
        // Existing discovery's output-capable endpoints, each with its real endpoint device id.
        std::vector<EndpointRef> Choices;
        EndpointRef GeneralMidiSynth;
    };

    struct SequencerSettingsPagesHost
    {
        // The returned lease must keep the adapter, journal, settings and refresh owner alive.
        std::function<std::shared_ptr<AppearanceSettingsAdapter>()> Adapter;
        std::function<SettingsOutputSnapshot()> Outputs;
        std::function<void(CommandResult const&)> Report;
        std::function<void()> InvalidateCommands;
        std::function<std::vector<std::shared_ptr<themeengine::ThemeDefinition const>>()> Styles;
        std::function<winrt::Microsoft::UI::Xaml::UIElement(
            themeengine::ThemeDefinition const&, bool, std::optional<themeengine::Color>)> MakeStylePreview;
        // Where performances go when no folder is chosen.
        std::function<std::wstring()> UsualPerformanceFolder;
        // Shows the folder picker in the page's window, starting at the chosen folder (empty for the
        // usual one). nullopt when the person cancels or the window is closing.
        std::function<std::optional<std::wstring>(
            winrt::Microsoft::UI::Xaml::XamlRoot const&, std::wstring const&)> PickPerformanceFolder;
        // The High-resolution values setting changed, so everything that shows a velocity is drawn
        // again. The setting has already saved the choice.
        std::function<void()> ValueFormatChanged;
    };

    namespace settingspages { struct State; }

    // UI-thread only. Retain alongside SettingsWindow, and shut down before its adapter/journal.
    // The host's existing discovery callback can rebuild the default-output page.
    class SequencerSettingsPages final
    {
    public:
        explicit SequencerSettingsPages(_In_ SequencerSettingsPagesHost host);
        ~SequencerSettingsPages() noexcept;
        SequencerSettingsPages(_In_ SequencerSettingsPages const&) = delete;
        SequencerSettingsPages& operator=(_In_ SequencerSettingsPages const&) = delete;

        std::shared_ptr<settingskit::ui::CustomTab> MakeCustomTab(_Inout_ settingskit::ui::SettingsPage& page);
        // Call before moving/closing a host; do not proceed on a refusal.
        CommandResult FinishColorEdit(_In_ bool commit);
        void Shutdown() noexcept;

    private:
        std::shared_ptr<settingspages::State> m_state;
    };
}
