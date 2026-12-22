// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "SequencerLayout.h"
#include "SequencerShortcuts.h"
#include "StringResources.h"
#include "DockManager.h"
#include "LayoutStore.h"
#include "SettingsView.h"
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>

namespace winrt::midisequencer::implementation
{
    seq::CommandResult MainWindow::StartShellDocking() noexcept
    {
        try
        {
            auto const owner = get_strong();
            THROW_HR_IF(E_ILLEGAL_METHOD_CALL, m_shellStarted);
            auto initial = PrepareShellDocking(ShellContentHost());
            AppTitleBar().Visibility(xaml::Visibility::Collapsed);
            std::vector<std::wstring> warnings{};
            auto result = RunShellLayoutTransition(initial, warnings, docking::DockTransitionKind::Start);
            if (!result.IsDone()) { return result; }
            RetireLegacyAccelerators();
            RefreshTransportShortcutTips();
            UpdateSpeedDisplay();
            m_shellStarted = true;
            UpdateTitle();
            return seq::CommandDone();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return seq::CommandResult{ .Status = seq::CommandStatus::Failed };
        }
    }

    // The toolbar and arrangement panels start in RootGrid, and the shell moves them into panes in
    // the same Loaded handler that fills them. A Win2D canvas added to a panel in the window and moved
    // out again before its own Loaded is raised gets an Unloaded with no Loaded to match. From then on
    // it ignores Invalidate, so the toolbar plates and the arrangement stop redrawing. Taking the panels
    // out first means their canvases enter a window once, in their pane.
    void MainWindow::TakeShellFixedPanesOutOfRootGrid()
    {
        auto const children = RootGrid().Children();
        for (xaml::UIElement const panel : { TransportBar().as<xaml::UIElement>(), ArrangeGrid().as<xaml::UIElement>() })
        {
            uint32_t index{};
            if (children.IndexOf(panel, index)) { children.RemoveAt(index); }
        }
    }

    _Use_decl_annotations_
    docking::Layout MainWindow::PrepareShellDocking(controls::Panel const& contentHost)
    {
        auto const owner = get_strong();
        THROW_HR_IF(RO_E_CLOSED, m_closing || m_shellShutdownRequested);
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !contentHost || m_dockManager || m_shellLayoutStore ||
            !m_applicationCommands || !m_appearanceSettings || !m_nativeTextCommands);
        auto const root = RootGrid().XamlRoot();
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, !root || !RootGrid().IsLoaded());
        THROW_HR_IF(E_INVALIDARG, contentHost.XamlRoot() != root || contentHost == RootGrid());
        bool insideRoot{};
        for (auto current = media::VisualTreeHelper::GetParent(contentHost); current;
            current = media::VisualTreeHelper::GetParent(current))
        {
            if (current == RootGrid()) { insideRoot = true; break; }
        }
        THROW_HR_IF(E_INVALIDARG, !insideRoot);

        wil::unique_cotaskmem_string local{};
        THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local));
        std::wstring executable(32768, L'\0');
        auto const length = ::GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        THROW_LAST_ERROR_IF(length == 0);
        THROW_HR_IF(HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), length >= executable.size());
        executable.resize(length);
        auto const stock = std::filesystem::path{ executable }.parent_path() / L"Assets" / L"Layouts";
        auto const user = seq::ShortcutsFileIn(std::filesystem::path{ local.get() }).parent_path() / L"Layouts";
        auto store = std::make_shared<docking::LayoutStore>(stock, user);
        auto fallback = seq::MakeDefaultSequencerLayout(seq::AppSettings::Current().ShowMixer());
        fallback.SetPinned(fallback.MainWindow()->id, seq::AppSettings::Current().AlwaysOnTop());

        docking::ui::DockOptions options{};
        options.appName = ::midisequencer::resources::GetString(L"AppDisplayName");
        options.mainWindow = *this;
        options.mainContentHost = contentHost;
        // The library's 520x380 default leaves a floated clip editor no room for its note canvas.
        options.floatWidth = 800;
        options.floatHeight = 560;
        options.fillSingleFloatingTab = true;
        options.floatingWindowNames.push_back({ { L"pane.chords", L"pane.key" },
            std::wstring{ ::midisequencer::resources::GetString(L"KeyAndChordsWindowTitle") } });
        options.commands = &m_commandRegistry;
        options.defaultLayout = [fallback]() { return fallback; };
        options.attachHostAppearance = [weak = get_weak()](auto const& target)
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window);
            return window->AttachShellHostAppearance(target);
        };
        options.mainTitleContent = [weak = get_weak()]() -> xaml::UIElement
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
            return window->CreateShellTitleContent();
        };
        options.mainTitleTrailingContent = [weak = get_weak()]() -> xaml::UIElement
        {
            auto const window = weak.get();
            THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
            return window->CreateShellSettingsButton();
        };
        // The file and app name stand apart from the menus, on a plate the color of a selected tab.
        options.mainTitleNamePlate = true;
        options.floatingTitleContent = [weak = get_weak()](docking::DockWindow const& host) -> xaml::UIElement
        {
            auto const window = weak.get();
            if (!window || window->m_closing || !window->m_settingsWindow) { return nullptr; }
            return window->m_settingsWindow->TitleContentFor(host);
        };
        options.mainWindowMayClose = [weak = get_weak()]() noexcept
        {
            try
            {
                if (auto window = weak.get()) { return window->ReadyToClose(); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to check whether the main shell window may close.")
            return false;
        };
        options.reportError = [](std::wstring const& error) noexcept { MIDIAPP_LOG_WARNING(error.c_str()); };

        ConfigureShellTransitions(options);
        ConfigureShellAppearanceHistory(options);
        ConfigureShellInput(options);
        auto initial = PrepareShellLayout(options, std::move(store), fallback);
        auto const main = initial.MainWindow();
        THROW_HR_IF(E_UNEXPECTED, !main);
        initial.SetPinned(main->id, seq::AppSettings::Current().AlwaysOnTop());
        CreateShellDockManager(std::move(options));
        InitializeShellAppearance();
        RegisterShellFixedPanes();
        RegisterShellLayoutSlots(fallback);
        RegisterShellLayoutSlots(initial);
        InitializeShellEditorCallbacks();
        InitializeShellShortcuts();
        InitializeShellSettingsWindow();
        return initial;
    }

    docking::Placement MainWindow::FirstChordsPlacement() const noexcept
    {
        try
        {
            auto const canvas = m_pinnedLaneCanvas;
            if (!m_dockManager || !canvas || !canvas.IsLoaded() || !m_doc.Harmony || canvas.ActualWidth() < 1) { return {}; }
            auto const row = std::find_if(m_layout.Pinned.begin(), m_layout.Pinned.end(),
                [](auto const& item) { return item.Kind == seq::ArrangeRowKind::Harmony; });
            if (row == m_layout.Pinned.end()) { return {}; }

            auto const root = canvas.XamlRoot();
            if (!root) { return {}; }
            auto const hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(root.ContentIslandEnvironment().AppWindowId());
            POINT origin{};
            if (!hwnd || !::ClientToScreen(hwnd, &origin)) { return {}; }
            auto const scale = root.RasterizationScale();
            auto const target = ChordsPaneTarget();
            auto const chord = target.Shows == seq::ChordsShows::Chord ? &m_doc.Harmony->Chords[target.Index] : nullptr;
            auto const pixelsPerTick = m_barWidth / (seq::TicksPerQuarterNote * 4);
            auto const start = static_cast<double>(chord ? chord->Tick : ChordsPanePlace()) * pixelsPerTick - m_scrollX;
            auto const width = chord ? static_cast<double>(chord->Length) * pixelsPerTick : seq::AddChordBlock::Width;
            auto const left = std::clamp(start, 0.0, canvas.ActualWidth() - 1);
            auto const right = std::clamp(start + width, left + 1, canvas.ActualWidth());
            auto const point = canvas.TransformToVisual(nullptr).TransformPoint({ static_cast<float>(left), static_cast<float>(row->Top) });
            auto const pixels = [scale](double dips) { return static_cast<int32_t>(std::lround(dips * scale)); };
            docking::Rect const anchor{ origin.x + pixels(point.X), origin.y + pixels(point.Y), pixels(right - left), pixels(row->Height) };
            for (auto const& monitor : m_dockManager->Monitors())
            {
                if (monitor.work.Contains(anchor.x, anchor.y))
                {
                    return { seq::FirstChordsBounds(anchor, monitor.work, monitor.dpi), monitor.name, monitor.rect, monitor.dpi };
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to position the Chords window beside the row.")
        return {};
    }

    void MainWindow::RegisterShellFixedPanes()
    {
        auto const owner = get_strong();
        auto const manager = m_dockManager.get();
        THROW_HR_IF(RO_E_CLOSED, m_closing || !manager);
        auto const add = [&](std::wstring const& id, std::wstring const& title, bool canClose, bool bar)
        {
            docking::ui::PaneSpec pane{};
            pane.id = id;
            pane.title = title;
            pane.canClose = canClose;
            pane.bar = bar;
            pane.headerless = bar;
            pane.defaultPlace = seq::PlaceFixedSequencerPane;
            ConfigureShellPaneEscape(pane);
            pane.create = [weak = get_weak(), id]() -> xaml::UIElement
            {
                auto const window = weak.get();
                THROW_HR_IF(RO_E_CLOSED, !window || window->m_closing);
                return seq::HostPaneContent(window->CreateShellFixedPane(id), winrt::hstring{ id });
            };
            // The toolbar first floats in a long, narrow window that fits its controls on one row,
            // and Arrangement at its docked size, never smaller than the usual floating size.
            if (id == L"bar.toolbar")
            {
                pane.floatContentSize = [weak = get_weak()]() -> std::optional<foundation::Size>
                {
                    auto const window = weak.get();
                    if (!window || window->m_closing) { return std::nullopt; }
                    return window->ShellToolbarFloatSize();
                };
            }
            pane.floatAtDockedSize = id == L"pane.arrangement";
            // The Chords and Key windows first float big enough for the key view's wheel, nearby-key
            // pads, scales and Find key without scrolling, with a wheel large enough to read easily.
            if (id == L"pane.chords" || id == L"pane.key")
            {
                pane.floatWidth = seq::ChordsWindowWidth;
                pane.floatHeight = seq::ChordsWindowHeight;
                // Open uses a remembered location before calling this fallback. Don't move
                // the first tab's host when the partner joins it.
                pane.defaultPlace = [weak = get_weak()](docking::Layout& layout, docking::PaneId const& name)
                {
                    if (layout.Contains(L"pane.chords") || layout.Contains(L"pane.key"))
                    {
                        return seq::PlaceFixedSequencerPane(layout, name);
                    }
                    auto const window = weak.get();
                    if (!window || window->m_closing) { return false; }
                    auto const last = layout.lastFloating.find(name);
                    auto const placement = last != layout.lastFloating.end() ? last->second : window->FirstChordsPlacement();
                    return layout.AddFloatingWindow(docking::Layout::MakeGroup({ name }), placement) != docking::NoWindow;
                };
            }
            manager->RegisterPane(std::move(pane));
            THROW_HR_IF(RO_E_CLOSED, m_closing || manager != m_dockManager.get());
        };
        namespace res = ::midisequencer::resources;
        add(L"bar.toolbar", std::wstring{ res::GetString(L"ShellToolbarTitle") }, false, true);
        add(L"pane.arrangement", std::wstring{ res::GetString(L"ShellArrangementTitle") }, false, false);
        add(L"pane.mixer", std::wstring{ res::GetString(L"ShellMixerTitle") }, true, false);
        add(L"pane.eventList", std::wstring{ res::GetString(L"EventListTitle") }, true, false);
        add(L"pane.stage", std::wstring{ res::GetString(L"StageViewName") }, true, false);
        add(L"pane.script", std::wstring{ res::GetString(L"ScriptPaneTitle") }, true, false);
        add(L"pane.effects", std::wstring{ res::GetString(L"EffectsPaneTitle") }, true, false);
        add(L"pane.chords", std::wstring{ res::GetString(L"ChordsPaneTitle") }, true, false);
        add(L"pane.key", std::wstring{ res::GetString(L"KeyPaneTitle") }, true, false);
    }

    _Use_decl_annotations_
    xaml::UIElement MainWindow::CreateShellFixedPane(std::wstring const& id)
    {
        auto const owner = get_strong();
        THROW_HR_IF(RO_E_CLOSED, m_closing || !m_dockManager);
        if (id == L"pane.mixer") { return CreateMixerPane(); }
        if (id == L"pane.eventList")
        {
            auto const content = CreateEventListPane();
            m_shellEventListRoot = winrt::make_weak(content);
            return content;
        }
        if (id == L"pane.stage") { return CreateStagePane(); }
        if (id == L"pane.script") { return CreateScriptPane(); }
        if (id == L"pane.effects") { return CreateEffectsPane(); }
        if (id == L"pane.chords") { return CreateChordsPane(); }
        if (id == L"pane.key") { return CreateKeyPane(); }
        THROW_HR_IF(E_INVALIDARG, id != L"bar.toolbar" && id != L"pane.arrangement");
        auto const panel = id == L"bar.toolbar" ? TransportBar() : ArrangeGrid();
        uint32_t index{};
        if (RootGrid().Children().IndexOf(panel, index)) { RootGrid().Children().RemoveAt(index); }
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, panel.Parent() || media::VisualTreeHelper::GetParent(panel));
        controls::Grid::SetRow(panel, 0);
        controls::Grid::SetRowSpan(panel, 1);
        controls::Grid::SetColumn(panel, 0);
        controls::Grid::SetColumnSpan(panel, 1);
        panel.Visibility(xaml::Visibility::Visible);
        automation::AutomationProperties::SetAutomationId(panel, id);
        if (id == L"bar.toolbar") { return CreateShellToolbarHost(); }
        return panel;
    }
}
