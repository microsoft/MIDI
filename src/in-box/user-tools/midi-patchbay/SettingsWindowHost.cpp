// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Settings window. Its rows change AppSettings through settings.set and settings.reset, and
// each change goes to the library and the patch windows on a later turn, through App, so nothing
// restyles inside the control that made the change.

#include "pch.h"
#include "SettingsWindowHost.h"

#include "App.xaml.h"
#include "DialogColors.h"
#include "DockManager.h"
#include "HighResolutionValuePanel.h"
#include "HostAppearance.h"
#include "MiddleCPanel.h"
#include "AppSettings.h"
#include "PatchbayCommands.h"
#include "PatchbayDocking.h"
#include "PatchbaySettingsCatalog.h"
#include "SettingsView.h"
#include "ShortcutsView.h"
#include "SpinButtons.h"
#include "StringResources.h"
#include "resource.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;
namespace ids = ::midipatchbay::settingsids;

namespace midipatchbay
{
    namespace
    {
        // The same folder as the pane layouts, and the same file name Windows MIDI Sequencer uses.
        constexpr wchar_t ShortcutsFolder[] = L"Microsoft\\Windows MIDI Patchbay";
        constexpr wchar_t ShortcutsFileName[] = L"Keyboard shortcuts.json";

        constexpr wchar_t OnlineHelpUri[] = L"https://microsoft.github.io/MIDI/tools/midipatchbay/";

        // The windowing library's name for the Settings tree's pane.
        constexpr wchar_t TreePane[] = L"settings:tree";

        // Its layout's folder, under the patch windows' Layouts folder, so neither replaces the
        // other's last arrangement.
        constexpr wchar_t LayoutFolder[] = L"Microsoft\\Windows MIDI Patchbay\\Layouts\\Settings";

        // The window's size the first time it opens, in epx.
        constexpr double WindowWidth = 1000;
        constexpr double WindowHeight = 680;

        std::wstring Text(_In_ std::wstring const& key)
        {
            return std::wstring{ resources::GetString(key) };
        }

        // Runs work on a later turn of this thread's dispatcher.
        void Queue(_In_ std::function<void()> work) noexcept
        {
            try
            {
                auto const queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
                THROW_HR_IF_NULL(E_UNEXPECTED, queue);

                THROW_HR_IF(E_UNEXPECTED, !queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                    [work = std::move(work)]() noexcept
                    {
                        try
                        {
                            work();
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to finish a queued Settings change.")
                    }));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to queue a Settings change.")
        }

        // One window's backdrop, and what keeps it current.
        struct WindowAppearance
        {
            midiapp::WindowChrome Chrome{};
            xaml::Controls::Grid Root{ nullptr };
            xaml::Controls::Grid Backdrop{ nullptr };
            xaml::Controls::Grid Layers{ nullptr };
            xaml::FrameworkElement::ActualThemeChanged_revoker ThemeChanged{};
            bool Attached{ true };

            void Refresh()
            {
                if (!Attached)
                {
                    return;
                }

                Chrome.ApplyTheme();
                Chrome.ApplyBackdrop();
                midiapp::ColorDialogs(Root);
            }

            void Detach() noexcept
            {
                if (!std::exchange(Attached, false))
                {
                    return;
                }

                ThemeChanged.revoke();
                Chrome.Shutdown();

                try
                {
                    uint32_t index{};

                    if (Layers != nullptr && Backdrop != nullptr && Backdrop.Children().IndexOf(Layers, index))
                    {
                        Backdrop.Children().RemoveAt(index);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to take the backdrop off a Settings window.")
            }
        };

        // The high-resolution values and middle C tabs: the same panels every tool shows.
        class PanelTab : public settingskit::ui::CustomTab
        {
        public:
            PanelTab(_In_ settingskit::ui::SettingsPage& page, _In_ bool middleC) noexcept :
                m_page(page), m_middleC(middleC)
            {
            }

            void Build() override
            {
                auto const getString = [](std::wstring_view key) { return resources::GetString(key); };

                // The patch windows name notes and show values in their step summaries.
                auto const redraw = []() noexcept
                    {
                        Queue([]() { winrt::midipatchbay::implementation::App::ApplyAppearanceToEditors(); });
                    };

                auto const panel = m_middleC
                    ? midiapp::MakeMiddleCPanel(getString, redraw)
                    : midiapp::MakeHighResolutionValuePanel(getString, redraw);

                if (panel != nullptr)
                {
                    m_page.Body().Children().Append(panel);
                }
            }

            bool ShowsResetTab() const override { return false; }

        private:
            settingskit::ui::SettingsPage& m_page;
            bool const m_middleC;
        };

        bool IsAppearanceSetting(_In_ std::wstring const& id) noexcept
        {
            return id == ids::Theme || id == ids::Backdrop || id == ids::UseCustomColor ||
                id == ids::WindowColor || id == ids::AlwaysOnTop;
        }
    }

    std::filesystem::path ShortcutsFile()
    {
        wil::unique_cotaskmem_string local{};
        THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local));

        return std::filesystem::path{ local.get() } / ShortcutsFolder / ShortcutsFileName;
    }

    SettingsWindowHost::SettingsWindowHost() :
        m_store(m_catalog)
    {
    }

    SettingsWindowHost::~SettingsWindowHost()
    {
        Shutdown();
    }

    void SettingsWindowHost::Shutdown() noexcept
    {
        if (std::exchange(m_shutDown, true))
        {
            return;
        }

        m_closing = true;

        try
        {
            if (m_storeListener != 0)
            {
                m_store.RemoveListener(std::exchange(m_storeListener, 0));
            }

            // What the window shows goes before the window, and the window before its dock.
            m_settings.reset();
            m_shortcutViews.clear();
            m_appearanceRefreshers.clear();
            m_hostRoots.clear();
            m_dock.reset();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to put away the Settings window.")
    }

    _Use_decl_annotations_
    void SettingsWindowHost::Start(HWND anchor)
    {
        THROW_HR_IF(E_ILLEGAL_METHOD_CALL, m_dock != nullptr || m_shutDown);

        auto const text = [](std::wstring const& key) { return Text(key); };

        patchbay::settings::AddPatchbaySettings(m_catalog, text);
        BindSettings();
        RegisterCommands();

        std::weak_ptr<SettingsWindowHost> const weak = weak_from_this();

        docking::ui::DockOptions options{};
        options.appName = Text(L"SettingsWindowTitle");
        options.commands = &m_registry;
        options.offerAcrylic = true;

        options.attachHostAppearance = [weak](docking::ui::HostAppearanceTarget const& target)
            {
                auto const self = weak.lock();
                THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_shutDown);
                return self->AttachAppearance(target);
            };

        // The search box goes in the title bar of whichever window holds the tree.
        options.mainTitleContent = [weak]() -> xaml::UIElement
            {
                auto const self = weak.lock();

                if (self == nullptr || self->m_settings == nullptr || self->m_dock == nullptr)
                {
                    return nullptr;
                }

                auto const* main = self->m_dock->Current().MainWindow();
                return main != nullptr ? self->m_settings->TitleContentFor(*main) : nullptr;
            };

        options.floatingTitleContent = [weak](docking::DockWindow const& window) -> xaml::UIElement
            {
                auto const self = weak.lock();
                return self != nullptr && self->m_settings != nullptr ? self->m_settings->TitleContentFor(window) : nullptr;
            };

        options.defaultLayout = []()
            {
                docking::Layout layout{};
                layout.SetMainRoot(docking::Layout::MakeGroup({ TreePane }));
                return layout;
            };

        options.mainWindowClosing = [weak]() noexcept
            {
                if (auto const self = weak.lock())
                {
                    self->OnMainWindowClosing();
                }
            };

        options.routeShortcut = [weak](docking::ShortcutKeyEvent const& event) noexcept
            {
                auto const self = weak.lock();
                return self != nullptr ? self->RouteKey(event) : docking::ShortcutRoute::FocusedControl;
            };

        options.reportError = [](std::wstring const& error) noexcept
            {
                MIDIAPP_LOG_WARNING(error.c_str());
            };

        // The title bar's pin is the Always on top setting, as it is in a patch window. Written
        // after the library has finished the change, since this window follows the setting too.
        options.layoutChanged = [weak]() noexcept
            {
                try
                {
                    auto const self = weak.lock();

                    if (self != nullptr && !self->m_closing)
                    {
                        self->QueueLayoutSave();
                    }

                    auto const dock = self == nullptr || self->m_closing ? nullptr : self->m_dock;
                    auto const* main = dock == nullptr ? nullptr : dock->Current().MainWindow();

                    if (main == nullptr || main->pinned == AppSettings::Current().AlwaysOnTop())
                    {
                        return;
                    }

                    if (auto const queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread())
                    {
                        queue.TryEnqueue([weak, pinned = main->pinned]() noexcept
                            {
                                try
                                {
                                    auto const self = weak.lock();
                                    auto const dock = self == nullptr || self->m_closing ? nullptr : self->m_dock;
                                    auto const* now = dock == nullptr ? nullptr : dock->Current().MainWindow();

                                    if (now != nullptr && now->pinned == pinned)
                                    {
                                        winrt::midipatchbay::implementation::App::AlwaysOnTopFromPin(pinned);
                                    }
                                }
                                MIDIAPP_CATCH_AND_LOG(L"Unable to keep the windows on top.")
                            });
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to follow the Settings window's pin.")
            };

        m_dock = std::make_shared<docking::ui::DockManager>(std::move(options));

        // After the dock's own commands are in, though overrides for commands that aren't yet are
        // kept for when they are.
        if (auto const file = ShortcutsFile(); std::filesystem::exists(file))
        {
            std::wstring error{};

            if (!m_registry.LoadOverridesFile(file, &error))
            {
                MIDIAPP_LOG_INFO_WITH_DETAIL(L"Unable to read the keyboard shortcuts file.", error.c_str());
            }
        }

        settingskit::ui::SettingsHost host{};
        host.dock = m_dock.get();
        host.catalog = &m_catalog;
        host.store = &m_store;
        host.commands = &m_registry;
        host.title = Text(L"SettingsWindowName");
        host.width = WindowWidth;
        host.height = WindowHeight;
        host.firstArea = ids::GeneralArea;
        host.configureNumberBox = [](controls::NumberBox const& box) { midiapp::UseTouchSpinButtons(box); };

        host.later = [weak](std::function<void()> work) noexcept
            {
                Queue([weak, work = std::move(work)]()
                    {
                        if (auto const self = weak.lock(); self != nullptr && !self->m_shutDown && self->m_settings != nullptr)
                        {
                            work();
                        }
                    });
            };

        host.makePane = [weak](settingskit::Tab const& tab) -> xaml::UIElement
            {
                auto const self = weak.lock();
                THROW_HR_IF(RO_E_CLOSED, self == nullptr || self->m_shutDown);
                return tab.id == ids::ShortcutsTab ? self->MakeShortcutsPane() : nullptr;
            };

        host.makeCustomTab = [](settingskit::ui::SettingsPage& page) -> std::shared_ptr<settingskit::ui::CustomTab>
            {
                auto const& custom = page.GetTab().custom;

                if (custom == ids::ValuesPage)
                {
                    return std::make_shared<PanelTab>(page, false);
                }

                if (custom == ids::MiddleCPage)
                {
                    return std::make_shared<PanelTab>(page, true);
                }

                if (custom == ids::McpPage)
                {
                    return winrt::midipatchbay::implementation::App::MakeMcpSettingsTab(page);
                }

                return nullptr;
            };

        m_settings = std::make_shared<settingskit::ui::SettingsWindow>(std::move(host));

        m_storeListener = m_store.AddListener([weak](std::wstring const& id) noexcept
            {
                if (auto const self = weak.lock())
                {
                    self->OnSettingChanged(id);
                }
            });

        m_settings->RegisterPanes();

        docking::Layout layout{};
        layout.SetMainRoot(docking::Layout::MakeGroup({ TreePane }));
        std::optional<docking::Layout> saved{};

        try
        {
            wil::unique_cotaskmem_string local{};
            THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local));

            // No stock layouts: the folder beside the app is never there.
            auto store = std::make_unique<docking::LayoutStore>(std::filesystem::path{}, std::filesystem::path{ local.get() } / LayoutFolder);
            auto const last = store->ReadLast();

            if (last.status == docking::LastLayoutStatus::Loaded && last.layout.has_value() &&
                last.layout->MainWindow() != nullptr && !last.layout->MainWindow()->placement.bounds.Empty())
            {
                // The library fits it to the displays there are now.
                saved = *last.layout;

                if (auto* const main = saved->MainWindow())
                {
                    saved->SetPinned(main->id, patchbay::AppSettings::Current().AlwaysOnTop());
                }
            }
            else if (last.status != docking::LastLayoutStatus::Missing && last.status != docking::LastLayoutStatus::Loaded)
            {
                // A file this version can't read is left alone, for the version that wrote it.
                MIDIAPP_LOG_WARNING(std::format(L"Unable to use the Settings window's saved layout ({}): {}. It won't be saved over this time.",
                    static_cast<int>(last.status), last.error).c_str());
            }

            m_saveLayout = last.status == docking::LastLayoutStatus::Missing || last.status == docking::LastLayoutStatus::Loaded;
            m_layoutStore = std::move(store);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the Settings window's saved layout.")

        // Made even when the saved place is used, in case that can't be shown.
        if (auto* const main = layout.MainWindow())
        {
            // Centered over the window it was opened from, in that window's monitor's work area.
            HWND const over = (anchor != nullptr && ::IsWindow(anchor)) ? anchor : nullptr;
            auto const monitor = over != nullptr
                ? ::MonitorFromWindow(over, MONITOR_DEFAULTTONEAREST)
                : ::MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);

            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);

            if (::GetMonitorInfoW(monitor, &info))
            {
                auto const dpi = over != nullptr ? ::GetDpiForWindow(over) : ::GetDpiForSystem();
                auto const width = ::MulDiv(static_cast<int>(WindowWidth), static_cast<int>(dpi), 96);
                auto const height = ::MulDiv(static_cast<int>(WindowHeight), static_cast<int>(dpi), 96);

                RECT around = info.rcWork;

                if (over != nullptr && !::IsIconic(over))
                {
                    RECT rect{};

                    if (::GetWindowRect(over, &rect))
                    {
                        around = rect;
                    }
                }

                auto const& work = info.rcWork;

                docking::Placement placement{};
                placement.dpi = dpi;
                placement.monitor = info.szDevice;
                placement.monitorRect = { info.rcMonitor.left, info.rcMonitor.top,
                    info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top };
                placement.bounds = { (around.left + around.right - width) / 2, (around.top + around.bottom - height) / 2, width, height };
                placement.bounds.x = std::clamp(placement.bounds.x, static_cast<int32_t>(work.left),
                    std::max(static_cast<int32_t>(work.left), static_cast<int32_t>(work.right) - width));
                placement.bounds.y = std::clamp(placement.bounds.y, static_cast<int32_t>(work.top),
                    std::max(static_cast<int32_t>(work.top), static_cast<int32_t>(work.bottom) - height));

                layout.SetPlacement(main->id, placement);
            }

            layout.SetPinned(main->id, patchbay::AppSettings::Current().AlwaysOnTop());
        }

        if (saved.has_value())
        {
            try
            {
                m_dock->Start(std::move(*saved));
            }
            catch (...)
            {
                MIDIAPP_LOG_GENERAL_EXCEPTION(L"Unable to show the Settings window's saved layout. Centering it instead.");
                m_dock->Start(std::move(layout));
            }
        }
        else
        {
            m_dock->Start(std::move(layout));
        }

        m_settings->Open({}, {}, {});
    }

    void SettingsWindowHost::BindSettings()
    {
        auto const bindSwitch = [this](wchar_t const* id, std::function<bool()> get, std::function<void(bool)> set)
            {
                m_store.Bind(id, settingskit::Binding{
                    [get = std::move(get)]() { return commandkit::Value(get()); },
                    [set = std::move(set)](commandkit::Value const& value) { set(value.AsBool()); } });
            };

        bindSwitch(ids::StartWithWindows,
            []() { return AppSettings::StartsWithWindows(); },
            // A refusal (a policy, say) leaves the old value, and settings.set says so.
            [](bool value) { (void)AppSettings::TrySetStartsWithWindows(value); });

        bindSwitch(ids::StartMinimized,
            []() { return AppSettings::Current().StartMinimized(); },
            [](bool value) { AppSettings::Current().StartMinimized(value); });

        bindSwitch(ids::ActivateSavedPatches,
            []() { return AppSettings::Current().ActivateSavedPatchesAtStartup(); },
            [](bool value) { AppSettings::Current().ActivateSavedPatchesAtStartup(value); });

        bindSwitch(ids::MinimizeToNotificationArea,
            []() { return AppSettings::Current().MinimizeToNotificationArea(); },
            [](bool value) { AppSettings::Current().MinimizeToNotificationArea(value); });

        bindSwitch(ids::WarnAboutLoops,
            []() { return AppSettings::Current().WarnAboutLoops(); },
            [](bool value) { AppSettings::Current().WarnAboutLoops(value); });

        bindSwitch(ids::ConfirmCanvasRemove,
            []() { return AppSettings::Current().ConfirmCanvasRemove(); },
            [](bool value) { AppSettings::Current().ConfirmCanvasRemove(value); });

        bindSwitch(ids::ShowAllFonts,
            []() { return AppSettings::Current().ShowAllFonts(); },
            [](bool value) { AppSettings::Current().ShowAllFonts(value); });

        bindSwitch(ids::ShowAssistant,
            []() { return AppSettings::Current().ShowAssistant(); },
            [](bool value) { AppSettings::Current().ShowAssistant(value); });

        m_store.Bind(ids::StepsView, settingskit::Binding{
            []() { return commandkit::Value(std::wstring{ settings::StepsViewWord(static_cast<int32_t>(AppSettings::Current().StepsPaneView())) }); },
            [](commandkit::Value const& value)
            {
                if (auto const view = settings::StepsViewFromWord(value.AsText()))
                {
                    AppSettings::Current().StepsPaneView(static_cast<StepsView>(*view));
                }
            } });

        m_store.Bind(ids::Theme, settingskit::Binding{
            []() { return commandkit::Value(std::wstring{ settings::ThemeWord(static_cast<int32_t>(AppSettings::Current().Theme())) }); },
            [](commandkit::Value const& value)
            {
                if (auto const theme = settings::ThemeFromWord(value.AsText()))
                {
                    AppSettings::Current().Theme(static_cast<midiapp::AppTheme>(*theme));
                }
            } });

        m_store.Bind(ids::Backdrop, settingskit::Binding{
            []() { return commandkit::Value(std::wstring{ settings::BackdropWord(static_cast<int32_t>(AppSettings::Current().Backdrop())) }); },
            [](commandkit::Value const& value)
            {
                if (auto const backdrop = settings::BackdropFromWord(value.AsText()))
                {
                    AppSettings::Current().Backdrop(static_cast<midiapp::WindowBackdrop>(*backdrop));
                }
            } });

        bindSwitch(ids::UseCustomColor,
            []() { return AppSettings::Current().UseCustomBackgroundColor(); },
            [](bool value) { AppSettings::Current().UseCustomBackgroundColor(value); });

        m_store.Bind(ids::WindowColor, settingskit::Binding{
            []() { return commandkit::Value(settings::ColorText(AppSettings::Current().BackgroundColorArgb())); },
            [](commandkit::Value const& value)
            {
                if (auto const argb = settings::ColorFromText(value.AsText()))
                {
                    AppSettings::Current().BackgroundColorArgb(*argb);
                }
            } });

        bindSwitch(ids::AlwaysOnTop,
            []() { return AppSettings::Current().AlwaysOnTop(); },
            [](bool value) { AppSettings::Current().AlwaysOnTop(value); });

        // Each check reads these again, so a change applies to the next step a script or MCP
        // client asks for.
        for (auto const who : { automation::Requester::Script, automation::Requester::Mcp })
        {
            for (auto const command : automation::PermissionCommands())
            {
                std::wstring id{ command };
                m_store.Bind(automation::PermissionSettingId(who, id), settingskit::Binding{
                    [who, id]() { return commandkit::Value(AppSettings::Current().CommandPermitted(who, id)); },
                    [who, id](commandkit::Value const& value)
                    {
                        try
                        {
                            AppSettings::Current().CommandPermitted(who, id, value.AsBool());
                        }
                        CATCH_LOG()
                    } });
            }
        }
    }

    void SettingsWindowHost::RegisterCommands()
    {
        auto const text = [](std::wstring const& key) { return Text(key); };
        std::weak_ptr<SettingsWindowHost> const weak = weak_from_this();

        // Every command is here so its keys can be changed, but most only run in a patch window.
        auto const failed = commands::RegisterCommands(m_registry, text,
            [weak](commands::CommandSpec const& spec)
            {
                commands::CommandAction action{};
                std::wstring_view const id{ spec.Id };

                if (id == L"settings.open")
                {
                    action.Run = [weak]()
                        {
                            if (auto const self = weak.lock())
                            {
                                self->BringForward();
                            }
                        };
                }
                else if (id == L"window.library")
                {
                    action.Run = []() { winrt::midipatchbay::implementation::App::ActivateLibraryWindow(); };
                }
                else if (id == L"file.closeWindow")
                {
                    action.Run = [weak]()
                        {
                            if (auto const self = weak.lock())
                            {
                                self->Close();
                            }
                        };
                }
                else if (id == L"app.onlineHelp")
                {
                    action.Run = []()
                        {
                            Queue([]()
                                {
                                    (void)winrt::Windows::System::Launcher::LaunchUriAsync(foundation::Uri{ OnlineHelpUri });
                                });
                        };
                }
                else
                {
                    action.WhyNot = []() { return Text(L"CommandWhyNotPatchWindowOnly"); };
                }

                return action;
            });

        for (auto const& id : failed)
        {
            MIDIAPP_LOG_INFO_WITH_DETAIL(L"A command could not be registered in Settings.", id.c_str());
        }

        for (auto const& id : settings::RegisterSettingsCommands(m_registry, m_catalog, m_store, text))
        {
            MIDIAPP_LOG_INFO_WITH_DETAIL(L"A Settings command could not be registered.", id.c_str());
        }
    }

    _Use_decl_annotations_
    std::function<void()> SettingsWindowHost::AttachAppearance(docking::ui::HostAppearanceTarget const& target)
    {
        THROW_HR_IF(RO_E_CLOSED, m_shutDown);
        THROW_HR_IF(E_INVALIDARG, target.window == nullptr || target.root == nullptr || target.backdropLayer == nullptr);

        auto const id = target.id;
        auto const root = winrt::make_weak(target.root);

        // So a key pressed in this window can be checked against what has focus there.
        m_hostRoots.insert_or_assign(id, root);

        auto forget = wil::scope_exit([&]() noexcept { m_hostRoots.erase(id); });

        auto appearance = std::make_shared<WindowAppearance>();
        appearance->Root = target.root;
        appearance->Backdrop = target.backdropLayer;
        appearance->Layers = controls::Grid{};
        appearance->Layers.IsHitTestVisible(false);
        xaml::Automation::AutomationProperties::SetAccessibilityView(appearance->Layers, xaml::Automation::Peers::AccessibilityView::Raw);

        auto undo = wil::scope_exit([&]() noexcept { appearance->Detach(); });

        appearance->Backdrop.Children().Append(appearance->Layers);

        // The page background of the window's own theme: the fill a solid backdrop shows.
        auto const fill = xaml::Markup::XamlReader::Load(
            L"<Border xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' "
            L"Background='{ThemeResource ApplicationPageBackgroundThemeBrush}'/>").as<controls::Border>();
        controls::Border tint{};
        appearance->Layers.Children().Append(fill);
        appearance->Layers.Children().Append(tint);

        midiapp::WindowChromeElements elements{};
        elements.Window = target.window;
        elements.Root = target.root;
        elements.Fill = fill;
        elements.Tint = tint;

        winrt::check_hresult(appearance->Chrome.InitializeAppearance(elements, AppSettings::Current()));
        midiapp::ColorDialogs(target.root);

        if (target.isMain)
        {
            appearance->Chrome.SetWindowIconFromResource(IDI_APPICON);
        }

        // Raised by the root, so the restyle runs on its own turn rather than inside a control's
        // event.
        appearance->ThemeChanged = target.root.ActualThemeChanged(winrt::auto_revoke,
            [weakAppearance = std::weak_ptr<WindowAppearance>{ appearance }](auto&&, auto&&)
            {
                try
                {
                    if (auto const attached = weakAppearance.lock(); attached != nullptr && attached->Attached)
                    {
                        attached->Chrome.ApplyBackdrop();
                        midiapp::ColorDialogs(attached->Root);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to follow the theme in the Settings window.")
            });

        auto refresher = std::make_shared<std::function<void()>>(
            [weakAppearance = std::weak_ptr<WindowAppearance>{ appearance }]()
            {
                if (auto const attached = weakAppearance.lock())
                {
                    attached->Refresh();
                }
            });

        m_appearanceRefreshers.push_back(refresher);

        undo.release();
        forget.release();

        return [weak = weak_from_this(), id, root, appearance, refresher]() mutable noexcept
            {
                try
                {
                    if (auto const self = weak.lock())
                    {
                        if (auto const found = self->m_hostRoots.find(id);
                            found != self->m_hostRoots.end() && found->second.get() == root.get())
                        {
                            self->m_hostRoots.erase(found);
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to forget a Settings window.")

                refresher.reset();

                if (auto const attached = std::exchange(appearance, nullptr))
                {
                    attached->Detach();
                }
            };
    }

    xaml::UIElement SettingsWindowHost::MakeShortcutsPane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_shutDown);

        std::weak_ptr<SettingsWindowHost> const weak = weak_from_this();

        commandkit::ui::ShortcutsHost host{};
        host.registry = &m_registry;
        host.name = Text(L"SettingsTabShortcuts");

        // The settings commands need a setting to change, so a key alone can't run them.
        host.policy.canChange = [](commandkit::CommandInfo const& info)
            {
                return info.id != ids::SetCommand && info.id != ids::ResetCommand;
            };

        host.shortcutsChanged = [weak]() noexcept
            {
                if (auto const self = weak.lock())
                {
                    self->OnShortcutsChanged();
                }
            };

        auto view = std::make_shared<commandkit::ui::ShortcutsView>(std::move(host));
        auto const content = view->MakeRoot().as<xaml::FrameworkElement>();
        xaml::Automation::AutomationProperties::SetAutomationId(content, L"settings:keyboard.shortcuts");

        std::erase_if(m_shortcutViews, [](auto const& existing) { return existing == nullptr; });
        m_shortcutViews.push_back(std::move(view));

        return content;
    }

    void SettingsWindowHost::OnShortcutsChanged() noexcept
    {
        try
        {
            if (m_shutDown)
            {
                return;
            }

            auto const json = m_registry.OverridesToJson();
            auto const file = ShortcutsFile();
            std::wstring error{};

            std::error_code made{};
            std::filesystem::create_directories(file.parent_path(), made);

            if (!m_registry.SaveOverridesFile(file, &error))
            {
                MIDIAPP_LOG_WARNING(std::format(L"Unable to save the keyboard shortcuts: {}", error).c_str());
            }

            // Every patch window takes the new keys, whether or not the file could be saved.
            Queue([json]() { winrt::midipatchbay::implementation::App::ApplyShortcutOverrides(json); });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the keyboard shortcuts.")
    }

    _Use_decl_annotations_
    void SettingsWindowHost::OnSettingChanged(std::wstring const& id) noexcept
    {
        try
        {
            if (m_shutDown)
            {
                return;
            }

            if (m_settings != nullptr)
            {
                m_settings->SettingChanged(id);
            }

            // After the control that made the change is done with its event.
            Queue([id]() { winrt::midipatchbay::implementation::App::ApplySettingChangeEverywhere(id); });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pass on a changed setting.")
    }

    _Use_decl_annotations_
    void SettingsWindowHost::SettingChangedElsewhere(std::wstring const& id) noexcept
    {
        try
        {
            if (!m_shutDown && m_settings != nullptr)
            {
                m_settings->SettingChanged(id);
            }

            if (IsAppearanceSetting(id))
            {
                ApplyAppearance();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a setting changed outside Settings.")
    }

    void SettingsWindowHost::ApplyAppearance() noexcept
    {
        try
        {
            if (m_shutDown)
            {
                return;
            }

            auto refreshers = m_appearanceRefreshers;
            std::erase_if(m_appearanceRefreshers, [](auto const& weakRefresher) { return weakRefresher.expired(); });

            for (auto const& weakRefresher : refreshers)
            {
                if (auto const refresher = weakRefresher.lock(); refresher != nullptr && *refresher)
                {
                    try
                    {
                        (*refresher)();
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to update a Settings window's look.")
                }
            }

            if (auto const dock = m_dock; dock != nullptr && !m_closing)
            {
                auto const onTop = AppSettings::Current().AlwaysOnTop();

                if (auto const* main = dock->Current().MainWindow(); main != nullptr && main->pinned != onTop)
                {
                    dock->SetPinned(main->id, onTop);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the Settings window's look.")
    }

    void SettingsWindowHost::BringForward() noexcept
    {
        try
        {
            if (m_closing || m_dock == nullptr || m_settings == nullptr)
            {
                return;
            }

            if (auto const hwnd = m_dock->MainHwnd())
            {
                if (::IsIconic(hwnd))
                {
                    ::ShowWindow(hwnd, SW_RESTORE);
                }

                ::SetForegroundWindow(hwnd);
            }

            // With the tree in its own window, Open only brings it forward and focuses the tree.
            if (m_settings->IsOpen())
            {
                m_dock->FocusPane(TreePane);
            }
            else
            {
                m_settings->Open({}, {}, {});
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring the Settings window forward.")
    }

    void SettingsWindowHost::Close() noexcept
    {
        try
        {
            if (!m_closing && m_dock != nullptr)
            {
                m_dock->CloseMain();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the Settings window.")
    }

    void SettingsWindowHost::OnMainWindowClosing() noexcept
    {
        try
        {
            if (m_closing || m_dock == nullptr)
            {
                return;
            }

            SaveLayout();
            m_closing = true;

            // Not from inside the dock's own close; App lets go of this once the dock is idle.
            m_dock->ReleaseWhenIdle([weak = weak_from_this()]() noexcept
                {
                    Queue([weak]()
                        {
                            if (auto const self = weak.lock())
                            {
                                winrt::midipatchbay::implementation::App::ReleaseSettingsWindow(self.get());
                            }
                        });
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to let go of the Settings window.")
    }

    void SettingsWindowHost::SaveLayout() noexcept
    {
        try
        {
            if (m_closing || !m_saveLayout || m_layoutStore == nullptr || m_dock == nullptr)
            {
                return;
            }

            if (!m_layoutStore->SaveLast(m_dock->Snapshot()))
            {
                MIDIAPP_LOG_WARNING(L"Unable to save the Settings window's layout.");
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the Settings window's layout.")
    }

    void SettingsWindowHost::QueueLayoutSave() noexcept
    {
        if (m_layoutSaveQueued || m_closing || !m_saveLayout)
        {
            return;
        }

        m_layoutSaveQueued = true;

        // Once per turn, however many changes the library makes in it.
        Queue([weak = weak_from_this()]()
            {
                if (auto const self = weak.lock())
                {
                    self->m_layoutSaveQueued = false;
                    self->SaveLayout();
                }
            });
    }

    _Use_decl_annotations_
    docking::ShortcutRoute SettingsWindowHost::RouteKey(docking::ShortcutKeyEvent const& event) noexcept
    {
        try
        {
            if (m_closing)
            {
                return docking::ShortcutRoute::FocusedControl;
            }

            // A shortcut being recorded takes every key.
            if (m_registry.Capturing())
            {
                return docking::ShortcutRoute::Registry;
            }

            // Anything the customer might be typing in keeps its keys.
            auto textFocused = false;

            if (auto const found = m_hostRoots.find(event.window); found != m_hostRoots.end())
            {
                if (auto const root = found->second.get(); root != nullptr && root.XamlRoot() != nullptr)
                {
                    auto const focused = xaml::Input::FocusManager::GetFocusedElement(root.XamlRoot());

                    textFocused = focused.try_as<controls::TextBox>() != nullptr ||
                        focused.try_as<controls::NumberBox>() != nullptr ||
                        focused.try_as<controls::AutoSuggestBox>() != nullptr ||
                        focused.try_as<controls::RichEditBox>() != nullptr ||
                        focused.try_as<controls::PasswordBox>() != nullptr;
                }
            }

            return RoutePatchbayKey(event, textFocused);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to route a key in Settings.")

        return docking::ShortcutRoute::FocusedControl;
    }
}
