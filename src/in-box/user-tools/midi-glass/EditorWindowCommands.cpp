// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What each command in GlassCommands.cpp does in a layout editor window, and when it can run.
// The keys, the menu bar, the toolbar and the command palette all come through RunCommand, so an
// action works the same however it's started.

#include "pch.h"
#include "EditorWindow.xaml.h"

#include "App.xaml.h"
#include "SettingsWindowHost.h"
#include "StringResources.h"
#include "SyncDialogs.h"

#include <filesystem>

namespace commands = ::midiglass::commands;
namespace resources = ::midiglass::resources;

namespace winrt::midiglass::implementation
{
    namespace
    {
        constexpr wchar_t OnlineHelpUri[] = L"https://microsoft.github.io/MIDI/tools/midiglass/";

        // The arrange commands and the tags the Arrange flyout has always used for them.
        struct ArrangeTag
        {
            wchar_t const* CommandId;
            wchar_t const* Tag;
        };

        constexpr ArrangeTag ArrangeTags[]
        {
            { L"arrange.alignLeft", L"alignleft" },
            { L"arrange.alignCenter", L"aligncenterx" },
            { L"arrange.alignRight", L"alignright" },
            { L"arrange.alignTop", L"aligntop" },
            { L"arrange.alignMiddle", L"aligncentery" },
            { L"arrange.alignBottom", L"alignbottom" },
            { L"arrange.distributeHorizontally", L"spreadx" },
            { L"arrange.distributeVertically", L"spready" },
            { L"arrange.bringToFront", L"tofront" },
            { L"arrange.bringForward", L"forward" },
            { L"arrange.sendBackward", L"backward" },
            { L"arrange.sendToBack", L"toback" },
        };

        wchar_t const* TagForArrangeCommand(_In_ std::wstring const& id) noexcept
        {
            for (auto const& entry : ArrangeTags)
            {
                if (id == entry.CommandId)
                {
                    return entry.Tag;
                }
            }

            return nullptr;
        }

        // The layout settings sections the Layout and Devices menus open.
        struct SettingsSection
        {
            wchar_t const* CommandId;
            wchar_t const* Pane;
        };

        constexpr SettingsSection SettingsSections[]
        {
            { L"file.layoutDetails", L"name" },
            { L"layout.theme", L"appearance" },
            { L"layout.pages", L"pages" },
            { L"layout.behavior", L"behavior" },
            { L"layout.accessibility", L"accessibility" },
            { L"devices.outputs", L"outputs" },
            { L"devices.remote", L"remote" },
        };

        bool IsOneOf(_In_ std::wstring const& id, _In_ std::initializer_list<wchar_t const*> ids) noexcept
        {
            for (auto const* one : ids)
            {
                if (id == one)
                {
                    return true;
                }
            }

            return false;
        }
    }

    void EditorWindow::InitializeCommands() noexcept
    {
        try
        {
            auto const failed = commands::RegisterCommands(m_commands,
                [](std::wstring const& key) { return std::wstring{ resources::GetString(key) }; },
                [this](commands::CommandSpec const& spec) { return CommandActionFor(spec.Id); });

            for (auto const& id : failed)
            {
                MIDIAPP_LOG_INFO_WITH_DETAIL(L"A command could not be registered.", id.c_str());
            }

            // The customer's own keys. A file that can't be read leaves the default keys.
            if (auto const file = ::midiglass::ShortcutsFile(); !file.empty() && std::filesystem::exists(file))
            {
                std::wstring error{};

                if (!m_commands.LoadOverridesFile(file, &error))
                {
                    MIDIAPP_LOG_INFO_WITH_DETAIL(L"Unable to read the keyboard shortcuts file.", error.c_str());
                }
            }

            m_commandOverridesToken = m_commands.AddOverridesListener([weak = get_weak()]()
                {
                    if (auto strong = weak.get())
                    {
                        strong->RefreshCommandText();
                    }
                });

            // Scripts and MCP clients read the layout through this. It lives in the editor's own
            // registry, so it goes with the editor.
            if (!::midiglass::assist::RegisterLayoutInspection(m_commands,
                [weak = get_weak()]()
                {
                    auto const strong = weak.get();
                    return strong != nullptr ? strong->InspectLayout() : ::midiglass::assist::LayoutInspection{};
                },
                [](std::wstring_view key) { return std::wstring{ resources::GetString(key) }; }))
            {
                MIDIAPP_LOG_INFO_WITH_DETAIL(L"A command could not be registered.", ::midiglass::assist::InspectCommandId);
            }

            RefreshCommandText();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the commands.")
    }

    _Use_decl_annotations_
    void EditorWindow::ApplyShortcutOverrides(std::wstring const& json) noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            std::wstring error{};

            if (!m_commands.LoadOverrides(json, &error))
            {
                MIDIAPP_LOG_INFO_WITH_DETAIL(L"Unable to apply the changed keyboard shortcuts.", error.c_str());
            }

            // The menus and tooltips name the new keys.
            RefreshCommandText();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the changed keyboard shortcuts.")
    }

    void EditorWindow::ShutdownCommands() noexcept
    {
        try
        {
            if (m_commandOverridesToken != 0)
            {
                m_commands.RemoveListener(std::exchange(m_commandOverridesToken, 0));
            }

            m_refreshMenuBar = nullptr;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to shut down the commands.")
    }

    _Use_decl_annotations_
    commands::CommandAction EditorWindow::CommandActionFor(std::wstring const& id)
    {
        // The registry lives in this window and goes with it, so these never outlive it.
        commands::CommandAction action{};
        action.WhyNot = [this, id]() { return CommandWhyNot(id); };

        if (TagForArrangeCommand(id) != nullptr)
        {
            action.Run = [this, tag = std::wstring{ TagForArrangeCommand(id) }]() { ArrangeSelection(tag); };
            return action;
        }

        for (auto const& section : SettingsSections)
        {
            if (id == section.CommandId)
            {
                action.Run = [this, pane = std::wstring{ section.Pane }]() { OpenLayoutSettingsAt(pane); };
                return action;
            }
        }

        if (id == L"file.save")
        {
            action.Run = [this]()
                {
                    if (m_saveTimer != nullptr)
                    {
                        m_saveTimer.Stop();
                    }

                    SaveNow();
                };
        }
        else if (id == L"file.saveAndRun") { action.Run = [this]() { SaveAndRun(); }; }
        else if (id == L"file.syncToDevice") { action.Run = [this]() { SyncToDeviceAsync(); }; }
        else if (id == L"file.renameLayout") { action.Run = [this]() { ShowRenameDialog(); }; }
        else if (id == L"file.closeWindow")
        {
            // Queued, so the window isn't closed from inside its own key or menu handler.
            action.Run = [this]()
                {
                    if (m_dispatcher != nullptr)
                    {
                        m_dispatcher.TryEnqueue([weak = get_weak()]()
                            {
                                if (auto strong = weak.get(); strong != nullptr && !strong->m_closing)
                                {
                                    strong->CloseEditor();
                                }
                            });
                    }
                };
        }
        else if (id == L"edit.undo") { action.Run = [this]() { Undo(); }; }
        else if (id == L"edit.redo") { action.Run = [this]() { Redo(); }; }
        else if (id == L"edit.cut") { action.Run = [this]() { CopySelectionToClipboardAsync(true); }; }
        else if (id == L"edit.copy") { action.Run = [this]() { CopySelectionToClipboardAsync(false); }; }
        else if (id == L"edit.paste") { action.Run = [this]() { PasteFromClipboardAsync(false); }; }
        else if (id == L"edit.duplicate") { action.Run = [this]() { OnDuplicateSelectionClick(nullptr, nullptr); }; }
        else if (id == L"edit.delete") { action.Run = [this]() { OnDeleteSelectionClick(nullptr, nullptr); }; }
        else if (id == L"edit.rename") { action.Run = [this]() { BeginRename(); }; }
        else if (id == L"edit.selectAll") { action.Run = [this]() { SelectEverything(); }; }
        else if (id == L"settings.open")
        {
            // Queued, so the Settings window doesn't open from inside this window's key handler.
            action.Run = [this]()
                {
                    if (m_dispatcher != nullptr)
                    {
                        m_dispatcher.TryEnqueue([weak = get_weak()]()
                            {
                                if (auto strong = weak.get(); strong != nullptr && !strong->m_closing)
                                {
                                    App::OpenSettingsWindow(strong->m_chrome.WindowHandle());
                                }
                            });
                    }
                };
        }
        else if (id == L"arrange.group") { action.Run = [this]() { ApplyGrouping(true); }; }
        else if (id == L"arrange.ungroup") { action.Run = [this]() { ApplyGrouping(false); }; }
        else if (id == L"arrange.lock") { action.Run = [this]() { ToggleLock(); }; }
        else if (id == L"arrange.repeat") { action.Run = [this]() { ShowRepeatDialog(); }; }
        else if (id == L"arrange.snap") { action.Run = [this]() { ToggleSnap(); }; }
        else if (id == L"layout.addPage") { action.Run = [this]() { OnAddPageClick(nullptr, nullptr); }; }
        else if (id == L"layout.pageSize") { action.Run = [this]() { ShowPageSizeDialog(); }; }
        else if (id == L"layout.background") { action.Run = [this]() { ShowBackgroundDialog(); }; }
        else if (id == L"layout.tabOrder") { action.Run = [this]() { SetKeyboardOrderMode(true); }; }
        else if (id == L"view.zoomIn") { action.Run = [this]() { StepZoom(1.25); }; }
        else if (id == L"view.zoomOut") { action.Run = [this]() { StepZoom(0.8); }; }
        else if (id == L"view.zoomToFit") { action.Run = [this]() { ZoomToFit(); }; }
        else if (id == L"tools.try") { action.Run = [this]() { SetTryMode(!m_tryMode); }; }
        else if (id == L"script.run") { action.Run = [this]() { OpenScriptPane(); }; }
        else if (id == L"script.stop") { action.Run = [this]() { StopScript(); }; }
        else if (id == L"app.commandPalette") { action.Run = [this]() { ShowCommandPalette(); }; }
        else if (id == L"window.library") { action.Run = [this]() { GoToLibrary(); }; }
        else if (id == L"view.add") { action.Run = [this]() { TogglePane(::midiglass::AddPaneId); }; }
        else if (id == L"view.outline") { action.Run = [this]() { TogglePane(::midiglass::OutlinePaneId); }; }
        else if (id == L"view.inspector") { action.Run = [this]() { TogglePane(::midiglass::InspectorPaneId); }; }
        else if (id == L"view.monitor") { action.Run = [this]() { TogglePane(::midiglass::MonitorPaneId); }; }
        else if (id == L"window.resetPanes") { action.Run = [this]() { ResetLayout(); }; }
        else if (id == L"app.onlineHelp") { action.Run = [this]() { OpenOnlineHelpAsync(); }; }
        else if (id == L"app.about") { action.Run = [this]() { ShowAboutAsync(); }; }

        return action;
    }

    _Use_decl_annotations_
    std::wstring EditorWindow::CommandWhyNot(std::wstring const& id) noexcept
    {
        try
        {
            if (m_closing || !m_loaded)
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNotReady") };
            }

            // These work whatever the editor is doing.
            if (IsOneOf(id, { L"app.commandPalette", L"app.onlineHelp", L"app.about", L"window.library", L"settings.open",
                              L"file.closeWindow", L"file.save", L"file.saveAndRun", L"tools.try",
                              L"view.zoomIn", L"view.zoomOut", L"view.zoomToFit" }))
            {
                return {};
            }

            if (id == L"script.stop")
            {
                return m_scriptRun != nullptr
                    ? std::wstring{}
                    : std::wstring{ resources::GetString(L"ScriptNotRunning") };
            }

            // A script stops before it's run again, and the pane only opens once it's docked.
            if (id == L"script.run")
            {
                return m_dockManager != nullptr
                    ? std::wstring{}
                    : std::wstring{ resources::GetString(L"CommandWhyNotNotReady") };
            }

            // The panes open, close and move whatever the editor is doing, once they're docked.
            if (IsOneOf(id, { L"view.add", L"view.outline", L"view.inspector", L"view.monitor", L"window.resetPanes" }))
            {
                return m_dockManager != nullptr
                    ? std::wstring{}
                    : std::wstring{ resources::GetString(L"CommandWhyNotNotReady") };
            }

            // Try mode plays the layout, so nothing in it can be changed until it's turned off.
            if (m_tryMode)
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotTryMode") };
            }

            if (m_keyboardOrderMode)
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotKeyboardOrder") };
            }

            auto const selected = m_editor.Selection().size();
            auto const nothingSelected = std::wstring{ resources::GetString(L"CommandWhyNotNothingSelected") };

            if (id == L"edit.undo" && !m_editor.CanUndo())
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNothingToUndo") };
            }

            if (id == L"edit.redo" && !m_editor.CanRedo())
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNothingToRedo") };
            }

            if (IsOneOf(id, { L"edit.cut", L"edit.copy", L"edit.duplicate", L"edit.delete", L"arrange.lock",
                              L"arrange.repeat", L"arrange.bringToFront", L"arrange.bringForward",
                              L"arrange.sendBackward", L"arrange.sendToBack" }) && selected == 0)
            {
                return nothingSelected;
            }

            if (id == L"edit.rename" && !CanRename())
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotRenameOne") };
            }

            if (IsOneOf(id, { L"arrange.alignLeft", L"arrange.alignCenter", L"arrange.alignRight",
                              L"arrange.alignTop", L"arrange.alignMiddle", L"arrange.alignBottom",
                              L"arrange.group" }) && m_editor.SelectionBlockCount() < 2)
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotSelectTwo") };
            }

            if ((id == L"arrange.distributeHorizontally" || id == L"arrange.distributeVertically") &&
                m_editor.SelectionBlockCount() < 3)
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotSelectThree") };
            }

            if (id == L"arrange.ungroup" && !m_editor.SelectionHasGroup())
            {
                return std::wstring{ resources::GetString(L"CommandWhyNotNoGroup") };
            }

            return {};
        }
        catch (...)
        {
            MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to tell whether a command can run.");
            return std::wstring{ resources::GetString(L"CommandWhyNotNotReady") };
        }
    }

    _Use_decl_annotations_
    bool EditorWindow::CommandChecked(std::wstring const& id) noexcept
    {
        try
        {
            if (id == L"tools.try")
            {
                return m_tryMode;
            }

            if (id == L"view.add") { return IsDockedPaneOpen(::midiglass::AddPaneId); }
            if (id == L"view.outline") { return IsDockedPaneOpen(::midiglass::OutlinePaneId); }
            if (id == L"view.inspector") { return IsDockedPaneOpen(::midiglass::InspectorPaneId); }
            if (id == L"view.monitor") { return IsDockedPaneOpen(::midiglass::MonitorPaneId); }

            if (id == L"arrange.lock")
            {
                return !m_editor.Selection().empty() && m_editor.SelectionIsLocked();
            }

            if (id == L"arrange.snap" && m_loaded)
            {
                auto const checked = SnapToggle().IsChecked();
                return checked != nullptr && checked.Value();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to tell whether a command is on.")

        return false;
    }

    _Use_decl_annotations_
    bool EditorWindow::RunCommand(std::wstring const& id, commandkit::Source source) noexcept
    {
        try
        {
            commandkit::RunOptions options{};
            options.source = source;

            auto const run = m_commands.Start(id, std::move(options));

            return run != nullptr && run->State() != commandkit::RunState::Failed;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to run a command.")

        return false;
    }

    _Use_decl_annotations_
    winrt::hstring EditorWindow::ShortcutText(std::wstring const& id) noexcept
    {
        try
        {
            std::wstring text{};

            for (auto const& shortcut : m_commands.Effective(id))
            {
                auto const one = commandkit::DisplayText(shortcut);

                if (one.empty())
                {
                    continue;
                }

                text = text.empty() ? one : std::wstring{ resources::FormatString(L"ShortcutAlternatives", text, one) };
            }

            return winrt::hstring{ text };
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a command's keys.")

        return {};
    }

    void EditorWindow::RefreshCommandText() noexcept
    {
        try
        {
            // A button names its command, with the keys, so the keys are found by hovering.
            auto const setTip = [this](xaml::DependencyObject const& target, std::wstring const& id)
                {
                    auto const* spec = commands::FindCommandSpec(id);

                    if (spec == nullptr || target == nullptr)
                    {
                        return;
                    }

                    auto const name = std::wstring{ resources::GetString(spec->NameKey) };
                    auto const keys = std::wstring{ ShortcutText(id) };

                    controls::ToolTipService::SetToolTip(target, winrt::box_value(keys.empty()
                        ? winrt::hstring{ name }
                        : resources::FormatString(L"CommandTipFormat", name, keys)));
                };

            setTip(UndoButton(), L"edit.undo");
            setTip(RedoButton(), L"edit.redo");

            if (m_refreshMenuBar)
            {
                m_refreshMenuBar();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the commands' keys.")
    }

    _Use_decl_annotations_
    void EditorWindow::OpenLayoutSettingsAt(std::wstring const& pane)
    {
        m_settingsPane = pane;
        ShowLayoutSettings(true);
    }

    _Use_decl_annotations_
    std::wstring EditorWindow::ArrangeCommandFor(std::wstring const& tag) const
    {
        for (auto const& entry : ArrangeTags)
        {
            if (tag == entry.Tag)
            {
                return entry.CommandId;
            }
        }

        return {};
    }

    void EditorWindow::ToggleLock()
    {
        try
        {
            // Unlock only once everything picked is locked, so a mixed selection locks the rest.
            if (!m_tryMode && m_editor.SetSelectionLocked(!m_editor.SelectionIsLocked()))
            {
                UpdateOverlay();
                RebuildOutline();
                RefreshInspector();
                UpdateStatusBar();
                MarkChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to lock or unlock the selection.")
    }

    void EditorWindow::ToggleSnap()
    {
        // The toggle button holds the setting; changing it runs OnSnapToggled.
        auto const checked = SnapToggle().IsChecked();
        SnapToggle().IsChecked(!(checked != nullptr && checked.Value()));
    }

    void EditorWindow::SelectEverything()
    {
        m_editor.SelectAll();
        UpdateOverlay();
        RefreshInspector();
        UpdateStatusBar();
    }

    void EditorWindow::ZoomToFit()
    {
        m_zoomIsFit = true;

        ApplyCanvasScale();
        RebuildGrid();
    }

    winrt::fire_and_forget EditorWindow::OpenOnlineHelpAsync()
    {
        auto strong = get_strong();

        try
        {
            co_await winrt::Windows::System::Launcher::LaunchUriAsync(foundation::Uri{ OnlineHelpUri });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the online help.")
    }
}
