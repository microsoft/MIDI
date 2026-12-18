// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Script pane: runs a command script the customer pastes in, through the same commands as
// the keys and menus, the way Windows MIDI Patchbay's does. A script acts on this editor's layout
// only, and is checked against GlassAutomation's rules before each command, so it can never run
// the layout, try it, send MIDI or sync it to a device. It stops when the editor closes.

#include "pch.h"
#include "EditorWindow.xaml.h"

#include "AppSettings.h"
#include "DockManager.h"
#include "GlassDocking.h"
#include "ThemeBrushes.h"
#include "StringResources.h"

namespace glassapp = ::midiglass;
namespace resources = ::midiglass::resources;

namespace winrt::midiglass::implementation
{
    ::midiapp::ScriptConsole& EditorWindow::Script()
    {
        if (m_script == nullptr)
        {
            ::midiapp::ScriptConsoleHooks hooks{};
            hooks.GetString = [](std::wstring_view key) { return std::wstring{ resources::GetString(key) }; };
            hooks.StopKey = L"CommandNameStopScript";
            hooks.NoTargetKey = L"CommandWhyNotNoLayout";
            hooks.NeedsYieldKey = L"ScriptNeedsYield";
            hooks.KeepAlive = [weak = get_weak()]() -> foundation::IInspectable
                {
                    if (auto const window = weak.get()) { return *window; }
                    return nullptr;
                };
            hooks.Closing = [this]() { return m_closing; };
            hooks.Target = [this]() { return AutomationTarget(); };
            hooks.MakePolicy = [weak = get_weak()](bool allowEdits)
                {
                    return glassapp::assist::MakeRequestPolicy(
                        allowEdits ? glassapp::assist::RequestLevel::Edit : glassapp::assist::RequestLevel::View,
                        [weak]()
                        {
                            auto const window = weak.get();
                            return window != nullptr ? window->AutomationTarget() : std::wstring{};
                        },
                        [](std::wstring_view id) { return glassapp::AppSettings::Current().CommandPermitted(glassapp::assist::Requester::Script, id); },
                        [](std::wstring_view key) { return std::wstring{ resources::GetString(key) }; });
                };
            hooks.RunningChanged = [this]()
                {
                    if (m_refreshMenuBar) { m_refreshMenuBar(); }
                };

            m_script = std::make_unique<::midiapp::ScriptConsole>(m_commands, std::move(hooks));
        }

        return *m_script;
    }

    // TakePaneContent takes the pane out of wherever it was before it's docked again.
    xaml::FrameworkElement EditorWindow::MakeScriptPane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        return Script().Pane(::midiapp::ThemeBrushes::Current().TryGet(L"TextFillColorSecondaryBrush"));
    }

    void EditorWindow::OpenScriptPane() noexcept
    {
        try
        {
            std::wstring const paneId{ glassapp::ScriptPaneId };

            if (m_closing || m_dockManager == nullptr)
            {
                return;
            }

            ShowDockedPane(paneId);

            if (m_closing || m_dockManager == nullptr || !IsDockedPaneOpen(paneId))
            {
                return;
            }

            m_dockManager->FocusPane(paneId);
            Script().FocusSource();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the script pane.")
    }

    void EditorWindow::StopScript() noexcept
    {
        if (m_script != nullptr)
        {
            m_script->Stop();
        }
    }
}
