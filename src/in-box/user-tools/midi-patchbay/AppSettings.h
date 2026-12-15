// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiAppSettings.h"
#include "MessageTransform.h"
#include "HighResolutionValueSettings.h"
#include "PatchbayAutomation.h"

namespace midipatchbay
{
    using midiapp::AppTheme;
    using midiapp::WindowBackdrop;
    using midiapp::WindowPlacementInfo;

    // How the Steps pane shows the steps that can be added. The numbers are saved, so don't change them.
    enum class StepsView
    {
        SmallIcons = 0,
        LargeIcons = 1,
        List = 2,
    };

    // The Steps pane's tiles, in DIPs. Large icons are square; small icons have one line of name.
    inline constexpr double LargeStepTileSize = 76;
    inline constexpr double SmallStepTileWidth = 58;
    inline constexpr double SmallStepTileHeight = 46;

    enum class PatchSortOrder
    {
        Newest = 0,
        Name = 1,
    };

    // Window appearance comes from the shared base. The rest is this app's own behavior, and it
    // matters more here than in the other tools: routing only exists while this process runs, so
    // whether it starts with Windows and whether closing the window really closes it are the two
    // settings a customer is most likely to change.
    class AppSettings : public midiapp::MidiAppSettings
    {
    public:
        static constexpr wchar_t SettingsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midipatchbay)";

        static AppSettings& Current() noexcept;

        void Load() noexcept;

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
        bool CommandPermitted(_In_ automation::Requester who, _In_ std::wstring_view id) const noexcept;
        void CommandPermitted(_In_ automation::Requester who, _In_ std::wstring_view id, _In_ bool allowed) const;

        PatchSortOrder SortOrder() const noexcept { return m_sortOrder; }
        void SortOrder(_In_ PatchSortOrder value) noexcept;

        // Deliberately off by default. A tool that quietly lives in the notification area without
        // the customer asking for it is not welcome, so this only turns on when they say so.
        bool MinimizeToNotificationArea() const noexcept { return m_minimizeToNotificationArea; }
        void MinimizeToNotificationArea(_In_ bool value) noexcept;

        bool StartMinimized() const noexcept { return m_startMinimized; }
        void StartMinimized(_In_ bool value) noexcept;

        bool WarnAboutLoops() const noexcept { return m_warnAboutLoops; }
        void WarnAboutLoops(_In_ bool value) noexcept;

        // Whether pressing Delete on the canvas asks first.
        bool ConfirmCanvasRemove() const noexcept { return m_confirmCanvasRemove; }
        void ConfirmCanvasRemove(_In_ bool value) noexcept;

        bool ActivateSavedPatchesAtStartup() const noexcept { return m_activateSavedPatchesAtStartup; }
        void ActivateSavedPatchesAtStartup(_In_ bool value) noexcept;

        // Whether Ask an AI assistant is offered. Some customers want no AI in their tools at all.
        bool ShowAssistant() const noexcept { return m_showAssistant; }
        void ShowAssistant(_In_ bool value) noexcept;

        // Whether an annotation's font list has every font on this PC, or only the ones every PC has.
        bool ShowAllFonts() const noexcept { return m_showAllFonts; }
        void ShowAllFonts(_In_ bool value) noexcept;

        // How MIDI 2.0 values, and any other value that is wider than 7 bits, are shown in
        // traffic windows and readouts: the shared High-resolution values setting.
        midiapp::valuedisplay::DisplayFormat HighResolutionValueFormat() const noexcept
        {
            return midiapp::valuedisplay::Format();
        }

        StepsView StepsPaneView() const noexcept { return m_stepsView; }
        void StepsPaneView(_In_ StepsView value) noexcept;

        // Whether the library shows the patches as a list rather than as tiles.
        bool LibraryShowsList() const noexcept { return m_libraryShowsList; }
        void LibraryShowsList(_In_ bool value) noexcept;

        // Where the last patch editor was. Every editor opens there, nudged along from the last.
        WindowPlacementInfo const& EditorPlacement() const noexcept { return m_editorPlacement; }
        void EditorPlacement(_In_ WindowPlacementInfo const& value) noexcept;

        // The per-user Run entry. Reads and writes HKCU directly rather than caching, because the
        // customer can change it outside the app.
        static bool StartsWithWindows() noexcept;
        static bool TrySetStartsWithWindows(_In_ bool value) noexcept;

    private:
        AppSettings() noexcept;

        PatchSortOrder m_sortOrder{ PatchSortOrder::Newest };
        bool m_minimizeToNotificationArea{ false };
        bool m_startMinimized{ false };
        bool m_warnAboutLoops{ true };
        bool m_confirmCanvasRemove{ true };
        bool m_activateSavedPatchesAtStartup{ true };
        bool m_showAssistant{ true };
        bool m_showAllFonts{ false };
        StepsView m_stepsView{ StepsView::LargeIcons };
        bool m_libraryShowsList{ false };

        WindowPlacementInfo m_editorPlacement{};
    };
}
