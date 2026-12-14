// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "McpSettingsView.h"
#include "SettingsViewText.h"
#include <stdexcept>

namespace settingskit::ui
{
    namespace
    {
        controls::TextBlock Text(_In_ std::wstring_view value)
        {
            controls::TextBlock text;
            text.Text(winrt::hstring{ value });
            text.TextWrapping(xaml::TextWrapping::Wrap);
            return text;
        }

        void Identify(_In_ xaml::FrameworkElement const& element, _In_ std::wstring_view id,
            _In_ std::wstring_view name)
        {
            automation::AutomationProperties::SetAutomationId(element, winrt::hstring{ id });
            automation::AutomationProperties::SetName(element, winrt::hstring{ name });
        }

        void ClientDetails(_In_ controls::StackPanel const& panel,
            _In_ commandkit::mcp::ClientIdentity const& client)
        {
            for (auto const& line : {
                text::Format(L"McpClientName", { client.name }),
                text::Format(L"McpClientVersion", { client.version }),
                text::Format(L"McpClientBridge", { client.bridgeIdentity }) })
            {
                auto detail = Text(line);
                detail.IsTextSelectionEnabled(true);
                panel.Children().Append(detail);
            }
        }
    }

    _Use_decl_annotations_
    McpSettingsTab::McpSettingsTab(SettingsPage& page, McpSettingsHost host) :
        m_page(page), m_host(std::move(host))
    {
        if (!m_host.read || !m_host.enable || !m_host.revoke || !m_host.revokeAll)
        {
            throw std::invalid_argument("Incomplete MCP Settings callbacks.");
        }
    }

    void McpSettingsTab::Build()
    {
        if (m_closed) { winrt::throw_hresult(RO_E_CLOSED); }
        auto const weak = weak_from_this();
        auto const generation = ++m_generation;
        m_clientsInitialized = false;
        controls::StackPanel panel;
        panel.Spacing(24);
        panel.MaxWidth(720);
        panel.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        Identify(panel, L"McpSettingsPane", text::Get(L"McpSettingsName"));
        panel.Children().Append(Text(text::Get(L"McpSettingsIntro")));
        m_enabled = controls::ToggleSwitch{};
        m_enabled.Header(winrt::box_value(text::Get(L"McpEnable")));
        m_enabled.OnContent(winrt::box_value(text::Get(L"On")));
        m_enabled.OffContent(winrt::box_value(text::Get(L"Off")));
        Identify(m_enabled, L"McpEnabled", text::Get(L"McpEnable"));
        m_enabled.Toggled([weak, generation](auto const& sender, auto const&) noexcept
        {
            if (auto tab = weak.lock(); tab && !tab->m_closed && !tab->m_refreshing && tab->m_generation == generation)
            {
                try
                {
                    auto const enabled = sender.template as<controls::ToggleSwitch>().IsOn();
                    tab->Run([tab, enabled] { tab->m_host.enable(enabled); });
                }
                catch (...) { LOG_CAUGHT_EXCEPTION(); }
            }
        });
        panel.Children().Append(m_enabled);
        m_error = controls::InfoBar{};
        m_error.IsClosable(false);
        m_error.Severity(controls::InfoBarSeverity::Error);
        m_error.IsOpen(false);
        m_error.Visibility(xaml::Visibility::Collapsed);
        Identify(m_error, L"McpSettingsError", text::Get(L"McpErrorTitle"));
        automation::AutomationProperties::SetLiveSetting(m_error, peers::AutomationLiveSetting::Polite);
        panel.Children().Append(m_error);
        panel.Children().Append(Text(text::Get(L"McpIdentityWarning")));
        if (!m_host.bridgeCommand.empty())
        {
            controls::StackPanel setup;
            setup.Spacing(8);
            setup.Children().Append(Text(text::Get(L"McpBridgeSetup")));
            auto command = Text(m_host.bridgeCommand);
            command.IsTextSelectionEnabled(true);
            Identify(command, L"McpBridgeCommand", text::Get(L"McpBridgeSetup"));
            setup.Children().Append(command);
            panel.Children().Append(setup);
        }
        controls::StackPanel approvals;
        approvals.Spacing(12);
        auto heading = Text(text::Get(L"McpApprovals"));
        heading.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        automation::AutomationProperties::SetHeadingLevel(heading, peers::AutomationHeadingLevel::Level3);
        approvals.Children().Append(heading);
        m_revokeAll = controls::Button{};
        m_revokeAll.Content(winrt::box_value(text::Get(L"McpRevokeAll")));
        Identify(m_revokeAll, L"McpRevokeAll", text::Get(L"McpRevokeAll"));
        m_revokeAll.Click([weak, generation](auto const&, auto const&) noexcept
        {
            if (auto tab = weak.lock(); tab && !tab->m_closed && tab->m_generation == generation)
            {
                tab->Run([tab] { tab->m_host.revokeAll(); });
            }
        });
        approvals.Children().Append(m_revokeAll);
        m_clients = controls::StackPanel{};
        m_clients.Spacing(24);
        approvals.Children().Append(m_clients);
        panel.Children().Append(approvals);
        m_page.Body().Children().Append(panel);
        Refresh();
    }

    _Use_decl_annotations_
    void McpSettingsTab::ShowError(std::wstring_view message)
    {
        if (!m_error) { return; }
        m_error.Message(winrt::hstring{ message });
        m_error.IsOpen(!message.empty());
        m_error.Visibility(message.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    }

    void McpSettingsTab::Refresh() noexcept
    {
        if (m_closed || !m_enabled || m_refreshing) { return; }
        m_refreshing = true;
        auto finish = wil::scope_exit([&] { m_refreshing = false; });
        try
        {
            auto const state = m_host.read();
            m_enabled.IsOn(state.enabled);
            m_enabled.IsEnabled(!state.readOnly && (state.canEnable || state.enabled));
            ShowError(state.error);
            m_revokeAll.IsEnabled(!state.readOnly && (!state.approvals.empty() || state.needsReset));
            if (m_clientsInitialized && m_approvals == state.approvals && m_readOnly == state.readOnly) { return; }
            auto const clientsRevision = ++m_clientsRevision;
            bool restoreFocus{};
            if (auto const root = m_clients.XamlRoot())
            {
                auto node = input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>();
                while (node)
                {
                    if (node == m_clients) { restoreFocus = true; break; }
                    node = media::VisualTreeHelper::GetParent(node);
                }
            }
            m_clients.Children().Clear();
            if (state.approvals.empty())
            {
                m_clients.Children().Append(Text(text::Get(state.readOnly ? L"McpApprovalsUnavailable" : L"McpNoApprovals")));
            }
            auto const weak = weak_from_this();
            auto const generation = m_generation;
            for (size_t i = 0; i < state.approvals.size(); ++i)
            {
                auto const client = state.approvals[i];
                controls::StackPanel row;
                row.Spacing(8);
                ClientDetails(row, client);
                controls::Button revoke;
                revoke.Content(winrt::box_value(text::Get(L"McpRevoke")));
                revoke.IsEnabled(!state.readOnly);
                Identify(revoke, L"McpRevokeClient" + std::to_wstring(i),
                    text::Format(L"McpRevokeClient", { client.name }));
                revoke.Click([weak, generation, clientsRevision, client](auto const&, auto const&) noexcept
                {
                    if (auto tab = weak.lock(); tab && !tab->m_closed &&
                        tab->m_generation == generation && tab->m_clientsRevision == clientsRevision)
                    {
                        tab->Run([tab, client] { tab->m_host.revoke(client); });
                    }
                });
                row.Children().Append(revoke);
                m_clients.Children().Append(row);
            }
            m_approvals = state.approvals;
            m_readOnly = state.readOnly;
            m_clientsInitialized = true;
            if (restoreFocus)
            {
                if (m_revokeAll.IsEnabled()) { m_revokeAll.Focus(xaml::FocusState::Programmatic); }
                else { m_enabled.Focus(xaml::FocusState::Programmatic); }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            try { ShowError(text::Get(L"McpReadFailed")); }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
        }
    }

    _Use_decl_annotations_
    void McpSettingsTab::Run(std::function<void()> action) noexcept
    {
        if (m_closed) { return; }
        try { action(); Refresh(); }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            Refresh();
            try
            {
                if (!m_error.IsOpen()) { ShowError(text::Get(L"McpChangeFailed")); }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
        }
    }

    void McpSettingsTab::Close() noexcept
    {
        m_closed = true;
        ++m_generation;
        m_host = {};
    }

    _Use_decl_annotations_
    controls::ContentDialog MakeMcpConsentDialog(commandkit::mcp::ClientIdentity const& client,
        std::wstring_view appName)
    {
        controls::ContentDialog dialog;
        dialog.Title(winrt::box_value(text::Get(L"McpConsentTitle")));
        dialog.PrimaryButtonText(text::Get(L"McpAllow"));
        dialog.CloseButtonText(text::Get(L"McpDeny"));
        dialog.DefaultButton(controls::ContentDialogButton::Close);
        Identify(dialog, L"McpConsentDialog", text::Get(L"McpConsentTitle"));
        controls::StackPanel panel;
        panel.Spacing(16);
        panel.Children().Append(Text(text::Format(L"McpConsentIntro", { appName })));
        controls::StackPanel details;
        details.Spacing(8);
        ClientDetails(details, client);
        panel.Children().Append(details);
        panel.Children().Append(Text(text::Get(L"McpIdentityWarning")));
        controls::ScrollViewer scroll;
        scroll.MaxHeight(420);
        scroll.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        scroll.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        scroll.Content(panel);
        dialog.Content(scroll);
        return dialog;
    }
}
