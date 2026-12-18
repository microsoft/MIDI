// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A tool's Settings window: one for the whole tool, a window of its own like Windows MIDI
// Sequencer's. It shows the rows of ToolSettingsCatalog.h plus the tool's own, and the keyboard
// shortcuts of every command, and hands each change to the tool's windows through the hooks.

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
    class SettingsPage;
    class CustomTab;
}

namespace commandkit::ui
{
    class ShortcutsView;
}

namespace midiapp
{
    class MidiAppSettings;
    class ToolSettingsWindow;

    struct ToolSettingsWindowHooks
    {
        using TextFunction = std::function<std::wstring(std::wstring const&)>;

        // The tool's words for a resource key.
        TextFunction Text;

        // The settings the tool keeps, for the rows every tool has.
        std::function<MidiAppSettings&()> Settings;

        // Adds every area, tab and setting (ToolSettingsCatalog's AddToolSettings, through the
        // tool's catalog).
        std::function<void(settingskit::Catalog&, TextFunction const&)> AddSettings;

        // Binds the tool's own rows. The theme, backdrop, color and always on top rows are bound
        // already.
        std::function<void(settingskit::Store&)> BindSettings;

        // Registers every command so its keys can be changed. runFor is what Settings does for a
        // command it can run itself, or null for one that only runs in the tool's other windows.
        std::function<std::vector<std::wstring>(commandkit::CommandRegistry&, TextFunction const&,
            std::function<std::function<void()>(std::wstring_view)> const& runFor)> RegisterCommands;

        // Registers settings.set and settings.reset.
        std::function<std::vector<std::wstring>(commandkit::CommandRegistry&, settingskit::Catalog const&,
            settingskit::Store&, TextFunction const&)> RegisterSettingsCommands;

        // Where the customer's keyboard shortcuts are kept, and the window's last layout. Empty
        // when they can't be.
        std::filesystem::path ShortcutsFile;
        std::filesystem::path LayoutFolder;

        std::wstring OnlineHelpUri;
        int IconResourceId{};

        // Runs on a later turn when the values or middle C tab changes how notes and values read.
        std::function<void(bool middleC)> RedrawValues;

        // Run on a later turn, after the control that made the change is done with its event.
        std::function<void(std::wstring const&)> ApplySettingChange;
        std::function<void(std::wstring const&)> ApplyShortcutOverrides;
        std::function<void(bool)> AlwaysOnTopFromPin;
        std::function<void()> ActivateLibrary;

        // The tool's MCP tab.
        std::function<std::shared_ptr<settingskit::ui::CustomTab>(settingskit::ui::SettingsPage&)> MakeMcpTab;

        // The window has closed and the dock is idle: the tool lets go of it.
        std::function<void(ToolSettingsWindow const*)> Release;

        // Where a key goes when the Settings window isn't recording a shortcut.
        std::function<docking::ShortcutRoute(docking::ShortcutKeyEvent const&, bool textFocused,
            commandkit::CommandRegistry&)> RouteKey;
    };

    class ToolSettingsWindow : public std::enable_shared_from_this<ToolSettingsWindow>
    {
    public:
        explicit ToolSettingsWindow(_In_ ToolSettingsWindowHooks hooks);
        virtual ~ToolSettingsWindow();

        ToolSettingsWindow(ToolSettingsWindow const&) = delete;
        ToolSettingsWindow& operator=(_In_ ToolSettingsWindow const&) = delete;

        // Makes the window and shows it where it was last time, with any panes torn off from it.
        // The first time, or when that can't be read, it's centered over anchor (or the primary
        // display when it has none). Throws when it can't; the caller lets go of the host then.
        void Start(_In_opt_ HWND anchor);

        // Brings the window forward, restoring it if it was minimized.
        void BringForward() noexcept;

        // Closes the window as its close button would.
        void Close() noexcept;

        // The window is closing or closed; the tool lets go of the host on a later turn.
        bool IsClosing() const noexcept { return m_closing; }

        // A setting changed outside the window (a pin button, say): its row shows the new value,
        // and nothing is applied a second time.
        void SettingChangedElsewhere(_In_ std::wstring const& id) noexcept;

        // The theme, backdrop, color or always on top changed: the window follows.
        void ApplyAppearance() noexcept;

        // Undoes everything Start did. Called by the tool on its own turn, after the window closed.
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
        std::wstring Text(_In_ std::wstring const& key) const;

        ToolSettingsWindowHooks m_hooks;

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

        // Where the window and its torn-off panes were.
        std::unique_ptr<docking::LayoutStore> m_layoutStore{};
        bool m_saveLayout{ false };
        bool m_layoutSaveQueued{ false };

        int m_storeListener{};
        bool m_closing{ false };
        bool m_shutDown{ false };
    };
}
