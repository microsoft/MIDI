// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiPage.h"
#include "CiPageParts.h"
#include "MidiCiPropertyBody.h"
#include "StringResources.h"
#include "ThemeBrushes.h"
#include "resource.h"

namespace res = ::midiexplorer::resources;

namespace midiexplorer
{
    namespace
    {
        // the newest messages are what people look at; a long session can't grow forever
        constexpr size_t MaximumRows{ 5000 };

        uint8_t MessageTypeOf(uint32_t word0) noexcept { return static_cast<uint8_t>(word0 >> 28); }
        uint8_t GroupOf(uint32_t word0) noexcept { return static_cast<uint8_t>((word0 >> 24) & 0x0F); }

        bool IsCapabilityInquiry(std::vector<uint8_t> const& payload) noexcept
        {
            return payload.size() >= 4 && payload[0] == ci::UniversalNonRealTime && payload[2] == ci::SubId1CapabilityInquiry;
        }
    }

    _Use_decl_annotations_
    void CiPage::Initialize(Controls const& controls, Host host) noexcept
    {
        try
        {
            m_controls = controls;
            m_host = std::move(host);

            m_catalog.SetResourceLookup([](std::wstring_view key) { return TryGetString(key); });

            LoadCatalog();
            LoadSysExIds();

            m_conversation = std::make_unique<ci::MidiCapabilityInquiryConversation>(m_catalog);

            m_controls.DiscoverButton.Click([this](auto&&, auto&&) { Discover(); });

            // "SEND A REQUEST", in the design's small capitals
            if (m_controls.RequestsHeader != nullptr)
            {
                m_controls.RequestsHeader.Text(winrt::hstring{ UpperCase(std::wstring{ m_controls.RequestsHeader.Text() }) });
            }
            UpdateAvailability();
            InitializeSplitters();
            m_controls.ClearButton.Click([this](auto&&, auto&&) { ClearConversation(); });
            m_controls.CopyButton.Click([this](auto&&, auto&&) { CopySelected(); });
            m_controls.SaveButton.Click([this](auto&&, auto&&) { SaveConversationAsync(); });
            m_controls.PatchbayButton.Click([this](auto&&, auto&&) { SaveForPatchbayAsync(); });
            m_controls.MonitorButton.Click([this](auto&&, auto&&) { if (m_host.OpenMonitor) m_host.OpenMonitor(); });

            if (m_controls.OpenButton != nullptr)
            {
                m_controls.OpenButton.Click([this](auto&&, auto&&) { OpenConversationAsync(); });
            }

            if (m_controls.HideOtherDiscoveryItem != nullptr)
            {
                m_controls.HideOtherDiscoveryItem.IsChecked(AppSettings::Current().CiHideOtherDiscovery());
                m_controls.HideOtherDiscoveryItem.Click([this](auto&&, auto&&)
                {
                    AppSettings::Current().CiHideOtherDiscovery(m_controls.HideOtherDiscoveryItem.IsChecked());
                    ApplyFilter();
                });
            }

            if (m_controls.ViewingBar != nullptr)
            {
                if (auto const back = m_controls.ViewingBar.ActionButton().try_as<controls::Button>())
                {
                    back.Click([this](auto&&, auto&&) { BackToLiveConversation(); });
                }
            }

            m_controls.DevicesList.SelectionChanged([this](auto&&, auto&&)
            {
                if (m_suppressSelection)
                {
                    return;
                }

                if (auto const item = m_controls.DevicesList.SelectedItem().try_as<controls::ListViewItem>())
                {
                    m_selectedDeviceMuid = winrt::unbox_value_or<uint32_t>(item.Tag(), 0);
                    RefreshRequests();
                }
            });

            m_controls.RequestsList.SelectionChanged([this](auto&&, controls::SelectionChangedEventArgs const& args)
            {
                if (m_suppressSelection)
                {
                    return;
                }

                if (auto const item = m_controls.RequestsList.SelectedItem().try_as<controls::ListViewItem>())
                {
                    auto const id = winrt::unbox_value_or<winrt::hstring>(item.Tag(), L"");

                    // a group's row opens or folds the group, and the request chosen before stays chosen
                    if (std::wstring_view{ id }.starts_with(L"section:"))
                    {
                        auto const section = static_cast<int32_t>(std::wcstol(id.c_str() + 8, nullptr, 10));
                        auto const header = item.Content().try_as<controls::Grid>();
                        auto const chevron = header == nullptr ? nullptr : header.Children().GetAt(0).try_as<controls::FontIcon>();
                        bool const wasExpanded = chevron != nullptr && chevron.Glyph() == L"\uE70D";
                        m_sectionExpanded[section] = !wasExpanded;

                        for (auto const& removed : args.RemovedItems())
                        {
                            if (auto const before = removed.try_as<controls::ListViewItem>())
                            {
                                auto const beforeId = winrt::unbox_value_or<winrt::hstring>(before.Tag(), L"");

                                if (!std::wstring_view{ beforeId }.starts_with(L"section:"))
                                {
                                    m_reselectRequestId = std::wstring{ beforeId };
                                }
                            }
                        }

                        m_controls.RequestsList.DispatcherQueue().TryEnqueue([this]() { RefreshRequests(); });
                        return;
                    }

                    if (!id.empty())
                    {
                        m_suppressSelection = true;
                        m_controls.ConversationList.SelectedIndex(-1);
                        m_suppressSelection = false;

                        if (std::wstring_view{ id }.starts_with(ProfileRequestKeyPrefix))
                        {
                            ShowProfileRequest(std::wstring_view{ id });
                        }
                        else
                        {
                            ShowForm(id == CustomMessageId ? nullptr : m_catalog.FindMessage(std::wstring_view{ id }));
                        }
                    }
                }
            });

            m_controls.ConversationList.SelectionChanged([this](auto&&, auto&&)
            {
                if (m_suppressSelection)
                {
                    return;
                }

                if (auto const item = m_controls.ConversationList.SelectedItem().try_as<controls::ListViewItem>())
                {
                    m_suppressSelection = true;
                    m_controls.RequestsList.SelectedIndex(-1);
                    m_suppressSelection = false;

                    ShowRow(winrt::unbox_value_or<uint32_t>(item.Tag(), 0));
                }
            });

            for (auto const& child : m_controls.InspectorTabs.Children())
            {
                if (auto const tab = child.try_as<controls::RadioButton>())
                {
                    tab.Checked([this](auto&&, auto&&) { ShowTab(); });
                }
            }

            m_controls.CatalogText.Text(res::FormatString(L"CiCatalogSummaryFormat",
                static_cast<int32_t>(m_catalog.Messages().size()),
                static_cast<int32_t>(m_catalog.Resources().size()),
                static_cast<int32_t>(m_catalog.Profiles().size())));

            RefreshDevices();
            RefreshRequests();
            UpdateCount();
            ShowRow(0);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the MIDI-CI page.")
    }

    void CiPage::LoadCatalog() noexcept
    {
        try
        {
            auto const text = LoadResourceText(IDR_MIDI_CI_CATALOG);

            if (!m_catalog.Load(text, L"MidiCiCatalog.json", true))
            {
                MIDIAPP_LOG_INFO(L"The built-in MIDI-CI catalog could not be read.");
            }

            LoadExtraCatalogs();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to load the MIDI-CI catalog.")
    }

    void CiPage::LoadSysExIds() noexcept
    {
        try
        {
            m_sysExIds.Load(LoadResourceText(IDR_MIDI_SYSEX_IDS));

            // a copy refreshed from the MIDI Association is used when it's newer
            midiapp::MidiSysExIdList refreshed{};
            auto const path = RefreshedSysExIdPath();

            if (!path.empty() && std::filesystem::exists(path) && refreshed.Load(ReadUtf8File(path)) && refreshed.Retrieved() > m_sysExIds.Retrieved())
            {
                m_sysExIds = std::move(refreshed);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to load the manufacturer names.")
    }

    // -------------------------------------------------------------------------------- receiving

    _Use_decl_annotations_
    void CiPage::Received(std::span<ReceivedUmp const> messages) noexcept
    {
        try
        {
            std::vector<midiapp::AssembledSysEx7> finished{};

            for (auto const& message : messages)
            {
                if (message.WordCount == 0)
                {
                    continue;
                }

                m_receivedAssembler.Add(std::span<uint32_t const>{ message.Words.data(), message.WordCount }, message.Timestamp, finished);
            }

            auto const group = GroupForSending();
            std::vector<midiapp::AssembledSysEx7> ours{};

            for (auto& sysEx : finished)
            {
                if (sysEx.Group == group && IsCapabilityInquiry(sysEx.Payload) && !sysEx.Packets.empty())
                {
                    AddMessage(ci::MessageDirection::Received, sysEx.Group, sysEx.Packets.front().Timestamp, sysEx);
                    ours.push_back(std::move(sysEx));
                }
            }

            // after the loop, since sending adds to the conversation too
            AnswerSubscriptions(ours);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read what the device sent.")
    }

    _Use_decl_annotations_
    void CiPage::AnswerSubscriptions(std::vector<midiapp::AssembledSysEx7> const& received) noexcept
    {
        try
        {
            auto const muid = m_host.Muid ? m_host.Muid() : 0;

            if (muid == 0 || !AppSettings::Current().CiAnswerSubscriptions())
            {
                return;
            }

            for (auto const& sysEx : received)
            {
                // only Subscribe needs a look
                if (sysEx.Payload.size() < 4 || sysEx.Payload[3] != 0x38)
                {
                    continue;
                }

                auto const decoded = ci::DecodeCapabilityInquiryMessage(m_catalog, sysEx.Payload);
                std::vector<uint8_t> reply{};

                if (ci::BuildSubscriptionReply(m_catalog, decoded, muid, reply))
                {
                    SendPayload(reply);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to answer a subscription update.")
    }

    _Use_decl_annotations_
    void CiPage::SentFromMessagesPage(std::span<uint32_t const> words) noexcept
    {
        try
        {
            midiapp::MidiSystemExclusive7Assembler assembler{};
            std::vector<midiapp::AssembledSysEx7> finished{};
            auto const now = midi2::MidiClock::Now();

            for (size_t i = 0; i < words.size();)
            {
                static constexpr uint8_t WordCounts[16]{ 1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4 };
                auto const count = WordCounts[MessageTypeOf(words[i])];

                if (i + count > words.size())
                {
                    break;
                }

                assembler.Add(words.subspan(i, count), now, finished);
                i += count;
            }

            assembler.Flush(finished);

            for (auto const& sysEx : finished)
            {
                if (IsCapabilityInquiry(sysEx.Payload))
                {
                    AddMessage(ci::MessageDirection::Sent, sysEx.Group, now, sysEx);
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to record what was sent.")
    }

    _Use_decl_annotations_
    void CiPage::AddMessage(ci::MessageDirection direction, uint8_t group, uint64_t timestamp, midiapp::AssembledSysEx7 const& sysEx) noexcept
    {
        try
        {
            // a saved conversation is on screen; the live one gets this when the customer goes back
            if (m_viewingFile && !m_addingFromFile)
            {
                if (m_held.size() < MaximumRows)
                {
                    m_held.push_back(HeldMessage{ direction, group, timestamp, sysEx });
                }
                else
                {
                    m_heldOverflowed = true;
                }

                return;
            }

            if (m_conversation->Rows().size() >= MaximumRows)
            {
                // a file shows its first rows; clearing would lose them and the times they start from
                if (m_addingFromFile)
                {
                    m_fileTruncated = true;
                    return;
                }

                ClearConversation();
            }

            if (m_firstTimestamp == 0)
            {
                m_firstTimestamp = timestamp;
                FILETIME now{};
                ::GetSystemTimePreciseAsFileTime(&now);
                m_firstWallTime = (static_cast<int64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
            }

            std::vector<uint32_t> changed{};
            m_conversation->Add(direction, group, timestamp, sysEx, changed);

            std::sort(changed.begin(), changed.end());
            changed.erase(std::unique(changed.begin(), changed.end()), changed.end());

            for (auto const number : changed)
            {
                if (auto const row = m_conversation->Row(number))
                {
                    LearnFrom(*row);
                }

                RefreshRow(number);
            }

            UpdateCount();

            if (std::find(changed.begin(), changed.end(), m_selectedRow) != changed.end())
            {
                ShowRow(m_selectedRow);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a message to the conversation.")
    }

    _Use_decl_annotations_
    void CiPage::LearnFrom(ci::ConversationRow const& row) noexcept
    {
        try
        {
            auto const first = m_conversation->FirstMessage(row);

            if (first == nullptr || first->Decoded.Definition == nullptr || first->Direction != ci::MessageDirection::Received)
            {
                return;
            }

            auto const& decoded = first->Decoded;
            auto const& id = decoded.Definition->Id;

            if (id == L"DiscoveryReply")
            {
                Device device{};
                device.Muid = decoded.SourceMuid;
                device.Version = decoded.Version;
                device.Categories = static_cast<uint8_t>(decoded.Number(L"categories").value_or(0));
                device.MaxSysEx = static_cast<uint32_t>(decoded.Number(L"maxSysExSize").value_or(0));
                device.Family = static_cast<uint16_t>(decoded.Number(L"family").value_or(0));
                device.Model = static_cast<uint16_t>(decoded.Number(L"model").value_or(0));

                if (auto const value = decoded.Number(L"functionBlock"); value.has_value())
                {
                    device.FunctionBlock = static_cast<uint8_t>(*value);
                }

                if (auto const manufacturer = decoded.Find(L"manufacturer"); manufacturer != nullptr)
                {
                    auto const bytes = decoded.BytesOf(*manufacturer);
                    device.Manufacturer.assign(bytes.begin(), bytes.end());
                }

                auto existing = std::find_if(m_devices.begin(), m_devices.end(), [&](auto const& d) { return d.Muid == device.Muid; });

                if (existing != m_devices.end())
                {
                    device.ModelName = existing->ModelName;
                    device.HasResources = existing->HasResources;
                    device.Resources = existing->Resources;
                    device.Profiles = existing->Profiles;
                    *existing = std::move(device);
                }
                else
                {
                    m_devices.push_back(std::move(device));
                }

                RefreshDevices();
                return;
            }

            if (id == L"ProfileInquiryReply" || id == L"ProfileAddedReport" || id == L"ProfileRemovedReport" || id == L"ProfileEnabledReport" || id == L"ProfileDisabledReport")
            {
                LearnProfiles(decoded);
                return;
            }

            if (id != L"PropertyGetDataInquiryReply" || row.State != ci::RowState::Done || row.Answers == 0)
            {
                return;
            }

            auto const request = m_conversation->Row(row.Answers);
            auto const header = request == nullptr ? nullptr : m_conversation->Header(*request);

            if (header == nullptr)
            {
                return;
            }

            auto const resource = JsonString(header, L"resource");
            auto const device = std::find_if(m_devices.begin(), m_devices.end(), [&](auto const& d) { return d.Muid == decoded.SourceMuid; });

            if (device == m_devices.end())
            {
                return;
            }

            auto const body = ci::DecodePropertyBody(m_conversation->Header(row), m_conversation->JoinedBody(row));

            if (body.Json == nullptr)
            {
                return;
            }

            if (resource == L"DeviceInfo" && body.Json.ValueType() == json::JsonValueType::Object)
            {
                // read with the API's own type, as an app would
                if (auto const info = midi2ci::MidiDeviceInfo::FromJson(body.Json.GetObject()); info != nullptr)
                {
                    device->ModelName = info.Model();
                    RefreshDevices();
                }
            }
            else if (resource == L"ResourceList" && body.Json.ValueType() == json::JsonValueType::Array)
            {
                if (auto const list = midi2ci::MidiResourceList::FromJson(body.Json.GetArray()); list != nullptr)
                {
                    device->Resources.clear();

                    for (auto const& entry : list.Entries())
                    {
                        ResourceInfo info{};
                        info.Name = entry.Resource();
                        info.CanGet = entry.CanGet();
                        info.CanSet = entry.CanSet();
                        info.CanSubscribe = entry.CanSubscribe();
                        info.CanPaginate = entry.CanPaginate();
                        info.RequireResId = entry.RequireResourceId();
                        device->Resources.push_back(std::move(info));
                    }

                    device->HasResources = true;

                    if (m_form)
                    {
                        UpdateFormResources();
                    }
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to learn from a reply.")
    }

    // ------------------------------------------------------------------------------------ lists

    _Use_decl_annotations_
    void CiPage::RefreshRow(uint32_t rowNumber) noexcept
    {
        try
        {
            auto const row = m_conversation->Row(rowNumber);

            if (row == nullptr)
            {
                return;
            }

            auto content = MakeConversationRowContent(*row);

            // a screen reader reads the item, not the grid inside it, so the item's name follows
            // the row as replies arrive
            auto const name = xaml::Automation::AutomationProperties::GetName(content);

            auto const visibility = IsHidden(*row) ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;

            if (rowNumber <= m_rowItems.size() && m_rowItems[rowNumber - 1] != nullptr)
            {
                m_rowItems[rowNumber - 1].Content(content);
                m_rowItems[rowNumber - 1].Visibility(visibility);
                xaml::Automation::AutomationProperties::SetName(m_rowItems[rowNumber - 1], name);
                return;
            }

            controls::ListViewItem item{};
            item.Visibility(visibility);
            item.Tag(winrt::box_value(rowNumber));
            item.Content(content);
            xaml::Automation::AutomationProperties::SetName(item, name);
            item.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
            item.Padding(xaml::ThicknessHelper::FromLengths(8, 0, 8, 0));
            item.MinHeight(30);

            if (m_rowItems.size() < rowNumber)
            {
                m_rowItems.resize(rowNumber);
            }

            m_rowItems[rowNumber - 1] = item;
            m_controls.ConversationList.Items().Append(item);

            if (visibility == xaml::Visibility::Visible)
            {
                m_controls.ConversationList.ScrollIntoView(item);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a conversation row.")
    }

    void CiPage::RefreshDevices() noexcept
    {
        try
        {
            m_suppressSelection = true;

            auto const items = m_controls.DevicesList.Items();
            items.Clear();

            int32_t selected{ -1 };

            int32_t const firstDevice{ 0 };

            for (auto const& device : m_devices)
            {
                controls::ListViewItem item{};
                item.Tag(winrt::box_value(device.Muid));
                item.Content(MakeDeviceContent(device.Muid));
                xaml::Automation::AutomationProperties::SetName(item, winrt::hstring{ DeviceName(device.Muid) });
                item.Padding(xaml::ThicknessHelper::FromLengths(14, 6, 8, 6));

                if (device.Muid == m_selectedDeviceMuid)
                {
                    selected = static_cast<int32_t>(items.Size());
                }

                items.Append(item);
            }

            // this app is a MIDI-CI device too; shown last for reference, it can't be picked
            if (auto const shown = ShownMuid(); shown != 0)
            {
                controls::ListViewItem self{};
                self.Content(MakeDeviceContent(shown));
                self.IsHitTestVisible(false);
                self.IsTabStop(false);
                self.Padding(xaml::ThicknessHelper::FromLengths(14, 6, 8, 6));
                self.Opacity(0.8);
                xaml::Automation::AutomationProperties::SetName(self, winrt::hstring{ DeviceName(shown) });
                items.Append(self);
            }

            if (selected < 0 && !m_devices.empty())
            {
                selected = firstDevice;
                m_selectedDeviceMuid = m_devices.front().Muid;
            }

            m_controls.DevicesList.SelectedIndex(selected);
            m_suppressSelection = false;

            RefreshRequests();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the devices.")

        m_suppressSelection = false;
    }

    void CiPage::RefreshRequests() noexcept
    {
        try
        {
            m_suppressSelection = true;

            auto const previous = m_controls.RequestsList.SelectedItem().try_as<controls::ListViewItem>();
            auto previousId = previous == nullptr ? winrt::hstring{} : winrt::unbox_value_or<winrt::hstring>(previous.Tag(), L"");

            // opening or folding a group asked for the request that was chosen before it
            if (!m_reselectRequestId.empty())
            {
                previousId = winrt::hstring{ m_reselectRequestId };
                m_reselectRequestId.clear();
            }

            auto const items = m_controls.RequestsList.Items();
            items.Clear();

            auto const device = SelectedDevice();

            struct Section { ci::MessageCategory Category; wchar_t const* Key; uint8_t Bit; };
            Section const sections[]
            {
                { ci::MessageCategory::Management, L"CiRequestsManagement", 0 },
                { ci::MessageCategory::PropertyExchange, L"CiRequestsPropertyExchange", 0x08 },
                { ci::MessageCategory::Profiles, L"CiRequestsProfiles", 0x04 },
                { ci::MessageCategory::ProcessInquiry, L"CiRequestsProcessInquiry", 0x10 },
            };

            int32_t selected{ -1 };

            // a group the device didn't offer starts folded; one the customer opened or folded stays that way
            auto expandedFor = [&](int32_t section, bool offered)
            {
                auto const found = m_sectionExpanded.find(section);
                return found != m_sectionExpanded.end() ? found->second : offered;
            };

            int32_t index{ 0 };

            for (auto const& section : sections)
            {
                // a category the device didn't offer can still be asked about, to see what it does
                bool const offered = section.Bit == 0 || device == nullptr || (device->Categories & section.Bit) != 0;
                bool const expanded = expandedFor(index, offered);

                items.Append(MakeRequestSectionHeader(res::GetString(section.Key), offered, expanded, index));
                ++index;

                for (auto const& message : m_catalog.Messages())
                {
                    if (message.Category != section.Category || !message.IsRequest || !expanded)
                    {
                        continue;
                    }

                    auto item = MakeRequestItem(message, offered);

                    if (previousId == message.Id)
                    {
                        selected = static_cast<int32_t>(items.Size());
                    }

                    items.Append(item);
                }

                // what a profile's specification asks for, such as the Piano Profile's details
                if (section.Category == ci::MessageCategory::Profiles && expanded)
                {
                    AddProfileRequestItems(items, previousId, offered, selected);
                }
            }

            // a message the catalog doesn't have, byte by byte
            bool const customExpanded = expandedFor(index, true);
            items.Append(MakeRequestSectionHeader(res::GetString(L"CiRequestCustom"), true, customExpanded, index));

            if (customExpanded)
            {
                controls::ListViewItem custom{};
                custom.Tag(winrt::box_value(winrt::hstring{ CustomMessageId }));
                {
                    controls::StackPanel content{};
                    content.Orientation(controls::Orientation::Horizontal);
                    content.Spacing(10);
                    controls::FontIcon icon{};
                    icon.Glyph(L"\uE943");
                    icon.FontSize(13);
                    icon.Foreground(::midiapp::ThemeBrushes::Current().Get(L"TextFillColorSecondaryBrush"));
                    content.Children().Append(icon);
                    content.Children().Append(MakeLabel(res::GetString(L"CiRequestCustomItem")));
                    custom.Content(content);
                    xaml::Automation::AutomationProperties::SetName(custom, res::GetString(L"CiRequestCustomItem"));
                }
                custom.Padding(xaml::ThicknessHelper::FromLengths(20, 0, 8, 0));
                custom.MinHeight(30);

                if (previousId == CustomMessageId)
                {
                    selected = static_cast<int32_t>(items.Size());
                }

                items.Append(custom);
            }

            m_controls.RequestsList.SelectedIndex(selected);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the requests.")

        m_suppressSelection = false;
    }

    void CiPage::UpdateCount() noexcept
    {
        try
        {
            int32_t hidden{ 0 };

            for (auto const& row : m_conversation->Rows())
            {
                hidden += IsHidden(row) ? 1 : 0;
            }

            auto const count = static_cast<int32_t>(m_conversation->Messages().size());
            m_controls.CountText.Text(hidden > 0 ? res::FormatString(L"CiMessageCountHiddenFormat", count, hidden) : res::FormatString(L"CiMessageCountFormat", count));

            bool const any = !m_conversation->Rows().empty();
            m_controls.ClearButton.IsEnabled(any && !m_viewingFile);
            m_controls.SaveButton.IsEnabled(any);
            m_controls.CopyButton.IsEnabled(m_selectedRow != 0);
            m_controls.PatchbayButton.IsEnabled(!m_devices.empty());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the message count.")
    }

    // ---------------------------------------------------------------------------------- sending

    _Use_decl_annotations_
    bool CiPage::SendPayload(std::vector<uint8_t> const& payload) noexcept
    {
        try
        {
            auto const group = GroupForSending();

            if (m_host.GroupIndex() < 0 || payload.empty())
            {
                return false;
            }

            // the API packs the SysEx, so these are the packets any app would send
            auto const packets = midi2ci::MidiCapabilityInquiryMessageBuilder::BuildFromSystemExclusiveData(
                midi2::MidiClock::TimestampConstantSendImmediately(), midi2::MidiGroup{ group }, winrt::single_threaded_vector<uint8_t>(std::vector<uint8_t>{ payload }));

            if (packets == nullptr || packets.Size() == 0)
            {
                return false;
            }

            std::vector<uint32_t> words{};
            midiapp::AssembledSysEx7 sysEx{};
            sysEx.Group = group;
            sysEx.Payload = payload;
            sysEx.Complete = true;

            auto const now = midi2::MidiClock::Now();

            for (auto const& packet : packets)
            {
                words.push_back(packet.Word0());
                words.push_back(packet.Word1());
                sysEx.Packets.push_back(midiapp::SysEx7Packet{ packet.Word0(), packet.Word1(), now });
            }

            if (!m_host.SendWords || !m_host.SendWords(words))
            {
                return false;
            }

            AddMessage(ci::MessageDirection::Sent, group, now, sysEx);
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to send the MIDI-CI message.")

        return false;
    }

    void CiPage::Discover() noexcept
    {
        try
        {
            auto const message = m_catalog.FindMessage(L"Discovery");
            auto const muid = m_host.Muid ? m_host.Muid() : 0;

            if (message == nullptr || muid == 0)
            {
                return;
            }

            ci::FieldValues values{};
            values[L"manufacturer"].Bytes = std::vector<uint8_t>{ MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1, MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2, MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3 };
            values[L"family"].Number = MIDI_DEVICE_FAMILY_WINDOWS_11;
            values[L"model"].Number = MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_EXPLORER;
            values[L"softwareRevision"].Bytes = std::vector<uint8_t>{ 1, 0, 0, 0 };
            values[L"maxSysExSize"].Number = ExplorerReceivableSysExSize;

            ci::EncodeHeader header{};
            header.DeviceId = ci::DeviceIdFunctionBlock;
            header.Version = 2;
            header.SourceMuid = muid;
            header.DestinationMuid = ci::BroadcastMuid;

            std::vector<uint8_t> payload{};
            std::vector<ci::EncodeProblem> problems{};
            ci::EncodeCapabilityInquiryMessage(m_catalog, *message, header, values, payload, problems);

            SendPayload(payload);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to send Discovery.")
    }

    void CiPage::DeviceChanged() noexcept
    {
        try
        {
            // the live conversation is for the device that was chosen, so what was held is dropped
            if (m_viewingFile)
            {
                m_held.clear();
                BackToLiveConversation();
            }

            m_pastMuids.clear();
            m_receivedAssembler.Reset();
            m_devices.clear();
            m_selectedDeviceMuid = 0;
            ClearConversation();
            RefreshDevices();
            UpdateAvailability();

            // an open form was built for the old device, or for none; build it again for this one
            ReopenFormAfterReload(CloseFormForReload());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start again for a new device.")
    }

    // ---------------------------------------------------------------------------- pane widths

    namespace
    {
        constexpr double DefaultDevicesWidth{ 320 };
        constexpr double MinimumDevicesWidth{ 240 };
        // the fixed columns (number, time, arrow, from or to, result) take about 430, and the message name needs room too
        constexpr double MinimumConversationWidth{ 560 };
        constexpr double MinimumInspectorWidth{ 380 };

        void ShowSplitterLine(controls::Grid const& splitter, bool on)
        {
            if (splitter != nullptr && splitter.Children().Size() > 0)
            {
                splitter.Children().GetAt(0).Opacity(on ? 1.0 : 0.0);
            }
        }
    }

    void CiPage::InitializeSplitters() noexcept
    {
        try
        {
            auto const grid = m_controls.Root.try_as<controls::Grid>();

            if (grid == nullptr || m_controls.DevicesSplitter == nullptr || m_controls.InspectorSplitter == nullptr)
            {
                return;
            }

            // the widths from last time, if any, fitted to the window whenever its size changes
            m_preferredDevicesWidth = AppSettings::Current().CiDevicesWidth();
            m_preferredInspectorWidth = AppSettings::Current().CiInspectorWidth();
            grid.SizeChanged([this](auto&&, auto&&) { ApplyPaneWidths(); });

            // the grid may already be too wide for a narrower window, and then its own size doesn't
            // change; the window's does
            grid.Loaded([this](auto&&, auto&&)
            {
                if (auto const xamlRoot = m_controls.Root.XamlRoot())
                {
                    xamlRoot.Changed([this](auto&&, auto&&) { ApplyPaneWidths(); });
                }

                ApplyPaneWidths();
            });
            ApplyPaneWidths();

            for (auto const& splitter : { m_controls.DevicesSplitter, m_controls.InspectorSplitter })
            {
                bool const devices = splitter == m_controls.DevicesSplitter;

                if (auto const element = splitter.try_as<xaml::IUIElementProtected>())
                {
                    element.ProtectedCursor(winrt::Microsoft::UI::Input::InputSystemCursor::Create(winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast));
                }

                xaml::Automation::AutomationProperties::SetHelpText(splitter, res::GetString(L"CiSplitterHelp"));

                splitter.PointerEntered([](foundation::IInspectable const& sender, auto&&) { ShowSplitterLine(sender.try_as<controls::Grid>(), true); });
                splitter.PointerExited([this](foundation::IInspectable const& sender, auto&&)
                {
                    auto const self = sender.try_as<controls::Grid>();

                    if (self != nullptr && self != m_dragging && self.FocusState() == xaml::FocusState::Unfocused)
                    {
                        ShowSplitterLine(self, false);
                    }
                });
                splitter.GotFocus([](foundation::IInspectable const& sender, auto&&) { ShowSplitterLine(sender.try_as<controls::Grid>(), true); });
                splitter.LostFocus([](foundation::IInspectable const& sender, auto&&) { ShowSplitterLine(sender.try_as<controls::Grid>(), false); });

                splitter.PointerPressed([this, devices](foundation::IInspectable const& sender, winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args)
                {
                    try
                    {
                        auto const self = sender.as<controls::Grid>();
                        auto const root = m_controls.Root.as<controls::Grid>();
                        m_dragging = self;
                        m_dragStartX = args.GetCurrentPoint(root).Position().X;
                        m_dragStartWidth = root.ColumnDefinitions().GetAt(devices ? 0 : 2).ActualWidth();
                        self.CapturePointer(args.Pointer());
                        args.Handled(true);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to start dragging a pane edge.")
                });

                splitter.PointerMoved([this, devices](foundation::IInspectable const& sender, winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args)
                {
                    try
                    {
                        if (m_dragging == nullptr || m_dragging != sender.as<controls::Grid>())
                        {
                            return;
                        }

                        auto const x = args.GetCurrentPoint(m_controls.Root).Position().X;
                        auto const moved = x - m_dragStartX;
                        SetPaneWidth(devices, devices ? m_dragStartWidth + moved : m_dragStartWidth - moved, false);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to drag a pane edge.")
                });

                auto finish = [this, devices](foundation::IInspectable const& sender)
                {
                    if (m_dragging == nullptr)
                    {
                        return;
                    }

                    auto const self = sender.try_as<controls::Grid>();
                    m_dragging = nullptr;

                    if (self != nullptr)
                    {
                        self.ReleasePointerCaptures();
                        ShowSplitterLine(self, self.FocusState() != xaml::FocusState::Unfocused);
                    }

                    auto const root = m_controls.Root.as<controls::Grid>();
                    SetPaneWidth(devices, root.ColumnDefinitions().GetAt(devices ? 0 : 2).ActualWidth(), true);
                };

                splitter.PointerReleased([finish](foundation::IInspectable const& sender, auto&&) { finish(sender); });
                splitter.PointerCaptureLost([finish](foundation::IInspectable const& sender, auto&&) { finish(sender); });

                // a double click puts the pane back to its first width
                splitter.DoubleTapped([this, devices](auto&&, winrt::Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const& args)
                {
                    SetPaneWidth(devices, 0, true);
                    args.Handled(true);
                });

                // Left and Right move it ten pixels, or one with Shift
                splitter.KeyDown([this, devices](auto&&, winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args)
                {
                    using winrt::Windows::System::VirtualKey;

                    if (args.Key() != VirtualKey::Left && args.Key() != VirtualKey::Right)
                    {
                        return;
                    }

                    auto const root = m_controls.Root.as<controls::Grid>();
                    auto const step = (::GetKeyState(VK_SHIFT) & 0x8000) != 0 ? 1.0 : 10.0;
                    auto const width = root.ColumnDefinitions().GetAt(devices ? 0 : 2).ActualWidth();
                    bool const wider = (args.Key() == VirtualKey::Right) == devices;
                    SetPaneWidth(devices, width + (wider ? step : -step), true);
                    args.Handled(true);
                });
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the pane edges.")
    }

    _Use_decl_annotations_
    void CiPage::SetPaneWidth(bool devices, double width, bool save) noexcept
    {
        try
        {
            auto const root = m_controls.Root.as<controls::Grid>();
            auto const columns = root.ColumnDefinitions();
            auto const spacing = root.ColumnSpacing() * 2;
            auto const margin = root.Margin();
            auto const total = root.XamlRoot() != nullptr ? root.XamlRoot().Size().Width - margin.Left - margin.Right : root.ActualWidth();

            // a drag can't go past what fits now; 0 goes back to the first layout
            if (devices)
            {
                auto const inspector = m_preferredInspectorWidth > 0 ? columns.GetAt(2).ActualWidth() : MinimumInspectorWidth;
                m_preferredDevicesWidth = width <= 0 ? 0 : std::clamp(width, MinimumDevicesWidth, std::max(MinimumDevicesWidth, total - spacing - MinimumConversationWidth - inspector));
            }
            else
            {
                m_preferredInspectorWidth = width <= 0 ? 0 : std::clamp(width, MinimumInspectorWidth, std::max(MinimumInspectorWidth, total - spacing - MinimumConversationWidth - columns.GetAt(0).ActualWidth()));
            }

            ApplyPaneWidths();

            if (save)
            {
                if (devices)
                {
                    AppSettings::Current().CiDevicesWidth(static_cast<uint32_t>(std::round(m_preferredDevicesWidth)));
                }
                else
                {
                    AppSettings::Current().CiInspectorWidth(static_cast<uint32_t>(std::round(m_preferredInspectorWidth)));
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change a pane's width.")
    }

    void CiPage::ApplyPaneWidths() noexcept
    {
        try
        {
            auto const root = m_controls.Root.try_as<controls::Grid>();

            if (root == nullptr)
            {
                return;
            }

            // the window's width, not the grid's: a grid wider than its window reports its own
            // overflowing width, and fitting to that would fit nothing
            auto const columns = root.ColumnDefinitions();
            auto const margin = root.Margin();
            auto const total = root.XamlRoot() != nullptr ? root.XamlRoot().Size().Width - margin.Left - margin.Right : root.ActualWidth();
            auto const room = total - root.ColumnSpacing() * 2 - MinimumConversationWidth;

            // the devices pane first, leaving the inspector at least its smallest width
            auto devices = m_preferredDevicesWidth > 0 ? m_preferredDevicesWidth : DefaultDevicesWidth;

            if (total > 0)
            {
                devices = std::clamp(devices, MinimumDevicesWidth, std::max(MinimumDevicesWidth, room - MinimumInspectorWidth));
            }

            columns.GetAt(0).Width(xaml::GridLengthHelper::FromPixels(std::round(devices)));

            if (m_preferredInspectorWidth <= 0)
            {
                // sharing the room with the conversation, as at first
                columns.GetAt(1).Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                columns.GetAt(2).Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                return;
            }

            auto inspector = m_preferredInspectorWidth;

            if (total > 0)
            {
                inspector = std::clamp(inspector, MinimumInspectorWidth, std::max(MinimumInspectorWidth, room - devices));
            }

            columns.GetAt(1).Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            columns.GetAt(2).Width(xaml::GridLengthHelper::FromPixels(std::round(inspector)));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fit the panes to the window.")
    }

    void CiPage::UpdateAvailability() noexcept
    {
        try
        {
            // nothing can be sent until a device is open
            // nor while a saved conversation is shown, since what's sent wouldn't appear in it
            bool const open = m_host.Muid && m_host.Muid() != 0 && !m_viewingFile;
            m_controls.DiscoverButton.IsEnabled(open);
            m_controls.RequestsList.IsEnabled(open);

            if (m_form)
            {
                UpdateFormPreview();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update what can be sent.")
    }

    void CiPage::ClearConversation() noexcept
    {
        try
        {
            m_conversation = std::make_unique<ci::MidiCapabilityInquiryConversation>(m_catalog);
            m_rowItems.clear();
            m_controls.ConversationList.Items().Clear();
            m_firstTimestamp = 0;

            if (!m_form)
            {
                ShowRow(0);
            }

            UpdateCount();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to clear the conversation.")
    }

    void CiPage::Tick() noexcept
    {
        try
        {
            // a saved conversation's requests were closed when it was opened
            if (m_viewingFile || !m_conversation)
            {
                return;
            }

            auto const timeoutTicks = static_cast<uint64_t>(AppSettings::Current().CiReplyTimeoutMilliseconds()) * TicksPerMillisecond();

            std::vector<uint32_t> changed{};
            m_conversation->Expire(midi2::MidiClock::Now(), timeoutTicks, changed);

            for (auto const number : changed)
            {
                RefreshRow(number);
            }

            if (std::find(changed.begin(), changed.end(), m_selectedRow) != changed.end())
            {
                ShowRow(m_selectedRow);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to time out requests.")
    }

    // ---------------------------------------------------------------------------------- helpers

    _Use_decl_annotations_
    CiPage::Device const* CiPage::FindDevice(uint32_t muid) const noexcept
    {
        auto const found = std::find_if(m_devices.begin(), m_devices.end(), [&](auto const& d) { return d.Muid == muid; });
        return found == m_devices.end() ? nullptr : &*found;
    }

    _Use_decl_annotations_
    CiPage::Device* CiPage::FindDevice(uint32_t muid) noexcept
    {
        auto const found = std::find_if(m_devices.begin(), m_devices.end(), [&](auto const& d) { return d.Muid == muid; });
        return found == m_devices.end() ? nullptr : &*found;
    }

    CiPage::Device const* CiPage::SelectedDevice() const noexcept
    {
        return FindDevice(m_selectedDeviceMuid);
    }

    _Use_decl_annotations_
    std::wstring CiPage::DeviceName(uint32_t muid) const
    {
        if (muid == ci::BroadcastMuid)
        {
            return std::wstring{ res::GetString(L"CiEveryone") };
        }

        if (IsThisApp(muid))
        {
            return std::wstring{ res::GetString(L"CiThisApp") };
        }

        if (auto const device = FindDevice(muid))
        {
            if (!device->ModelName.empty())
            {
                return device->ModelName;
            }

            auto const maker = m_sysExIds.NameFor(device->Manufacturer);

            if (!maker.empty())
            {
                return std::wstring{ res::FormatString(L"CiDeviceMakerModelFormat", maker, static_cast<int32_t>(device->Model)) };
            }
        }

        return ci::MuidText(muid);
    }

    _Use_decl_annotations_
    std::wstring CiPage::RowTitle(ci::ConversationRow const& row) const
    {
        auto const first = m_conversation->FirstMessage(row);

        if (first == nullptr)
        {
            return {};
        }

        auto const definition = first->Decoded.Definition;

        if (definition == nullptr)
        {
            return std::wstring{ res::FormatString(L"CiUnknownMessageFormat", std::format(L"0x{:02X}", first->Decoded.SubId2)) };
        }

        auto title = m_catalog.Title(definition->Title, definition->TitleResource);

        // a Property Exchange message is named for its resource
        if (definition->Category == ci::MessageCategory::PropertyExchange)
        {
            auto header = m_conversation->Header(row);

            if (header == nullptr && row.Answers != 0)
            {
                if (auto const request = m_conversation->Row(row.Answers))
                {
                    header = m_conversation->Header(*request);
                }
            }

            // a reply's header has only its status, so the name comes from the request it answers
            if ((header == nullptr || !header.HasKey(L"resource")) && row.Answers != 0)
            {
                if (auto const request = m_conversation->Row(row.Answers))
                {
                    header = m_conversation->Header(*request);
                }
            }

            if (auto const resource = JsonString(header, L"resource"); !resource.empty())
            {
                // "Reply: ProgramList" says it all; the request keeps its verb, "Get a property: ProgramList"
                if (row.Kind == ci::RowKind::Reply)
                {
                    return std::wstring{ res::FormatString(L"CiReplyResourceFormat", resource) };
                }

                title += L": ";
                title += resource;
            }
        }

        return title;
    }

    _Use_decl_annotations_
    std::wstring CiPage::TimeText(ci::ConversationRow const& row) const
    {
        // a reply shows how long it took; anything else, the time of day
        if (row.Answers != 0)
        {
            if (auto const request = m_conversation->Row(row.Answers); request != nullptr && row.FirstTimestamp >= request->FirstTimestamp)
            {
                auto const milliseconds = static_cast<double>(row.FirstTimestamp - request->FirstTimestamp) / static_cast<double>(TicksPerMillisecond());
                return std::wstring{ res::FormatString(L"CiReplyAfterFormat", std::format(L"{:.1f}", milliseconds)) };
            }
        }

        auto const ticksPer100ns = static_cast<double>(TicksPerMillisecond()) / 10000.0;
        auto const offset = row.FirstTimestamp >= m_firstTimestamp ? static_cast<int64_t>((row.FirstTimestamp - m_firstTimestamp) / ticksPer100ns) : 0;
        auto const fileTime = m_firstWallTime + offset;

        FILETIME utc{ static_cast<DWORD>(fileTime & 0xFFFFFFFF), static_cast<DWORD>(fileTime >> 32) };
        FILETIME local{};
        SYSTEMTIME time{};

        if (!::FileTimeToLocalFileTime(&utc, &local) || !::FileTimeToSystemTime(&local, &time))
        {
            return {};
        }

        return std::format(L"{:02}:{:02}:{:02}.{:03}", time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);
    }

    uint8_t CiPage::GroupForSending() const noexcept
    {
        auto const group = m_host.GroupIndex ? m_host.GroupIndex() : -1;
        return static_cast<uint8_t>(std::clamp(group, 0, 15));
    }

    uint64_t CiPage::TicksPerMillisecond() const noexcept
    {
        static uint64_t const ticks = std::max<uint64_t>(midi2::MidiClock::TimestampFrequency() / 1000, 1);
        return ticks;
    }

    uint32_t CiPage::ShownMuid() const noexcept
    {
        if (m_viewingFile)
        {
            return m_fileMuid;
        }

        return m_host.Muid ? m_host.Muid() : 0;
    }

    _Use_decl_annotations_
    bool CiPage::IsThisApp(uint32_t muid) const noexcept
    {
        if (muid == 0 || muid == ci::BroadcastMuid)
        {
            return false;
        }

        if (m_viewingFile)
        {
            return muid == m_fileMuid;
        }

        return muid == ShownMuid() || std::find(m_pastMuids.begin(), m_pastMuids.end(), muid) != m_pastMuids.end();
    }

    _Use_decl_annotations_
    bool CiPage::IsHidden(ci::ConversationRow const& row) const noexcept
    {
        if (!AppSettings::Current().CiHideOtherDiscovery())
        {
            return false;
        }

        auto const first = m_conversation->FirstMessage(row);

        if (first == nullptr || first->Decoded.Definition == nullptr || first->Direction != ci::MessageDirection::Received)
        {
            return false;
        }

        // another app asking who's there, and the answers it got; this app's own Discovery stays
        auto const& id = first->Decoded.Definition->Id;
        return id == L"Discovery" || (id == L"DiscoveryReply" && !IsThisApp(first->Decoded.DestinationMuid));
    }

    void CiPage::ApplyFilter() noexcept
    {
        try
        {
            for (auto const& row : m_conversation->Rows())
            {
                if (row.Number <= m_rowItems.size() && m_rowItems[row.Number - 1] != nullptr)
                {
                    m_rowItems[row.Number - 1].Visibility(IsHidden(row) ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                }
            }

            UpdateCount();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to filter the conversation.")
    }

    void CiPage::RebuildConversationList() noexcept
    {
        try
        {
            m_suppressSelection = true;
            m_rowItems.clear();
            m_controls.ConversationList.Items().Clear();
            m_suppressSelection = false;

            for (auto const& row : m_conversation->Rows())
            {
                RefreshRow(row.Number);
            }

            m_selectedRow = 0;

            if (!m_form)
            {
                ShowRow(0);
            }

            UpdateCount();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the conversation.")

        m_suppressSelection = false;
    }

    _Use_decl_annotations_
    void CiPage::MuidReplaced(uint32_t oldMuid) noexcept
    {
        try
        {
            if (oldMuid != 0 && std::find(m_pastMuids.begin(), m_pastMuids.end(), oldMuid) == m_pastMuids.end())
            {
                m_pastMuids.push_back(oldMuid);
            }

            if (m_viewingFile)
            {
                return;
            }

            // the list shows this app's MUID, and the form's preview sends from it
            RefreshDevices();

            if (m_form)
            {
                UpdateFormPreview();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show this app's new MUID.")
    }

    void CiPage::RenewMuid() noexcept
    {
        try
        {
            auto const before = m_host.Muid ? m_host.Muid() : 0;

            if (m_viewingFile || !m_host.RenewMuid || !m_host.RenewMuid())
            {
                return;
            }

            if (before != 0 && std::find(m_pastMuids.begin(), m_pastMuids.end(), before) == m_pastMuids.end())
            {
                m_pastMuids.push_back(before);
            }

            // devices forget the old MUID, so they're asked again who they are
            RefreshDevices();

            if (m_form)
            {
                UpdateFormPreview();
            }

            Discover();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to take a new MUID.")
    }

    std::vector<std::pair<std::wstring, std::wstring>> CiPage::InsertChoices() const
    {
        std::vector<std::pair<std::wstring, std::wstring>> choices{};

        // in the same order as the page's request list
        for (auto const category : { ci::MessageCategory::Management, ci::MessageCategory::PropertyExchange, ci::MessageCategory::Profiles, ci::MessageCategory::ProcessInquiry })
        {
            for (auto const& message : m_catalog.Messages())
            {
                if (message.IsRequest && message.Category == category)
                {
                    choices.emplace_back(message.Id, m_catalog.Title(message.Title, message.TitleResource));
                }
            }
        }

        return choices;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> CiPage::DefaultPayload(std::wstring_view id) noexcept
    {
        try
        {
            auto const message = m_catalog.FindMessage(id);

            if (message == nullptr)
            {
                return {};
            }

            auto const device = SelectedDevice();

            ci::EncodeHeader header{};
            header.DeviceId = message->AllowsFunctionBlock ? ci::DeviceIdFunctionBlock : ci::DeviceIdGroup;
            header.Version = device != nullptr && device->Version == 1 ? 1 : 2;
            header.SourceMuid = m_host.Muid ? m_host.Muid() : 0;
            header.DestinationMuid = device == nullptr || message->Id == L"Discovery" ? ci::BroadcastMuid : device->Muid;

            ci::FieldValues values{};

            if (message->Id == L"Discovery")
            {
                values[L"manufacturer"].Bytes = std::vector<uint8_t>{ MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1, MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2, MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3 };
                values[L"family"].Number = MIDI_DEVICE_FAMILY_WINDOWS_11;
                values[L"model"].Number = MIDI_DEVICE_FAMILY_MODEL_NUMBER_MIDI_EXPLORER;
                values[L"softwareRevision"].Bytes = std::vector<uint8_t>{ 1, 0, 0, 0 };
                values[L"maxSysExSize"].Number = ExplorerReceivableSysExSize;
            }
            else if (message->Form == L"propertyExchange")
            {
                json::JsonObject request{};

                if (message->Id == L"PropertySubscriptionInquiry")
                {
                    request.Insert(L"command", json::JsonValue::CreateStringValue(L"start"));
                }

                request.Insert(L"resource", json::JsonValue::CreateStringValue(L"DeviceInfo"));

                values[L"requestId"].Number = m_nextRequestId;
                values[L"header"].Bytes = ci::ToAsciiJson(std::wstring{ request.Stringify() });
                values[L"chunkCount"].Number = 1;
                values[L"chunkNumber"].Number = 1;
                values[L"body"].Bytes = std::vector<uint8_t>{};
            }

            // anything else takes the catalog's defaults, or zero, ready to change by hand
            std::vector<uint8_t> payload{};
            std::vector<ci::EncodeProblem> problems{};
            ci::EncodeCapabilityInquiryMessage(m_catalog, *message, header, values, payload, problems);
            return payload;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build a MIDI-CI message to insert.")

        return {};
    }

    _Use_decl_annotations_
    std::wstring CiPage::Describe(std::span<uint8_t const> payload) const noexcept
    {
        try
        {
            if (payload.size() < 4 || payload[0] != ci::UniversalNonRealTime || payload[2] != ci::SubId1CapabilityInquiry)
            {
                return {};
            }

            auto const decoded = ci::DecodeCapabilityInquiryMessage(m_catalog, payload);
            auto const title = decoded.Definition == nullptr
                ? std::wstring{ res::FormatString(L"CiUnknownMessageFormat", std::format(L"0x{:02X}", decoded.SubId2)) }
                : m_catalog.Title(decoded.Definition->Title, decoded.Definition->TitleResource);

            return std::wstring{ res::FormatString(L"CiRepliesDescriptionFormat", title, DeviceName(decoded.SourceMuid), DeviceName(decoded.DestinationMuid)) };
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    void CiPage::SelectMessage(std::span<uint8_t const> payload) noexcept
    {
        try
        {
            auto const& messages = m_conversation->Messages();

            for (auto message = messages.rbegin(); message != messages.rend(); ++message)
            {
                if (message->Decoded.Payload.size() == payload.size() && std::equal(payload.begin(), payload.end(), message->Decoded.Payload.begin()))
                {
                    if (message->Row > 0 && message->Row <= m_rowItems.size() && m_rowItems[message->Row - 1] != nullptr)
                    {
                        m_controls.ConversationList.SelectedItem(m_rowItems[message->Row - 1]);
                        m_controls.ConversationList.ScrollIntoView(m_rowItems[message->Row - 1]);
                    }

                    return;
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to select the message.")
    }
}
