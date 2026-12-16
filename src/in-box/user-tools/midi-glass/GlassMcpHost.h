// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Lets an MCP client (an AI assistant on this PC) run Windows MIDI Glass commands through
// MidiAppMcpBridge.exe, the way Windows MIDI Patchbay does. Off until the customer turns it on in
// Settings, and each client is approved once by the customer.
//
// One for the app, owned by App, used on the UI thread only. A connection isn't tied to an
// editor: it lists the layouts, opens the one it wants, and names that layout in every command
// (GlassMcpTools.h). A command runs in that layout's editor, which it holds until the command
// has finished.

#include "McpConsent.h"
#include "GlassMcpTools.h"
#include "SettingsView.h"

namespace winrt::midiglass::implementation
{
    struct EditorWindow;
}

namespace commandkit::mcp
{
    class PipePeer;
}

namespace midiglass
{
    struct McpHostState;

    class GlassMcpHost : public std::enable_shared_from_this<GlassMcpHost>
    {
    public:
        using EditorPtr = winrt::com_ptr<winrt::midiglass::implementation::EditorWindow>;

        struct Callbacks
        {
            // Every layout, for layouts.list.
            std::function<std::vector<assist::LayoutListing>()> listLayouts;

            // Opens a layout in an editor, or brings its editor forward. Never runs it. False when
            // there's no such layout.
            std::function<bool(std::wstring const& layoutId)> openLayout;

            // Makes a new, empty layout, for layouts.create.
            std::function<std::optional<assist::LayoutListing>(std::wstring const& name)> createLayout;

            // The open editor on a layout, or null when none is open or it's closing.
            std::function<EditorPtr(std::wstring const& layoutId)> findEditor;

            // Where to ask the customer about a new client, and in which theme.
            std::function<xaml::XamlRoot()> promptRoot;
            std::function<xaml::ElementTheme()> promptTheme;
        };

        explicit GlassMcpHost(_In_ Callbacks callbacks);
        ~GlassMcpHost();
        GlassMcpHost(GlassMcpHost const&) = delete;
        GlassMcpHost& operator=(GlassMcpHost const&) = delete;

        // Reads the saved choice and starts listening if the customer turned it on. On the UI
        // thread, once the app's first window is up.
        void Start() noexcept;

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
