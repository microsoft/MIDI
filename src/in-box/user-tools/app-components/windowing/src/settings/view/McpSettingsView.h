// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "SettingsView.h"
#include "McpConsent.h"

namespace settingskit::ui
{
    struct McpSettingsSnapshot
    {
        bool enabled{}, canEnable{ true }, needsReset{}, readOnly{};
        std::vector<commandkit::mcp::ClientIdentity> approvals;
        std::wstring error;
    };

    struct McpSettingsHost
    {
        std::function<McpSettingsSnapshot()> read;
        std::function<void(bool)> enable;
        std::function<void(commandkit::mcp::ClientIdentity const&)> revoke;
        std::function<void()> revokeAll;
        std::wstring bridgeCommand;
    };

    // Permission changes are not SettingsModel rows and never go through the edit journal.
    class McpSettingsTab final : public CustomTab, public std::enable_shared_from_this<McpSettingsTab>
    {
    public:
        McpSettingsTab(_Inout_ SettingsPage& page, _In_ McpSettingsHost host);
        void Build() override;
        bool ShowsResetTab() const override { return false; }
        void Refresh() noexcept;
        void Close() noexcept;

    private:
        void Run(_In_ std::function<void()> action) noexcept;
        void ShowError(_In_ std::wstring_view message);
        SettingsPage& m_page;
        McpSettingsHost m_host;
        bool m_closed{}, m_refreshing{}, m_clientsInitialized{}, m_readOnly{};
        uint64_t m_generation{}, m_clientsRevision{};
        std::vector<commandkit::mcp::ClientIdentity> m_approvals;
        winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_enabled{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::InfoBar m_error{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_clients{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_revokeAll{ nullptr };
    };

    // The host chooses the XamlRoot and owns ShowAsync/Hide, timeout and shutdown.
    // The app supplies the localized intro, because only it knows what its MCP tools can do.
    winrt::Microsoft::UI::Xaml::Controls::ContentDialog MakeMcpConsentDialog(
        _In_ commandkit::mcp::ClientIdentity const& client,
        _In_ std::wstring_view intro);
}
