// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Lets an MCP client (an AI assistant on this PC) run Windows MIDI Patchbay commands through
// MidiAppMcpBridge.exe, the way MIDI Sequencer does. Off until the customer turns it on in
// Settings, and each client is approved once by the customer.
//
// One for the app, owned by App, used on the UI thread only. Each connection is tied, when it
// connects, to the patch window the customer used last, and only ever acts on that patch. When
// that window closes, the connection is closed. With no patch window open, a connection gets an
// empty list of commands.

#include "McpConsent.h"
#include "SettingsView.h"

namespace winrt::midipatchbay::implementation
{
    struct MainWindow;
}

namespace commandkit::mcp
{
    class PipePeer;
}

namespace midipatchbay
{
    struct McpHostState;

    class PatchbayMcpHost : public std::enable_shared_from_this<PatchbayMcpHost>
    {
    public:
        using EditorPtr = winrt::com_ptr<winrt::midipatchbay::implementation::MainWindow>;

        struct Callbacks
        {
            // The patch window a new connection acts on, or null when none is open.
            std::function<EditorPtr()> editorForConnection;

            // Where to ask the customer about a new client, and in which theme.
            std::function<xaml::XamlRoot()> promptRoot;
            std::function<xaml::ElementTheme()> promptTheme;
        };

        explicit PatchbayMcpHost(_In_ Callbacks callbacks);
        ~PatchbayMcpHost();
        PatchbayMcpHost(PatchbayMcpHost const&) = delete;
        PatchbayMcpHost& operator=(PatchbayMcpHost const&) = delete;

        // Reads the saved choice and starts listening if the customer turned it on. On the UI
        // thread, once the app's first window is up.
        void Start() noexcept;

        // A patch window is closing: every connection tied to it is closed first.
        void EditorClosing(_In_ winrt::midipatchbay::implementation::MainWindow const* editor) noexcept;

        // The Settings window's MCP clients tab. Null for any other tab.
        std::shared_ptr<settingskit::ui::CustomTab> MakeSettingsTab(_Inout_ settingskit::ui::SettingsPage& page);

        // The app is closing: stops listening, then closes every connection. Safe to call twice.
        void Close() noexcept;

    private:
        void SetEnabled(_In_ bool enabled, _In_ bool persist = true);
        void Tick() noexcept;
        void ShowNextPrompt() noexcept;
        void ReportProblem(_In_ std::wstring_view key) noexcept;
        void Connected(_In_ uint64_t generation, _In_ std::shared_ptr<commandkit::mcp::PipePeer> const& peer, _In_ std::wstring identity);

        Callbacks m_callbacks;
        std::unique_ptr<McpHostState> m_state;
    };
}
