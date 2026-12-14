// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Keeping a DockManager's appearance in step with appearance.json, and a menu for trying the
// settings in an app that has no settings window for them.
//
//   docking::ui::AppearanceFile appearance(dock, dataFolder / L"appearance.json");
//   appearance.Load();                                  // at start, before or after Start
//   docking::ui::FillAppearanceMenu(menuBarItem, appearance, { L"browser", L"inspector" });
//
// The file is read again whenever someone saves it (checked once a second), so a hand edit, or
// another copy of the app writing it, applies live.

#pragma once

#include "Appearance.h"
#include "DockLayout.h"

#include <filesystem>
#include <functional>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace docking::ui
{
    class DockManager;

    class AppearanceFile
    {
    public:
        AppearanceFile(_Inout_ DockManager& dock, _In_ std::filesystem::path file);
        ~AppearanceFile();

        AppearanceFile(AppearanceFile const&) = delete;
        AppearanceFile& operator=(AppearanceFile const&) = delete;

        // Reads the file (missing or unreadable means the defaults) and applies it.
        void Load();

        // Applies a change and saves it.
        void Apply(_In_ Appearance appearance);

        Appearance const& Current() const;
        std::filesystem::path const& Path() const { return m_file; }
        DockManager& Dock() const { return m_dock; }

    private:
        DockManager& m_dock;
        std::filesystem::path m_file;
        std::filesystem::file_time_type m_stamp{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_timer{ nullptr };

        void Watch();
    };

    // Density, pane spacing (0, 4, 12), corners (0, 6), backdrop, a "Small panes" example that
    // overrides `examplePanes` (smaller text and tab titles, Max density, an amber tab title), Reload
    // appearance, and Use defaults. Checks follow the current settings.
    void FillAppearanceMenu(_In_ winrt::Microsoft::UI::Xaml::Controls::MenuBarItem const& menu, _Inout_ AppearanceFile& file, _In_ std::vector<PaneId> examplePanes);
}
