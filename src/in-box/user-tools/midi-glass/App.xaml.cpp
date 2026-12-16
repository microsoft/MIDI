// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "App.xaml.h"
#include "XamlErrors.h"
#include "MainWindow.xaml.h"
#include "RuntimeWindow.xaml.h"
#include "EditorWindow.xaml.h"
#include "SettingsWindowHost.h"
#include "GlassSettingsCatalog.h"

#include "AppSettings.h"
#include "StringResources.h"
#include "CommandLine.h"
#include "LayoutStore.h"
#include "OutputRouter.h"
#include "ThemeStore.h"
#include <AppResources.h>

using namespace winrt::Microsoft::UI::Xaml;

namespace winrt::midiglass::implementation
{
    namespace
    {
        // Strong references, released when a window closes. A runtime window is not owned by the
        // library window: closing the library must not silently stop a layout somebody is
        // playing through.
        std::vector<midiglass::RuntimeWindow> g_runtimeWindows{};

        // Every editor carries its own controller, document and undo stack, and its player owns
        // its endpoints under a key built from the file path, so two designers open at once are
        // independent. Opening a second layout used to close the first, which lost the place
        // somebody was working from.
        std::vector<midiglass::EditorWindow> g_editorWindows{};

        xaml::Window g_libraryWindow{ nullptr };

        // Null while the Settings window isn't open. Never destroyed: if the process ends before the
        // window is let go of, its XAML must not be released after XAML has shut down.
        std::shared_ptr<::midiglass::SettingsWindowHost>& g_settingsWindow = *new std::shared_ptr<::midiglass::SettingsWindowHost>{};

        bool SamePath(_In_ std::wstring_view left, _In_ std::wstring_view right) noexcept
        {
            return ::CompareStringOrdinal(
                left.data(), static_cast<int32_t>(left.size()),
                right.data(), static_cast<int32_t>(right.size()),
                TRUE) == CSTR_EQUAL;
        }

        // Each new designer is nudged down and across from the last, so a second one does not
        // land exactly on top of the first and look like nothing happened.
        constexpr int32_t EditorCascadeStep = 28;
    }

    void App::ActivateLibraryWindow()
    {
        try
        {
            if (g_libraryWindow != nullptr)
            {
                g_libraryWindow.Activate();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring the library forward.")
    }

    void App::ApplyAppearanceToAllWindows() noexcept
    {
        try
        {
            if (auto const library = g_libraryWindow.try_as<midiglass::MainWindow>())
            {
                winrt::get_self<MainWindow>(library)->ApplyAppearance();
            }

            for (auto const& editor : g_editorWindows)
            {
                winrt::get_self<EditorWindow>(editor)->ApplyAppearance();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the appearance to every window.")
    }

    void App::ApplyValueDisplayToAllWindows() noexcept
    {
        try
        {
            for (auto const& editor : g_editorWindows)
            {
                winrt::get_self<EditorWindow>(editor)->RefreshValueDisplay();
            }
            for (auto const& runtime : g_runtimeWindows)
            {
                winrt::get_self<RuntimeWindow>(runtime)->RefreshValueDisplay();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the value display scale to every window.")
    }

    void App::ApplyNoteNamesToAllWindows() noexcept
    {
        try
        {
            // A copy, so a window closing part way through cannot change the list underneath.
            auto const editors = g_editorWindows;

            for (auto const& editor : editors)
            {
                winrt::get_self<EditorWindow>(editor)->RefreshNoteNames();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to name notes again in every window.")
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

            auto settings = std::make_shared<::midiglass::SettingsWindowHost>();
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
    void App::ReleaseSettingsWindow(::midiglass::SettingsWindowHost const* host) noexcept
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
            namespace ids = ::midiglass::settingsids;

            auto const appearance = id == ids::Theme || id == ids::Backdrop || id == ids::UseCustomColor ||
                id == ids::WindowColor || id == ids::AlwaysOnTop;

            if (auto const library = g_libraryWindow.try_as<midiglass::MainWindow>())
            {
                winrt::get_self<MainWindow>(library)->ApplySettingChange(id);
            }

            if (appearance)
            {
                ApplyAppearanceToAllWindows();

                if (auto const settings = g_settingsWindow)
                {
                    settings->ApplyAppearance();
                }
            }

            // Every other setting is read each time it's used: the font list when the font dialog
            // opens, and keep awake when a layout starts running.
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply a changed setting.")
    }

    _Use_decl_annotations_
    void App::AlwaysOnTopFromPin(bool pinned) noexcept
    {
        try
        {
            auto& settings = ::midiglass::AppSettings::Current();

            if (settings.AlwaysOnTop() == pinned)
            {
                return;
            }

            settings.AlwaysOnTop(pinned);

            ApplySettingChangeEverywhere(::midiglass::settingsids::AlwaysOnTop);
            SettingChangedElsewhere(::midiglass::settingsids::AlwaysOnTop);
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
                winrt::get_self<EditorWindow>(editor)->ApplyShortcutOverrides(json);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the keyboard shortcuts to the layout editors.")
    }

    _Use_decl_annotations_
    void App::OpenEditorWindow(std::wstring const& filePath, std::wstring const& settingsPane)
    {
        try
        {
            if (filePath.empty())
            {
                return;
            }

            for (auto const& existing : g_editorWindows)
            {
                auto* const implementation = winrt::get_self<EditorWindow>(existing);

                if (implementation != nullptr && SamePath(implementation->LayoutFilePath(), filePath))
                {
                    if (!settingsPane.empty())
                    {
                        implementation->OpenSettingsPaneWhenLoaded(settingsPane);
                    }

                    existing.Activate();
                    return;
                }
            }

            auto window = winrt::make_self<EditorWindow>();

            if (!window->LoadLayout(filePath))
            {
                return;
            }

            if (!settingsPane.empty())
            {
                window->OpenSettingsPaneWhenLoaded(settingsPane);
            }

            auto const cascade = static_cast<int32_t>(g_editorWindows.size()) * EditorCascadeStep;

            // Sized and positioned before the first paint, so it does not visibly jump.
            window->RestoreWindowPlacement(cascade);

            auto projected = window.as<midiglass::EditorWindow>();

            g_editorWindows.push_back(projected);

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
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the editor.")
    }

    _Use_decl_annotations_
    void App::OpenRuntimeWindow(std::wstring const& filePath)
    {
        try
        {
            if (filePath.empty())
            {
                return;
            }

            for (auto const& existing : g_runtimeWindows)
            {
                auto* const implementation = winrt::get_self<RuntimeWindow>(existing);

                if (implementation != nullptr && SamePath(implementation->LayoutFilePath(), filePath))
                {
                    existing.Activate();
                    return;
                }
            }

            auto window = winrt::make_self<RuntimeWindow>();

            if (!window->LoadLayout(filePath))
            {
                return;
            }

            auto projected = window.as<midiglass::RuntimeWindow>();

            g_runtimeWindows.push_back(projected);

            // Weak, so the window's own event does not keep the window alive.
            projected.Closed([weak = winrt::make_weak(projected)](auto&&, auto&&)
                {
                    if (auto const closed = weak.get())
                    {
                        g_runtimeWindows.erase(
                            std::remove(g_runtimeWindows.begin(), g_runtimeWindows.end(), closed),
                            g_runtimeWindows.end());
                    }
                });

            projected.Activate();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open a runtime window.")
    }

    _Use_decl_annotations_
    void App::NotifyLayoutUpdated(std::wstring const& filePath)
    {
        try
        {
            for (auto const& existing : g_runtimeWindows)
            {
                auto* const implementation = winrt::get_self<RuntimeWindow>(existing);

                if (implementation != nullptr && SamePath(implementation->LayoutFilePath(), filePath))
                {
                    implementation->ShowUpdateReady();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to tell a runtime window about an update.")
    }

    _Use_decl_annotations_
    void App::ReloadRuntimeWindow(std::wstring const& filePath)
    {
        try
        {
            auto const found = std::find_if(g_runtimeWindows.begin(), g_runtimeWindows.end(), [&filePath](midiglass::RuntimeWindow const& window)
                {
                    auto* const implementation = winrt::get_self<RuntimeWindow>(window);
                    return implementation != nullptr && SamePath(implementation->LayoutFilePath(), filePath);
                });

            if (found == g_runtimeWindows.end())
            {
                return;
            }

            auto const window = *found;
            g_runtimeWindows.erase(found);

            // Its own teardown runs first, so the new one opens its devices after the old one let go.
            window.Close();

            OpenRuntimeWindow(filePath);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to load the new copy of a layout.")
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

        ::midiapp::HandleUnhandledXamlException(args, ::midiapp::XamlErrorPolicy::CrashWhenUnrecoverable);
    }

    _Use_decl_annotations_
    void App::OnLaunched(xaml::LaunchActivatedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        try
        {
            // CommandKit and the command palette read their text from this app's resources.
            commandkit::strings::UseAppResources();

            ::midiglass::AppSettings::Current().Load();

            // Files from the first builds end in ".json", which Explorer will not open with this
            // app. Renamed before the library reads them, and the recent list follows.
            ::midiglass::AppSettings::Current().RenameLayouts(glass::RenameLegacyFiles(
                glass::LayoutsFolder(), glass::LegacyLayoutFileExtension, glass::LayoutFileExtension));

            glass::RenameLegacyFiles(
                glass::ThemesFolder(), glass::LegacyThemeFileExtension, glass::ThemeFileExtension);

            auto window = winrt::make_self<MainWindow>();

            // sized and positioned before the first paint, so it does not visibly jump
            window->RestoreWindowPlacement();

            m_window = window.as<xaml::Window>();
            g_libraryWindow = m_window;

            // Let go of it while XAML is still running, rather than in a static destructor.
            m_window.Closed([](auto&&, auto&&)
                {
                    g_libraryWindow = nullptr;
                });

            m_window.Activate();

            // midiglass --run "<layout file>" opens a runtime window beside the library.
            auto const command = ::midiglass::PendingRunLayoutPath();

            if (!command.empty())
            {
                OpenRuntimeWindow(command);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to create the main window.")
    }
}
