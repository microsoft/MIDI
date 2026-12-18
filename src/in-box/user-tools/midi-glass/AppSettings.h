// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiAppSettings.h"
#include "GlassAutomation.h"
#include "PaletteView.h"

namespace midiglass
{
    // Appearance and window placement live in the shared base, but stay reachable through the
    // app's own namespace so call sites read the same as in every other tool.
    using midiapp::AppTheme;
    using midiapp::WindowBackdrop;
    using midiapp::WindowPlacementInfo;

    // How the library orders what it shows. Last used first is the default, because the thing
    // somebody wants is nearly always the thing they had open yesterday.
    enum class LibrarySort : int32_t
    {
        LastUsed = 0,
        Name = 1,
        LastChanged = 2,
    };

    class AppSettings : public midiapp::MidiAppSettings
    {
    public:
        static AppSettings& Current() noexcept;

        void Load() noexcept;

        LibrarySort LibrarySortOrder() const noexcept { return m_librarySort; }
        void LibrarySortOrder(_In_ LibrarySort value) noexcept;

        bool LibraryShowsList() const noexcept { return m_libraryShowsList; }
        void LibraryShowsList(_In_ bool value) noexcept;

        // Whether a running layout holds the machine awake. Off unless asked: a layout left
        // open on a laptop would otherwise keep it from sleeping all night.
        //
        // About this PC rather than about one layout, because it is a decision about the
        // machine's power behavior and somebody who wants it wants it for everything.
        bool KeepAwakeWhileRunning() const noexcept { return m_keepAwakeWhileRunning; }
        void KeepAwakeWhileRunning(_In_ bool value) noexcept;

        // Whether the font list offers every font on this PC rather than only the ones every PC
        // has. Off unless asked: a layout set in a font the next PC lacks looks different there.
        bool ShowAllFonts() const noexcept { return m_showAllFonts; }
        void ShowAllFonts(_In_ bool value) noexcept;

        // How the Add pane shows the controls: large icons, small icons or a list. The same choices
        // as MIDI Patchbay's Steps pane.
        ::midiapp::palette::PaletteView AddPaneView() const noexcept { return m_addPaneView; }
        void AddPaneView(_In_ ::midiapp::palette::PaletteView value) noexcept;

        // Whether Ask an AI assistant is offered. Some customers want no AI in their tools at all.
        bool ShowAssistant() const noexcept { return m_showAssistant; }
        void ShowAssistant(_In_ bool value) noexcept;

        // When a layout was last opened, as a FILETIME, or 0. Kept here rather than in the layout
        // file because "when did I last use this" is about this PC, and because writing the file
        // every time it opened would make every run look like an edit.
        int64_t LayoutLastUsed(_In_ std::wstring const& layoutFilePath) const noexcept;
        void RecordLayoutUse(_In_ std::wstring const& layoutFilePath) noexcept;

        // A layout file renamed from one path to another keeps when it was last used.
        void RenameLayouts(_In_ std::vector<std::pair<std::wstring, std::wstring>> const& renamed) noexcept;

        // Pinned to the top of the library. Kept here rather than in the layout file, because
        // which layouts somebody reaches for first is about this PC, and a shared layout
        // shouldn't arrive pinned. A renamed layout stays pinned.
        bool IsFavoriteLayout(_In_ std::wstring const& layoutFilePath) const noexcept;
        void FavoriteLayout(_In_ std::wstring const& layoutFilePath, _In_ bool favorite) noexcept;

        // Older builds kept the star in the layout file. True once those have been moved here.
        bool FavoritesMoved() const noexcept { return m_favoritesMoved; }
        void MoveFavorites(_In_ std::vector<std::wstring> const& layoutFilePaths) noexcept;

        // What a pack was last signed with, so a publisher doesn't pick it every time. The
        // certificate's SHA-1 thumbprint in hex, which is how the certificate store finds it.
        std::wstring SigningThumbprint() const noexcept;
        void SigningThumbprint(_In_ std::wstring const& value) noexcept;

        std::wstring TimestampServer() const noexcept;
        void TimestampServer(_In_ std::wstring const& value) noexcept;

        // The paired PC the last layout was sent to, by its key hash in hex, for "Sync to <name>".
        std::wstring SyncDeviceKey() const noexcept;
        void SyncDeviceKey(_In_ std::wstring const& value) noexcept;

        // The designer keeps its own window placement and its own pane sizes. It is a different
        // window doing a different job, so sharing the library's would make opening one move the
        // other.
        WindowPlacementInfo const& EditorPlacement() const noexcept { return m_editorPlacement; }
        void EditorPlacement(_In_ WindowPlacementInfo const& value) noexcept;

        int32_t EditorLeftPaneWidth() const noexcept { return m_editorLeftPaneWidth; }
        int32_t EditorInspectorWidth() const noexcept { return m_editorInspectorWidth; }
        int32_t EditorMonitorHeight() const noexcept { return m_editorMonitorHeight; }
        int32_t EditorZoomPercent() const noexcept { return m_editorZoomPercent; }

        void EditorPaneSizes(
            _In_ int32_t leftPaneWidth,
            _In_ int32_t inspectorWidth,
            _In_ int32_t monitorHeight,
            _In_ int32_t zoomPercent) noexcept;

        // Whether MCP clients may connect, and which ones the customer approved. Off until they
        // say so. Read and written straight from the registry each time, checked, and never part of
        // undo. In AppMcpSettings.cpp.
        bool McpEnabled() const;
        void McpEnabled(_In_ bool enabled) const;
        std::wstring McpApprovals() const;
        void McpApprovals(_In_ std::wstring const& value) const;

        // Which commands the customer lets scripts and MCP clients run, read from the registry each
        // time a step is checked. A command the customer hasn't set has its default. Never throws:
        // a value that can't be read counts as the default.
        bool CommandPermitted(_In_ assist::Requester who, _In_ std::wstring_view id) const noexcept;
        void CommandPermitted(_In_ assist::Requester who, _In_ std::wstring_view id, _In_ bool allowed) const;

    private:
        AppSettings() noexcept;

        void LoadRecentLayouts() noexcept;
        void SaveRecentLayouts() const noexcept;

        void LoadFavoriteLayouts() noexcept;
        void SaveFavoriteLayouts() const noexcept;

        // Bounded on purpose. A list nobody can see the end of is a list nobody can fix.
        static constexpr size_t MaximumRecentLayouts = 64;
        static constexpr size_t MaximumFavoriteLayouts = 256;

        LibrarySort m_librarySort{ LibrarySort::LastUsed };
        bool m_libraryShowsList{ false };
        bool m_keepAwakeWhileRunning{ false };
        bool m_showAllFonts{ false };
        ::midiapp::palette::PaletteView m_addPaneView{ ::midiapp::palette::DefaultView };
        bool m_showAssistant{ true };

        WindowPlacementInfo m_editorPlacement{};

        // Zero means "never set", so the first run uses what the XAML says rather than a number
        // invented here that would then be wrong in two places.
        int32_t m_editorLeftPaneWidth{ 0 };
        int32_t m_editorInspectorWidth{ 0 };
        int32_t m_editorMonitorHeight{ 0 };
        int32_t m_editorZoomPercent{ 0 };

        std::vector<std::pair<std::wstring, int64_t>> m_recentLayouts{};

        // Lowercase paths, like the recent list.
        std::vector<std::wstring> m_favoriteLayouts{};
        bool m_favoritesMoved{ false };
    };
}
