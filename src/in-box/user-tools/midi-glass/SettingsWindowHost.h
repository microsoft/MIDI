// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window: one for the whole app, a window of its own like Windows MIDI Sequencer's.
// It shows the settings in AppSettings that the customer chooses, and the keyboard shortcuts of
// every command, and hands each change to the library and the layout editors through App.

#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "CommandRegistry.h"
#include "DockLayout.h"
#include "SettingsCatalog.h"
#include "SettingsStore.h"
#include "ShortcutRouting.h"

namespace docking
{
    // Glass's document\LayoutStore.h has the same name, so the .cpp includes this one.
    class LayoutStore;
}

namespace docking::ui
{
    class DockManager;
    struct HostAppearanceTarget;
}

namespace settingskit::ui
{
    class SettingsWindow;
}

namespace commandkit::ui
{
    class ShortcutsView;
}

namespace midiglass
{
    // The customer's keyboard shortcuts: %LOCALAPPDATA%\Microsoft\MIDI Glass\Keyboard shortcuts.json.
    // Empty when that folder can't be found.
    std::filesystem::path ShortcutsFile();

    class SettingsWindowHost : public std::enable_shared_from_this<SettingsWindowHost>
    {
    public:
        SettingsWindowHost();
        ~SettingsWindowHost();

        SettingsWindowHost(SettingsWindowHost const&) = delete;
        SettingsWindowHost& operator=(SettingsWindowHost const&) = delete;

        // Makes the window and shows it where it was last time, with any panes torn off from it.
        // The first time, or when that can't be read, it's centered over anchor (or the primary
        // display when it has none). Throws when it can't; the caller lets go of the host then.
        void Start(_In_opt_ HWND anchor);

        // Brings the window forward, restoring it if it was minimized.
        void BringForward() noexcept;

        // Closes the window as its close button would.
        void Close() noexcept;

        // The window is closing or closed; App lets go of the host on a later turn.
        bool IsClosing() const noexcept { return m_closing; }

        // A setting changed outside the window (the library's pin button, say): its row shows the
        // new value, and nothing is applied a second time.
        void SettingChangedElsewhere(_In_ std::wstring const& id) noexcept;

        // The theme, backdrop, color or always on top changed: the window follows.
        void ApplyAppearance() noexcept;

        // Undoes everything Start did. Called by App on its own turn, after the window closed.
        void Shutdown() noexcept;

    private:
        void BindSettings();
        void RegisterCommands();
        std::function<void()> AttachAppearance(_In_ docking::ui::HostAppearanceTarget const& target);
        winrt::Microsoft::UI::Xaml::UIElement MakeShortcutsPane();
        void OnSettingChanged(_In_ std::wstring const& id) noexcept;
        void OnShortcutsChanged() noexcept;
        void OnMainWindowClosing() noexcept;
        void SaveLayout() noexcept;
        void QueueLayoutSave() noexcept;
        docking::ShortcutRoute RouteKey(_In_ docking::ShortcutKeyEvent const& event) noexcept;

        // In this order, so the window goes before what it shows (destruction is in reverse).
        commandkit::CommandRegistry m_registry{};
        settingskit::Catalog m_catalog{};
        settingskit::Store m_store;
        std::shared_ptr<docking::ui::DockManager> m_dock{};
        std::shared_ptr<settingskit::ui::SettingsWindow> m_settings{};

        // Views of earlier Keyboard shortcuts panes can still own queued callbacks.
        std::vector<std::shared_ptr<commandkit::ui::ShortcutsView>> m_shortcutViews{};

        std::vector<std::weak_ptr<std::function<void()>>> m_appearanceRefreshers{};

        // Each window's root, to see whether a text box has focus when a key comes in.
        std::map<docking::WindowId, winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::Grid>> m_hostRoots{};

        // Where the window and its torn-off panes were, kept beside the editors' pane layouts.
        std::unique_ptr<docking::LayoutStore> m_layoutStore{};
        bool m_saveLayout{ false };
        bool m_layoutSaveQueued{ false };

        int m_storeListener{};
        bool m_closing{ false };
        bool m_shutDown{ false };
    };
}
