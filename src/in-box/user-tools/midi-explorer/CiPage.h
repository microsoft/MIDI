// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI-CI page: the devices that answered Discovery, the requests that can be sent, every
// MIDI-CI message on the group, and the selected one shown as fields, JSON, SysEx and UMP.
//
// It wires its own controls, so the window only hands it the controls, a way to send, and what
// arrives. Split across files by area:
//   CiPage.cpp           loading, receiving, the conversation and device lists, sending
//   CiPageInspector.cpp  the Fields, JSON, SysEx and UMP tabs
//   CiPageForm.cpp       the request forms
//   CiPageProfile.cpp    the requests a profile's specification gives, such as the Piano Profile's
//                        details, and what a device says about its profiles
//   CiPageExport.cpp     Save conversation, Save for MIDI Patchbay, Settings

#include "AppSettings.h"
#include "ExplorerLink.h"
#include "MidiCiCatalog.h"
#include "MidiCiConversation.h"
#include "MidiCiFieldCodec.h"
#include "MidiSysEx7Assembler.h"
#include "MidiSysExIdList.h"

namespace ci = ::midiapp::ci;

namespace midiexplorer
{
    // Conversation columns: number, time, direction, message, from or to, result. A negative width
    // takes what's left. MainWindow.xaml's header row uses the same numbers.
    inline constexpr double ConversationColumnWidths[]{ 30.0, 92.0, 20.0, -1.0, 150.0, 96.0 };

    class CiPage
    {
    public:
        struct Controls
        {
            xaml::FrameworkElement Root{ nullptr };
            xaml::FrameworkElement Pages{ nullptr };
            controls::Button DiscoverButton{ nullptr };
            controls::ListView DevicesList{ nullptr };
            controls::ListView RequestsList{ nullptr };
            controls::TextBlock CatalogText{ nullptr };
            controls::ListView ConversationList{ nullptr };
            controls::TextBlock CountText{ nullptr };
            controls::Button ClearButton{ nullptr };
            controls::Button CopyButton{ nullptr };
            controls::Button SaveButton{ nullptr };
            controls::Button PatchbayButton{ nullptr };
            controls::Button MonitorButton{ nullptr };
            controls::FontIcon InspectorDirection{ nullptr };
            controls::TextBlock InspectorTitle{ nullptr };
            controls::TextBlock InspectorSubtitle{ nullptr };
            controls::StackPanel InspectorChips{ nullptr };
            controls::StackPanel InspectorTabs{ nullptr };
            controls::TextBlock RequestsHeader{ nullptr };
            controls::Grid DevicesSplitter{ nullptr };
            controls::Grid InspectorSplitter{ nullptr };
            controls::ScrollViewer InspectorContent{ nullptr };
            controls::ScrollViewer FormHost{ nullptr };
            controls::Button OpenButton{ nullptr };
            controls::ToggleMenuFlyoutItem HideOtherDiscoveryItem{ nullptr };
            controls::InfoBar ViewingBar{ nullptr };
        };

        double MinimumWidth() const;

        struct Host
        {
            std::function<bool(std::span<uint32_t const> words)> SendWords{};
            std::function<uint32_t()> Muid{};

            // withdraws this app's MUID and takes a new one; false when no device is open
            std::function<bool()> RenewMuid{};

            // 0 to 15, or -1 when no group is chosen
            std::function<int32_t()> GroupIndex{};

            std::function<winrt::hstring()> EndpointName{};

            // puts the text on the Messages page, as MIDI 1.0 bytes or UMP words, ready to change
            // and send by hand
            std::function<void(std::wstring const& text, bool umpWords)> EditOnMessagesPage{};

            std::function<void()> OpenMonitor{};

            // owner for the save dialogs
            std::function<HWND()> WindowHandle{};
        };

        CiPage() = default;
        ~CiPage() noexcept { *m_alive = false; }

        CiPage(CiPage const&) = delete;
        CiPage& operator=(CiPage const&) = delete;

        void Initialize(_In_ Controls const& controls, _In_ Host host) noexcept;

        // Everything the device sent, in order. UI thread.
        void Received(_In_ std::span<ReceivedUmp const> messages) noexcept;

        // What the Messages page sent, so hand-made MIDI-CI messages are in the conversation too.
        void SentFromMessagesPage(_In_ std::span<uint32_t const> words) noexcept;

        // A new device or group: the devices and the conversation start again.
        void DeviceChanged() noexcept;
        void UpdateAvailability() noexcept;

        // Called twice a second, to time out requests nobody answered.
        void Tick() noexcept;

        // Windows gave this app a new MUID on its own, because another device was using the old
        // one. The conversation stays as it happened; messages to the old MUID still show as
        // this app's. UI thread.
        void MuidReplaced(_In_ uint32_t oldMuid) noexcept;

        // One line about a MIDI-CI SysEx payload, for the Messages page's Replies, or empty when
        // it isn't MIDI-CI.
        std::wstring Describe(_In_ std::span<uint8_t const> payload) const noexcept;

        // Selects the newest row holding this payload, for "Open on the MIDI-CI page".
        void SelectMessage(_In_ std::span<uint8_t const> payload) noexcept;

        // The MIDI-CI part of Settings.
        xaml::UIElement MakeSettingsPanel() noexcept;

        // For the Messages page's Insert list: every request the catalog has, as id and title.
        std::vector<std::pair<std::wstring, std::wstring>> InsertChoices() const;

        // A request with its default values, from this app to the chosen device, without F0 and
        // F7. Empty when the catalog doesn't have it.
        std::vector<uint8_t> DefaultPayload(_In_ std::wstring_view id) noexcept;

        midiapp::MidiSysExIdList const& SysExIds() const noexcept { return m_sysExIds; }

    private:
        struct ResourceInfo
        {
            std::wstring Name{};
            bool CanGet{ true };
            bool CanPaginate{ false };
            bool CanSubscribe{ false };
            bool RequireResId{ false };
            std::wstring CanSet{};
        };

        // a profile a device said it has, from its Profile Inquiry replies and profile reports
        struct ProfileHeld
        {
            // the address it was said for: a channel from 0 to 15, 0x7E for a group, 0x7F for the function block
            uint8_t DeviceId{ 0 };
            std::array<uint8_t, 5> Id{};
            bool Enabled{ false };
        };

        struct Device
        {
            uint32_t Muid{ 0 };
            uint8_t Version{ 0 };
            uint8_t Categories{ 0 };
            uint32_t MaxSysEx{ 0 };
            std::vector<uint8_t> Manufacturer{};
            uint16_t Family{ 0 };
            uint16_t Model{ 0 };
            std::optional<uint8_t> FunctionBlock{};

            // from DeviceInfo, once asked for
            std::wstring ModelName{};

            // from ResourceList, once asked for
            bool AskedForResources{ false };
            bool HasResources{ false };
            std::vector<ResourceInfo> Resources{};

            // from Profile Inquiry replies and profile reports, once they've arrived
            std::vector<ProfileHeld> Profiles{};
        };

        // ---------------------------------------------------------------- CiPage.cpp
        void LoadCatalog() noexcept;
        void LoadSysExIds() noexcept;
        void AddMessage(_In_ ci::MessageDirection direction, _In_ uint8_t group, _In_ uint64_t timestamp, _In_ midiapp::AssembledSysEx7 const& sysEx) noexcept;
        void LearnFrom(_In_ ci::ConversationRow const& row) noexcept;
        // answers the subscription updates in what just arrived, when the setting allows
        void AnswerSubscriptions(_In_ std::vector<midiapp::AssembledSysEx7> const& received) noexcept;
        void RenewMuid() noexcept;
        // this app's MUID now, or the saved one while a saved conversation is shown
        uint32_t ShownMuid() const noexcept;
        bool IsThisApp(_In_ uint32_t muid) const noexcept;
        // the conversation filter
        bool IsHidden(_In_ ci::ConversationRow const& row) const noexcept;
        void ApplyFilter() noexcept;
        void RebuildConversationList() noexcept;
        void RefreshRow(_In_ uint32_t rowNumber) noexcept;
        void RefreshDevices() noexcept;
        void RefreshRequests() noexcept;
        void UpdateCount() noexcept;
        bool SendPayload(_In_ std::vector<uint8_t> const& payload) noexcept;
        void Discover() noexcept;
        void ClearConversation() noexcept;
        Device const* FindDevice(_In_ uint32_t muid) const noexcept;
        Device* FindDevice(_In_ uint32_t muid) noexcept;
        Device const* SelectedDevice() const noexcept;
        std::wstring DeviceName(_In_ uint32_t muid) const;
        std::wstring RowTitle(_In_ ci::ConversationRow const& row) const;
        std::wstring TimeText(_In_ ci::ConversationRow const& row) const;
        uint8_t GroupForSending() const noexcept;
        uint64_t TicksPerMillisecond() const noexcept;
        xaml::UIElement MakeConversationRowContent(_In_ ci::ConversationRow const& row);
        xaml::UIElement MakeDeviceContent(_In_ uint32_t muid);
        controls::ListViewItem MakeRequestItem(_In_ ci::MessageDefinition const& message, _In_ bool offered, _In_opt_ ci::ProfileRequest const* request = nullptr, _In_ std::wstring_view key = {});

        // ---------------------------------------------------------------- CiPageInspector.cpp
        void ShowRow(_In_ uint32_t rowNumber) noexcept;
        void ShowTab() noexcept;
        xaml::UIElement FieldsView(_In_ ci::ConversationRow const& row);
        xaml::UIElement JsonView(_In_ ci::ConversationRow const& row);
        xaml::UIElement SysExView(_In_ ci::ConversationRow const& row);
        xaml::UIElement UmpView(_In_ ci::ConversationRow const& row);
        xaml::UIElement ResourceView(_In_ ci::ConversationRow const& row);
        xaml::UIElement ChunkList(_In_ ci::ConversationRow const& row);
        std::vector<winrt::hstring> ProblemsFor(_In_ ci::ConversationRow const& row) const;
        std::wstring MessageJson(_In_ ci::ConversationMessage const& message) const;
        std::wstring FieldTitle(_In_ ci::FieldDefinition const& field) const;
        std::wstring ValueText(_In_ ci::DecodedMessage const& message, _In_ ci::DecodedField const& field, _Out_ std::wstring& meaning) const;

        // ---------------------------------------------------------------- CiPageForm.cpp
        void ShowForm(_In_ ci::MessageDefinition const* message) noexcept;
        // the form points into the catalog, so it closes before a reload and opens again after
        std::optional<std::wstring> CloseFormForReload() noexcept;
        void ReopenFormAfterReload(_In_ std::optional<std::wstring> const& messageId) noexcept;
        void UpdateFormPreview() noexcept;
        // more than one payload when a Set request has to go in chunks
        bool BuildFormPayloads(_Out_ std::vector<std::vector<uint8_t>>& payloads, _Out_ std::wstring& problem) noexcept;
        void SendForm() noexcept;
        void AskForResourceList(_In_ uint32_t muid) noexcept;
        void UpdateFormResources() noexcept;
        uint8_t NextRequestId() noexcept;
        void SetFormRequestId(_In_ uint8_t requestId) noexcept;
        // a Set request's body: filled in from the last Get of the same resource, and edited as
        // fields or as JSON
        void PrefillSetBody() noexcept;
        void ShowBodyAs(_In_ bool fields) noexcept;
        void BuildBodyFields() noexcept;
        void WriteBodyFromFields() noexcept;
        std::wstring LastGetReplyBody(_In_ uint32_t muid, _In_ std::wstring const& resource, _In_ std::wstring const& resId, _Out_ uint32_t& rowNumber) const;

        // ---------------------------------------------------------------- CiPageProfile.cpp
        // the requests a profile's specification gives go in the list after the plain ones
        void AddProfileRequestItems(_In_ controls::ItemCollection const& items, _In_ winrt::hstring const& previousId, _In_ bool offered, _Inout_ int32_t& selected);
        // opens the form for the message the request sends, filled in as the profile asks
        void ShowProfileRequest(_In_ std::wstring_view key) noexcept;
        void ApplyProfileRequest(_In_ ci::ProfileDefinition const& profile, _In_ ci::ProfileRequest const& request) noexcept;
        // what a device says about its profiles, kept to fill in where and at what level to ask
        void LearnProfiles(_In_ ci::DecodedMessage const& decoded) noexcept;

        // ---------------------------------------------------------------- CiPageExport.cpp
        void CopySelected() noexcept;
        winrt::fire_and_forget SaveConversationAsync();
        void SaveSysEx(_In_ std::vector<uint8_t> const& bytes) noexcept;
        void SaveJson(_In_ std::wstring const& text, _In_ std::wstring const& name) noexcept;
        winrt::fire_and_forget SaveForPatchbayAsync();
        std::wstring ConversationJson() const;
        void LoadExtraCatalogs() noexcept;
        winrt::fire_and_forget OpenConversationAsync();
        bool LoadConversation(_In_ std::wstring const& text, _In_ std::wstring const& name, _Out_ std::wstring& problem) noexcept;
        void BackToLiveConversation() noexcept;
        winrt::fire_and_forget RefreshSysExIdsAsync(_In_ controls::TextBlock status);

        Controls m_controls{};
        Host m_host{};

        // checked after every co_await, since the window can close while a dialog or a download
        // is still going
        std::shared_ptr<bool> m_alive{ std::make_shared<bool>(true) };

        ci::MidiCapabilityInquiryCatalog m_catalog{};
        std::vector<std::wstring> m_extraCatalogFiles{};
        midiapp::MidiSysExIdList m_sysExIds{};
        std::unique_ptr<ci::MidiCapabilityInquiryConversation> m_conversation{};

        midiapp::MidiSystemExclusive7Assembler m_receivedAssembler{};

        std::vector<Device> m_devices{};
        uint32_t m_selectedDeviceMuid{ 0 };

        // one list item per conversation row, by row number less one
        std::vector<controls::ListViewItem> m_rowItems{};
        uint32_t m_selectedRow{ 0 };

        // a field picked on the Fields tab, lit up on the SysEx tab
        std::wstring m_highlightField{};

        bool m_showAsSent{ false };
        bool m_sysExDecimal{ false };
        bool m_sysExWithoutFraming{ false };
        bool m_suppressSelection{ false };

        // dragging a pane's edge
        void InitializeSplitters() noexcept;
        void SetPaneWidth(_In_ bool devices, _In_ double width, _In_ bool save) noexcept;
        void ApplyPaneWidths() noexcept;

        // the widths the customer chose, 0 for the first layout. What's shown is these, made to
        // fit the window as it is now, so a narrower window never pushes a pane off the edge.
        double m_preferredDevicesWidth{ 0 };
        double m_preferredInspectorWidth{ 0 };
        controls::Grid m_dragging{ nullptr };

        // which request groups are open, by position; a group not listed follows whether it's offered
        std::map<int32_t, bool> m_sectionExpanded{};
        std::wstring m_reselectRequestId{};
        double m_dragStartX{ 0 };
        double m_dragStartWidth{ 0 };

        uint64_t m_firstTimestamp{ 0 };
        int64_t m_firstWallTime{ 0 };

        uint8_t m_nextRequestId{ 1 };

        // MUIDs this app had earlier on this device, so its old messages still read "This app"
        std::vector<uint32_t> m_pastMuids{};

        // A saved conversation is being shown. The live one waits here, and what arrives
        // meanwhile is held and added when the customer goes back.
        struct HeldMessage
        {
            ci::MessageDirection Direction{ ci::MessageDirection::Received };
            uint8_t Group{ 0 };
            uint64_t Timestamp{ 0 };
            midiapp::AssembledSysEx7 SysEx{};
        };

        bool m_viewingFile{ false };
        bool m_addingFromFile{ false };
        bool m_fileTruncated{ false };
        uint32_t m_fileMuid{ 0 };
        std::vector<HeldMessage> m_held{};
        bool m_heldOverflowed{ false };
        std::unique_ptr<ci::MidiCapabilityInquiryConversation> m_liveConversation{};
        std::vector<Device> m_liveDevices{};
        uint32_t m_liveSelectedDeviceMuid{ 0 };
        uint64_t m_liveFirstTimestamp{ 0 };
        int64_t m_liveFirstWallTime{ 0 };

        // the request form
        struct Form;
        std::shared_ptr<Form> m_form{};
    };
}
