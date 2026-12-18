// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DockManager.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    void MainWindow::CloseScriptUi() noexcept
    {
        if (m_script) { m_script->Stop(); }
    }

    _Use_decl_annotations_
    void MainWindow::ShowScriptEditor(seq::CommandContext context, seq::CommandCompletion complete)
    {
        auto const lifetime = get_strong();
        auto const root = m_shellCommandTargets.Resolve(context.ShellTarget);
        if (!IsShellCommandTargetCurrent(context, root) || !m_dockManager)
        {
            complete(seq::CommandNotAvailable(L"ShellHostUnavailable"));
            return;
        }
        auto const manager = m_dockManager.get();
        THROW_HR_IF(E_FAIL, !manager->OpenPane(L"pane.script"));
        if (m_closing || manager != m_dockManager.get())
        {
            complete(seq::CommandCanceled(seq::CanceledReason::Closing));
            return;
        }
        manager->FocusPane(L"pane.script");
        Script().FocusSource();
        complete(seq::CommandDone());
    }

    ::midiapp::ScriptConsole& MainWindow::Script()
    {
        if (!m_script)
        {
            ::midiapp::ScriptConsoleHooks hooks{};
            hooks.GetString = [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; };
            hooks.StopKey = L"ScriptStopTitle";
            hooks.NoTargetKey = L"ScriptFailed";
            hooks.NeedsYieldKey = L"ScriptNeedsYield";
            hooks.KeepAlive = [weak = get_weak()]() -> foundation::IInspectable
            {
                if (auto const window = weak.get()) { return *window; }
                return nullptr;
            };
            hooks.Closing = [this]() { return m_closing; };
            hooks.Target = [this]() { return m_closing ? std::wstring{} : std::to_wstring(m_document.Id()); };
            hooks.MakePolicy = [weak = get_weak()](bool allowEdits)
            {
                return seq::MakeRequestPolicy(allowEdits ? seq::RequestLevel::Edit : seq::RequestLevel::Play,
                    [weak]()
                    {
                        auto const window = weak.get();
                        return window && !window->m_closing ? std::to_wstring(window->m_document.Id()) : std::wstring{};
                    },
                    [](std::wstring_view key) { return std::wstring{ res::GetString(key) }; });
            };
            m_script = std::make_unique<::midiapp::ScriptConsole>(m_commandRegistry, std::move(hooks));
        }
        return *m_script;
    }

    // Sequencer keeps no theme-following secondary brush, so the help text takes the default color.
    xaml::UIElement MainWindow::CreateScriptPane()
    {
        return Script().Pane(nullptr);
    }
}
