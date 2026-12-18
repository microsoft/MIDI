// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Script pane: runs a command script the customer pastes in, through the same commands as
// the keys and menus, the way MIDI Sequencer's does. A script acts on this window's patch only,
// and is checked against PatchbayAutomation's rules before each command. It stops when the
// window closes or loses its patch.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "AppSettings.h"
#include "DockManager.h"
#include "ThemeBrushes.h"
#include "StringResources.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    ::midiapp::ScriptConsole& MainWindow::Script()
    {
        if (m_script == nullptr)
        {
            ::midiapp::ScriptConsoleHooks hooks{};
            hooks.GetString = [](std::wstring_view key) { return std::wstring{ resources::GetString(key) }; };
            hooks.StopKey = L"CommandNameStopScript";
            hooks.NoTargetKey = L"CommandWhyNotNoPatch";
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
                    return patchbay::automation::MakeRequestPolicy(
                        allowEdits ? patchbay::automation::RequestLevel::Edit : patchbay::automation::RequestLevel::View,
                        [weak]()
                        {
                            auto const window = weak.get();
                            return window != nullptr ? window->AutomationTarget() : std::wstring{};
                        },
                        [](std::wstring_view id) { return patchbay::AppSettings::Current().CommandPermitted(patchbay::automation::Requester::Script, id); },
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

    xaml::UIElement MainWindow::MakeScriptPane()
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        return Script().Pane(::midiapp::ThemeBrushes::Current().TryGet(L"TextFillColorSecondaryBrush"));
    }

    void MainWindow::OpenScriptPane() noexcept
    {
        try
        {
            std::wstring const paneId{ patchbay::ScriptPaneId };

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

    void MainWindow::StopScript() noexcept
    {
        if (m_script != nullptr)
        {
            m_script->Stop();
        }
    }
}
