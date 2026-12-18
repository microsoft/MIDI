// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "XamlErrors.h"
#include "LibraryWindow.xaml.h"
#include "MainWindow.xaml.h"

#include "AppSettings.h"
#include "PatchbayMcpHost.h"
#include "PatchLibrary.h"
#include "PatchbaySettingsCatalog.h"
#include "SettingsWindowHost.h"
#include "Appearance.h"
#include <AppResources.h>

using namespace winrt::Microsoft::UI::Xaml;

namespace winrt::midipatchbay::implementation
{
    ::midipatchbay::CommandLineOptions App::s_startupOptions{};

    namespace
    {
        // Strong references, released when a window closes. The library owns the patches and
        // the routing, so an editor is only a view of one patch.
        std::vector<midipatchbay::MainWindow> g_editorWindows{};

        midipatchbay::LibraryWindow g_libraryWindow{ nullptr };

        // Null while the Settings window isn't open. Never destroyed: if the process ends before the
        // window is let go of, its XAML must not be released after XAML has shut down.
        std::shared_ptr<::midipatchbay::SettingsWindowHost>& g_settingsWindow = *new std::shared_ptr<::midipatchbay::SettingsWindowHost>{};

        // Each new editor is nudged down and across from the last, so a second one does not
        // land exactly on top of the first and look like nothing happened.
        constexpr int32_t EditorCascadeStep = 28;

        // The patch window the customer used last. An MCP client's question shows over it.
        winrt::weak_ref<MainWindow>& g_lastActiveEditor = *new winrt::weak_ref<MainWindow>{};

        // MCP access, for the whole app. Never destroyed, for the same reason as the Settings
        // window: the pipe's last callbacks must not find it gone.
        std::shared_ptr<::midipatchbay::PatchbayMcpHost>& g_mcp = *new std::shared_ptr<::midipatchbay::PatchbayMcpHost>{};

        winrt::com_ptr<MainWindow> EditorForMcp()
        {
            if (auto const active = g_lastActiveEditor.get(); active != nullptr && !active->IsClosing())
            {
                return active;
            }

            for (auto it = g_editorWindows.rbegin(); it != g_editorWindows.rend(); ++it)
            {
                auto* const editor = winrt::get_self<MainWindow>(*it);

                if (editor != nullptr && !editor->IsClosing())
                {
                    winrt::com_ptr<MainWindow> strong{};
                    strong.copy_from(editor);
                    return strong;
                }
            }

            return nullptr;
        }

        // The open window on a patch, if it isn't closing.
        winrt::com_ptr<MainWindow> EditorForPatch(_In_ std::wstring const& patchKey)
        {
            for (auto const& window : g_editorWindows)
            {
                auto* const editor = winrt::get_self<MainWindow>(window);

                if (editor != nullptr && !editor->IsClosing() && editor->PatchKey() == patchKey)
                {
                    winrt::com_ptr<MainWindow> strong{};
                    strong.copy_from(editor);
                    return strong;
                }
            }

            return nullptr;
        }

        void StartMcp()
        {
            ::midipatchbay::PatchbayMcpHost::Callbacks callbacks{};

            callbacks.listPatches = []
                {
                    auto& library = ::midipatchbay::PatchLibrary::Current();
                    std::vector<::midipatchbay::automation::PatchListing> patches{};

                    for (auto const* patch : library.Patches())
                    {
                        if (patch != nullptr)
                        {
                            patches.push_back({ patch->SessionKey, patch->Name,
                                EditorForPatch(patch->SessionKey) != nullptr, library.IsRouting(patch->SessionKey) });
                        }
                    }

                    return patches;
                };

            callbacks.openPatch = [](std::wstring const& patchKey)
                {
                    if (patchKey.empty() || ::midipatchbay::PatchLibrary::Current().Find(patchKey) == nullptr)
                    {
                        return false;
                    }

                    App::OpenEditorWindow(patchKey);
                    return EditorForPatch(patchKey) != nullptr;
                };

            callbacks.createPatch = [](std::wstring const& name) -> std::optional<::midipatchbay::automation::PatchListing>
                {
                    auto const* patch = ::midipatchbay::PatchLibrary::Current().Create(name, false);

                    if (patch == nullptr)
                    {
                        return std::nullopt;
                    }

                    return ::midipatchbay::automation::PatchListing{ patch->SessionKey, patch->Name, false, false };
                };

            callbacks.findEditor = [](std::wstring const& patchKey) { return EditorForPatch(patchKey); };

            // Over the patch window used last, or the library when no patch is open. Either is
            // brought forward first, out of the notification area or from minimized, so the
            // customer sees the question.
            callbacks.promptRoot = []() -> xaml::XamlRoot
                {
                    if (auto const editor = EditorForMcp())
                    {
                        if (auto const root = editor->AutomationDialogRoot())
                        {
                            editor->BringForward();
                            return root;
                        }
                    }

                    if (g_libraryWindow != nullptr && g_libraryWindow.Content() != nullptr)
                    {
                        winrt::get_self<LibraryWindow>(g_libraryWindow)->BringForward();
                        return g_libraryWindow.Content().XamlRoot();
                    }

                    return nullptr;
                };

            callbacks.promptTheme = []() -> xaml::ElementTheme
                {
                    if (auto const editor = EditorForMcp())
                    {
                        return editor->AutomationDialogTheme();
                    }

                    if (g_libraryWindow != nullptr && g_libraryWindow.Content() != nullptr)
                    {
                        if (auto const root = g_libraryWindow.Content().try_as<xaml::FrameworkElement>())
                        {
                            return root.ActualTheme();
                        }
                    }

                    return xaml::ElementTheme::Default;
                };

            g_mcp = std::make_shared<::midipatchbay::PatchbayMcpHost>(std::move(callbacks));
            g_mcp->Start();
        }
    }

    _Use_decl_annotations_
    void App::OpenEditorWindow(std::wstring const& patchKey)
    {
        try
        {
            if (patchKey.empty())
            {
                return;
            }

            for (auto const& existing : g_editorWindows)
            {
                auto* const implementation = winrt::get_self<MainWindow>(existing);

                if (implementation != nullptr && implementation->PatchKey() == patchKey)
                {
                    existing.Activate();
                    return;
                }
            }

            auto window = winrt::make_self<MainWindow>();

            if (!window->OpenPatch(patchKey))
            {
                return;
            }

            auto const cascade = static_cast<int32_t>(g_editorWindows.size()) * EditorCascadeStep;

            // Sized and positioned before the first paint, so it does not visibly jump.
            window->RestoreWindowPlacement(cascade);

            auto projected = window.as<midipatchbay::MainWindow>();

            g_editorWindows.push_back(projected);

            projected.Activated([weak = winrt::make_weak(window)](auto&&, xaml::WindowActivatedEventArgs const& args)
                {
                    try
                    {
                        if (args.WindowActivationState() != xaml::WindowActivationState::Deactivated)
                        {
                            if (auto const activated = weak.get(); activated != nullptr && !activated->IsClosing())
                            {
                                g_lastActiveEditor = weak;
                            }
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to note which patch window is in use.")
                });

            // Weak, so the window's own event does not keep the window alive.
            projected.Closed([weak = winrt::make_weak(projected)](auto&&, auto&&)
                {
                    if (auto const closed = weak.get())
                    {
                        g_editorWindows.erase(
                            std::remove(g_editorWindows.begin(), g_editorWindows.end(), closed),
                            g_editorWindows.end());
                    }
                });

            projected.Activate();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the patch.")
    }

    void App::ActivateLibraryWindow()
    {
        try
        {
            if (g_libraryWindow != nullptr)
            {
                winrt::get_self<LibraryWindow>(g_libraryWindow)->BringForward();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring the library forward.")
    }

    void App::ApplyAppearanceToEditors()
    {
        try
        {
            // A copy, so a window closing part way through cannot change the list underneath.
            auto const editors = g_editorWindows;

            for (auto const& editor : editors)
            {
                winrt::get_self<MainWindow>(editor)->ApplyAppearance();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the appearance to the editors.")
    }

    void App::CloseAllEditors()
    {
        try
        {
            // A copy, because each close takes itself out of the list.
            auto const editors = g_editorWindows;

            for (auto const& editor : editors)
            {
                winrt::get_self<MainWindow>(editor)->CloseEditor();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the editors.")
    }

    _Use_decl_annotations_
    void App::OpenSettingsWindow(HWND anchor) noexcept
    {
        try
        {
            if (auto const existing = g_settingsWindow)
            {
                // A window that's closing goes on its own; the next open makes a new one.
                if (!existing->IsClosing())
                {
                    existing->BringForward();
                }

                return;
            }

            auto settings = std::make_shared<::midipatchbay::SettingsWindowHost>();
            g_settingsWindow = settings;

            try
            {
                settings->Start(anchor);
            }
            catch (...)
            {
                if (g_settingsWindow == settings)
                {
                    g_settingsWindow.reset();
                }

                settings->Shutdown();
                throw;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the Settings window.")
    }

    void App::CloseSettingsWindow() noexcept
    {
        try
        {
            if (auto const settings = g_settingsWindow)
            {
                settings->Close();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the Settings window.")
    }

    _Use_decl_annotations_
    void App::ReleaseSettingsWindow(::midipatchbay::SettingsWindowHost const* host) noexcept
    {
        try
        {
            if (host == nullptr || g_settingsWindow.get() != host)
            {
                return;
            }

            // Kept alive until Shutdown is done, then let go.
            auto const settings = std::exchange(g_settingsWindow, nullptr);
            settings->Shutdown();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to let go of the Settings window.")
    }

    _Use_decl_annotations_
    void App::SettingChangedElsewhere(std::wstring const& id) noexcept
    {
        try
        {
            if (auto const settings = g_settingsWindow)
            {
                settings->SettingChangedElsewhere(id);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a changed setting in Settings.")
    }

    _Use_decl_annotations_
    void App::ApplySettingChangeEverywhere(std::wstring const& id) noexcept
    {
        try
        {
            namespace ids = ::midipatchbay::settingsids;

            auto const appearance = id == ids::Theme || id == ids::Backdrop || id == ids::UseCustomColor ||
                id == ids::WindowColor || id == ids::AlwaysOnTop;

            if (g_libraryWindow != nullptr)
            {
                winrt::get_self<LibraryWindow>(g_libraryWindow)->ApplySettingChange(id);
            }

            // The inspector lists every font or only the usual ones, and the Steps pane shows its
            // steps one of three ways, so both are rebuilt too.
            if (appearance || id == ids::ShowAllFonts || id == ids::StepsView)
            {
                ApplyAppearanceToEditors();
            }

            if (appearance)
            {
                if (auto const settings = g_settingsWindow)
                {
                    settings->ApplyAppearance();
                }
            }

            // Every other setting is read each time it's used.
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply a changed setting.")
    }

    _Use_decl_annotations_
    void App::AlwaysOnTopFromPin(bool pinned) noexcept
    {
        try
        {
            auto& settings = ::midipatchbay::AppSettings::Current();

            if (settings.AlwaysOnTop() == pinned)
            {
                return;
            }

            settings.AlwaysOnTop(pinned);

            ApplySettingChangeEverywhere(::midipatchbay::settingsids::AlwaysOnTop);
            SettingChangedElsewhere(::midipatchbay::settingsids::AlwaysOnTop);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep the windows on top.")
    }

    _Use_decl_annotations_
    void App::ApplyShortcutOverrides(std::wstring const& json) noexcept
    {
        try
        {
            // A copy, so a window closing part way through cannot change the list underneath.
            auto const editors = g_editorWindows;

            for (auto const& editor : editors)
            {
                winrt::get_self<MainWindow>(editor)->ApplyShortcutOverrides(json);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the keyboard shortcuts to the patch windows.")
    }

    _Use_decl_annotations_
    std::shared_ptr<settingskit::ui::CustomTab> App::MakeMcpSettingsTab(settingskit::ui::SettingsPage& page)
    {
        auto const mcp = g_mcp;
        return mcp != nullptr ? mcp->MakeSettingsTab(page) : nullptr;
    }

    void App::CloseMcp() noexcept
    {
        if (auto const mcp = g_mcp)
        {
            mcp->Close();
        }
    }

    App::App()
    {
        // XAML objects must not call InitializeComponent during construction; winrt::make does it
        UnhandledException({ this, &App::OnUnhandledException });
    }

    _Use_decl_annotations_
    void App::OnUnhandledException(
        foundation::IInspectable const& sender,
        xaml::UnhandledExceptionEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);

        // The routes this app runs stay up whatever happens in a window.
        ::midiapp::HandleUnhandledXamlException(args, ::midiapp::XamlErrorPolicy::KeepRunning);
    }

    _Use_decl_annotations_
    void App::OnLaunched(xaml::LaunchActivatedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        try
        {
            // CommandKit and the shortcuts view read their text from this app's resources.
            commandkit::strings::UseAppResources();

            // Pane text, and the inputs in panes, one size under the library's 14, so help
            // text and values fit compact fields. A size picked in Settings still wins.
            docking::SetAppFontDefault(docking::FontPlace::PaneText, { L"", 13 });

            s_startupOptions = ::midipatchbay::CommandLineOptions::ParseProcessCommandLine();

            ::midipatchbay::AppSettings::Current().Load();

            // The library is the main window. Each patch opens in an editor of its own from there.
            auto window = winrt::make_self<LibraryWindow>();

            // sized and positioned before the first paint, so it does not visibly jump
            window->RestoreWindowPlacement();

            g_libraryWindow = window.as<midipatchbay::LibraryWindow>();
            m_window = window.as<xaml::Window>();

            // Let go of it while XAML is still running, rather than in a static destructor.
            m_window.Closed([](auto&&, auto&&)
                {
                    App::CloseMcp();
                    g_libraryWindow = nullptr;
                });

            m_window.Activate();

            // After the library is up, so a client's first question has somewhere to show.
            try
            {
                StartMcp();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to set up MCP access.")

            if (s_startupOptions.StartMinimized || ::midipatchbay::AppSettings::Current().StartMinimized())
            {
                window->MinimizeAtStartup();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to create the main window.")
    }
}
