// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What MIDI Explorer adds to the Scratch Pad it grew from: one connection that stays open on the
// chosen device, the switch between the Messages and MIDI-CI pages, and the Replies list under the
// editor.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"

#include "CiPageParts.h"
#include "MonitorLauncher.h"
#include "MidiCiProgramListQuery.h"
#include "StringResources.h"
#include "UmpDescriber.h"

namespace native = ::midiexplorer;
namespace res = ::midiexplorer::resources;

namespace winrt::midiexplorer::implementation
{
    namespace
    {
        // Replies is a short list of what just came back, not a second MIDI Monitor
        constexpr uint32_t MaximumReplies{ 500 };

        constexpr uint8_t MessageTypeOf(uint32_t word0) noexcept { return static_cast<uint8_t>(word0 >> 28); }
        constexpr uint8_t GroupOf(uint32_t word0) noexcept { return static_cast<uint8_t>((word0 >> 24) & 0x0F); }

        midiapp::UmpDescriptionLabels const& DescriptionLabels()
        {
            static midiapp::UmpDescriptionLabels const labels
            {
                res::GetString(L"DecodeLabelNote"),
                res::GetString(L"DecodeLabelVelocity"),
                res::GetString(L"DecodeLabelPressure"),
                res::GetString(L"DecodeLabelController"),
                res::GetString(L"DecodeLabelValue"),
                res::GetString(L"DecodeLabelProgram"),
                res::GetString(L"DecodeLabelBank"),
                res::GetString(L"DecodeLabelBend"),
                res::GetString(L"DecodeLabelIndex"),
                res::GetString(L"DecodeLabelBytes"),
                res::GetString(L"DecodeLabelStatus"),
                res::GetString(L"DecodeLabelSong"),
                res::GetString(L"DecodeLabelPosition"),
                res::GetString(L"DecodeLabelFrame"),
                res::GetString(L"DecodeLabelAttribute"),
                res::GetString(L"DecodeLabelText"),
                res::GetString(L"DecodeLabelName"),
                res::GetString(L"DecodeLabelTicks"),
                res::GetString(L"DecodeLabelTempo"),
                res::GetString(L"DecodeLabelStreamId"),
                res::GetString(L"DecodeLabelFunctionBlock"),
                res::GetString(L"DecodeLabelForm"),
                res::GetString(L"DecodeLabelTimeSignature"),
                res::GetString(L"DecodeLabelKeySignature"),
                res::GetString(L"DecodeLabelPerNote"),
                res::GetString(L"DecodeLabelOptions"),
                res::GetString(L"DecodeLabelNoteOffValue"),
                res::GetString(L"DecodeTimeSignatureNonStandardFormat")
            };

            return labels;
        }
    }

    void MainWindow::InitializeExplorer() noexcept
    {
        try
        {
            ::midiexplorer::CiPage::Controls controls{};
            controls.Root = CiPageRoot();
            controls.Pages = ExplorerPages();
            controls.DiscoverButton = CiDiscoverButton();
            controls.DevicesList = CiDevicesList();
            controls.RequestsList = CiRequestsList();
            controls.CatalogText = CiCatalogText();
            controls.ConversationList = CiConversationList();
            controls.CountText = CiCountText();
            controls.ClearButton = CiClearButton();
            controls.CopyButton = CiCopyButton();
            controls.SaveButton = CiSaveButton();
            controls.PatchbayButton = CiPatchbayButton();
            controls.MonitorButton = CiMonitorButton();
            controls.InspectorDirection = CiInspectorDirection();
            controls.InspectorTitle = CiInspectorTitle();
            controls.InspectorSubtitle = CiInspectorSubtitle();
            controls.InspectorChips = CiInspectorChips();
            controls.InspectorTabs = CiInspectorTabs();
            controls.RequestsHeader = CiRequestsHeader();
            controls.DevicesSplitter = CiDevicesSplitter();
            controls.InspectorSplitter = CiInspectorSplitter();
            controls.InspectorContent = CiInspectorContent();
            controls.FormHost = CiFormHost();
            controls.OpenButton = CiOpenButton();
            controls.HideOtherDiscoveryItem = CiHideOtherDiscoveryItem();
            controls.ViewingBar = CiViewingBar();

            ::midiexplorer::CiPage::Host host{};
            auto weak = get_weak();

            host.SendWords = [weak](std::span<uint32_t const> words)
            {
                auto strong = weak.get();
                return strong != nullptr && strong->m_link.SendWords(words);
            };

            host.Muid = [weak]() -> uint32_t
            {
                auto strong = weak.get();
                return strong == nullptr ? 0 : strong->m_link.Muid();
            };

            host.RenewMuid = [weak]()
            {
                auto strong = weak.get();
                return strong != nullptr && strong->m_link.RenewMuid();
            };

            host.GroupIndex = [weak]() -> int32_t
            {
                auto strong = weak.get();
                return strong == nullptr ? -1 : static_cast<int32_t>(strong->SelectedGroupNumber()) - 1;
            };

            host.EndpointName = [weak]() -> winrt::hstring
            {
                auto strong = weak.get();

                if (strong != nullptr)
                {
                    if (auto const choice = strong->EndpointComboBox().SelectedItem().try_as<appshared::EndpointChoice>())
                    {
                        return choice.DisplayName();
                    }
                }

                return {};
            };

            host.EditOnMessagesPage = [weak](std::wstring const& text, bool umpWords)
            {
                if (auto strong = weak.get())
                {
                    strong->EditOnMessagesPage(text, umpWords);
                }
            };

            host.OpenMonitor = [weak]()
            {
                if (auto strong = weak.get())
                {
                    strong->OpenMonitorForSelection();
                }
            };

            host.WindowHandle = [weak]() -> HWND
            {
                auto strong = weak.get();
                return strong == nullptr ? nullptr : strong->m_chrome.WindowHandle();
            };

            // shared MIDI-CI code can't reach this app's trace provider, so it reports here
            midiapp::SetMidiCiErrorHandler([](std::wstring_view message, winrt::hresult code)
            {
                TraceLoggingWrite(
                    MIDIAPP_TELEMETRY_PROVIDER::Provider(),
                    MIDIAPP_TRACE_EVENT_ERROR,
                    TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                    TraceLoggingCountedWideString(message.data(), static_cast<ULONG>(message.size()), MIDIAPP_TRACE_MESSAGE_FIELD),
                    TraceLoggingHResult(static_cast<HRESULT>(code), MIDIAPP_TRACE_HRESULT_FIELD));
            });

            m_ciPage = std::make_unique<::midiexplorer::CiPage>();
            m_ciPage->Initialize(controls, std::move(host));
            FillCiInsertChoices();

            m_link.OnMuidReplaced([weak](uint32_t oldMuid)
            {
                if (auto strong = weak.get(); strong != nullptr && strong->m_ciPage)
                {
                    strong->m_ciPage->MuidReplaced(oldMuid);
                }
            });

            CiBuilderButton().Click([weak](auto&&, auto&&)
            {
                if (auto strong = weak.get())
                {
                    strong->OpenProfileBuilder();
                }
            });

            m_ciTimer = m_dispatcherQueue.CreateTimer();
            m_ciTimer.Interval(std::chrono::milliseconds{ 500 });
            m_ciTimer.Tick([weak](auto&&, auto&&)
            {
                if (auto strong = weak.get(); strong != nullptr && strong->m_ciPage)
                {
                    strong->m_ciPage->Tick();
                }
            });
            m_ciTimer.Start();

            ShowRepliesToggle().IsOn(native::AppSettings::Current().ShowReplies());
        RepliesHideTimingCheck().IsChecked(native::AppSettings::Current().RepliesHideTiming());

            if (native::AppSettings::Current().Page() == 1)
            {
                CiPageItem().IsChecked(true);
            }

            ApplyPage();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up MIDI Explorer's pages.")
    }

    void MainWindow::ShutdownExplorer() noexcept
    {
        m_builder.StopLearning();
        m_builder = {};

        try
        {
            if (m_ciTimer != nullptr)
            {
                m_ciTimer.Stop();
            }

            m_link.Close();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the device.")
    }

    void MainWindow::OpenLinkForSelection() noexcept
    {
        try
        {
            auto const endpointId = SelectedEndpointDeviceId();
            auto const group = static_cast<int32_t>(SelectedGroupNumber()) - 1;

            if (endpointId.empty())
            {
                m_link.Close();
                m_linkGroup = -1;

                if (m_ciPage)
                {
                    m_ciPage->DeviceChanged();
                }

                return;
            }

            if (m_session == nullptr)
            {
                m_session = midi2::MidiSession::Create(res::GetString(L"AppDisplayName"));
            }

            bool const changed = endpointId != m_link.EndpointDeviceId() || group != m_linkGroup;

            auto weak = get_weak();
            m_link.Open(m_session, endpointId, static_cast<uint8_t>(std::max(group, 0)), m_dispatcherQueue, [weak]()
            {
                if (auto strong = weak.get())
                {
                    strong->OnLinkReceived();
                }
            });

            m_linkGroup = group;

            if (changed)
            {
                if (m_ciPage)
                {
                    m_ciPage->DeviceChanged();
                }

                // the endpoint list is rebuilt whenever a device's properties change, which
                // stream replies such as endpoint info and function blocks cause, so the
                // same device being chosen again must keep the replies coming in
                m_repliesActive = false;
                RepliesList().Items().Clear();
                ApplyPage();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the chosen device.")
    }

    void MainWindow::OnLinkReceived() noexcept
    {
        try
        {
            auto const messages = m_link.TakeReceived();

            if (messages.empty())
            {
                return;
            }

            if (m_ciPage)
            {
                m_ciPage->Received(messages);
            }

            FeedProfileBuilder(messages);

            if (m_repliesActive)
            {
                AddReplies(messages);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to take in what the device sent.")
    }

    bool MainWindow::IsCiPage() noexcept
    {
        try
        {
            return winrt::unbox_value_or<bool>(CiPageItem().IsChecked(), false);
        }
        catch (...)
        {
        }

        return false;
    }

    void MainWindow::ApplyPage() noexcept
    {
        try
        {
            bool const ci = IsCiPage();

            if (ci != (CiPageRoot().Visibility() == xaml::Visibility::Visible))
            {
                ExplorerViewport().ChangeView(0.0, 0.0, nullptr, true);
            }
            ExplorerPages().MinWidth(ci && m_ciPage ? m_ciPage->MinimumWidth() : 1060.0);
            MessagesPage().Visibility(ci ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            MessagesSendBar().Visibility(ci ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            CiPageRoot().Visibility(ci ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            ModePanel().Visibility(ci ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            // MIDI-CI always travels on the group picked at the top
            bool const groupShown = ci || CurrentMode() == native::ScratchPadMode::Midi1Bytes;
            GroupPanel().Visibility(groupShown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            GroupColumn().Width(groupShown
                ? xaml::GridLength{ 1.0, xaml::GridUnitType::Star }
                : xaml::GridLength{ 0.0, xaml::GridUnitType::Pixel });

            RepliesPanel().Visibility(!ci && m_repliesActive && ShowRepliesToggle().IsOn() ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to switch pages.")
    }

    _Use_decl_annotations_
    void MainWindow::OnPageChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (!m_initialized)
        {
            return;
        }

        native::AppSettings::Current().Page(IsCiPage() ? 1u : 0u);
        ApplyPage();
        UpdateWindowTitle();
    }

    _Use_decl_annotations_
    void MainWindow::OnShowRepliesToggled(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        if (!m_initialized)
        {
            return;
        }

        native::AppSettings::Current().ShowReplies(ShowRepliesToggle().IsOn());
        ApplyPage();
    }

    _Use_decl_annotations_
    void MainWindow::OnRepliesHideTimingClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            native::AppSettings::Current().RepliesHideTiming(winrt::unbox_value_or<bool>(RepliesHideTimingCheck().IsChecked(), true));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the Replies filter.")
    }

    void MainWindow::OnRepliesClearClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        RepliesList().Items().Clear();
    }

    void MainWindow::StartReplies() noexcept
    {
        try
        {
            if (!ShowRepliesToggle().IsOn())
            {
                return;
            }

            RepliesList().Items().Clear();
            m_repliesAssembler.Reset();
            m_repliesActive = true;
            m_repliesSince = midi2::MidiClock::Now();
            ApplyPage();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start listening for replies.")
    }

    _Use_decl_annotations_
    void MainWindow::AddReplies(std::span<::midiexplorer::ReceivedUmp const> messages) noexcept
    {
        try
        {
            auto const group = static_cast<int32_t>(SelectedGroupNumber()) - 1;
            auto const hideTiming = native::AppSettings::Current().RepliesHideTiming();
            std::vector<midiapp::AssembledSysEx7> finished{};

            for (auto const& message : messages)
            {
                if (message.WordCount == 0 || message.Timestamp < m_repliesSince)
                {
                    continue;
                }

                auto const word0 = message.Words[0];
                auto const type = MessageTypeOf(word0);

                // groupless stream messages answer endpoint discovery, so they count; utility
                // messages, clock and active sensing would bury everything else, unless asked for
                if (hideTiming && (type == 0x0 || (type == 0x1 && (((word0 >> 16) & 0xFF) == 0xF8 || ((word0 >> 16) & 0xFF) == 0xFE))))
                {
                    continue;
                }

                if (type != 0xF && group >= 0 && GroupOf(word0) != group)
                {
                    continue;
                }

                if (type == 0x3)
                {
                    m_repliesAssembler.Add(std::span<uint32_t const>{ message.Words.data(), message.WordCount }, message.Timestamp, finished);
                    continue;
                }

                std::wstring words{};

                for (uint8_t i = 0; i < message.WordCount; i++)
                {
                    words += std::format(L"{}{:08X}", i == 0 ? L"" : L" ", message.Words[i]);
                }

                auto const description = midiapp::DescribeUmp(message.Words, message.WordCount, DescriptionLabels());
                AddReplyRow(midiapp::UmpDisplayName(word0), description.Count > 0 ? description.ToDisplayString() : winrt::hstring{}, words, {}, message.Timestamp);
            }

            for (auto const& sysEx : finished)
            {
                std::vector<uint8_t> bytes{ 0xF0 };
                bytes.insert(bytes.end(), sysEx.Payload.begin(), sysEx.Payload.end());
                bytes.push_back(0xF7);

                auto const timestamp = sysEx.Packets.empty() ? 0 : sysEx.Packets.front().Timestamp;
                auto const& payload = sysEx.Payload;

                if (m_ciPage)
                {
                    if (auto const ci = m_ciPage->Describe(payload); !ci.empty())
                    {
                        AddReplyRow(res::GetString(L"RepliesMidiCi"), winrt::hstring{ ci }, ::midiapp::ci::HexBytes(bytes), payload, timestamp);
                        continue;
                    }
                }

                // a universal identity reply: F0 7E dd 06 02 mm ff ff nn nn vv vv vv vv F7
                if (payload.size() >= 13 && payload[0] == 0x7E && payload[2] == 0x06 && payload[3] == 0x02)
                {
                    bool const longId = payload[4] == 0x00;
                    std::vector<uint8_t> const manufacturer = longId
                        ? std::vector<uint8_t>{ payload[4], payload[5], payload[6] }
                        : std::vector<uint8_t>{ payload[4], 0, 0 };
                    auto const rest = longId ? 7u : 5u;
                    auto name = m_ciPage ? m_ciPage->SysExIds().NameFor(manufacturer) : std::wstring{};

                    if (name.empty())
                    {
                        name = ::midiapp::ci::HexBytes(std::span<uint8_t const>{ manufacturer }.first(longId ? 3 : 1));
                    }

                    if (payload.size() >= rest + 8)
                    {
                        AddReplyRow(res::GetString(L"RepliesIdentityReply"),
                            res::FormatString(L"RepliesIdentityFormat", name,
                                static_cast<int32_t>(payload[rest] | (payload[rest + 1] << 7)),
                                static_cast<int32_t>(payload[rest + 2] | (payload[rest + 3] << 7)),
                                ::midiapp::ci::HexBytes(std::span<uint8_t const>{ payload }.subspan(rest + 4, 4))),
                            ::midiapp::ci::HexBytes(bytes), {}, timestamp);
                        continue;
                    }
                }

                AddReplyRow(res::GetString(L"RepliesSysEx"), res::FormatString(L"RepliesBytesFormat", static_cast<int32_t>(bytes.size())),
                    ::midiapp::ci::HexBytes(bytes), {}, timestamp);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the replies.")
    }

    _Use_decl_annotations_
    void MainWindow::AddReplyRow(winrt::hstring const& title, winrt::hstring const& detail, std::wstring const& bytes, std::vector<uint8_t> const& ciPayload, uint64_t timestamp) noexcept
    {
        try
        {
            auto const items = RepliesList().Items();

            while (items.Size() >= MaximumReplies)
            {
                items.RemoveAt(0);
            }

            controls::Grid grid{};
            grid.ColumnSpacing(10);

            controls::ColumnDefinition time{};
            time.Width(xaml::GridLengthHelper::FromPixels(76));
            grid.ColumnDefinitions().Append(time);
            controls::ColumnDefinition arrow{};
            arrow.Width(xaml::GridLengthHelper::FromPixels(14));
            grid.ColumnDefinitions().Append(arrow);
            grid.ColumnDefinitions().Append(controls::ColumnDefinition{});
            controls::ColumnDefinition actions{};
            actions.Width(xaml::GridLengthHelper::Auto());
            grid.ColumnDefinitions().Append(actions);

            auto const ticksPerMillisecond = std::max<uint64_t>(midi2::MidiClock::TimestampFrequency() / 1000, 1);
            auto const milliseconds = timestamp >= m_repliesSince ? static_cast<double>(timestamp - m_repliesSince) / static_cast<double>(ticksPerMillisecond) : 0.0;

            auto when = ::midiexplorer::MakeMono(res::FormatString(L"CiReplyAfterFormat", std::format(L"{:.1f}", milliseconds)), 11, L"TextFillColorSecondaryBrush");
            when.VerticalAlignment(xaml::VerticalAlignment::Top);
            grid.Children().Append(when);

            // everything here came from the device
            controls::FontIcon received{};
            received.Glyph(L"\uE74B");
            received.FontSize(12);
            received.VerticalAlignment(xaml::VerticalAlignment::Top);
            received.Margin(xaml::ThicknessHelper::FromLengths(0, 2, 0, 0));
            received.Foreground(::midiapp::ThemeBrushes::Current().Get(L"SystemFillColorSuccessBrush"));
            xaml::Automation::AutomationProperties::SetName(received, res::GetString(L"CiDirectionReceived"));
            controls::Grid::SetColumn(received, 1);
            grid.Children().Append(received);

            controls::StackPanel text{};
            auto heading = ::midiexplorer::MakeLabel(L"", 13);
            heading.TextWrapping(xaml::TextWrapping::NoWrap);
            heading.TextTrimming(xaml::TextTrimming::CharacterEllipsis);

            winrt::Microsoft::UI::Xaml::Documents::Run name{};
            name.Text(title);
            name.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            heading.Inlines().Append(name);

            if (!detail.empty())
            {
                winrt::Microsoft::UI::Xaml::Documents::Run more{};
                more.Text(winrt::hstring{ L"   " + std::wstring{ detail } });
                more.Foreground(::midiapp::ThemeBrushes::Current().Get(L"TextFillColorSecondaryBrush"));
                heading.Inlines().Append(more);
            }

            text.Children().Append(heading);

            auto shownBytes = bytes.size() > 300 ? bytes.substr(0, 300) + L" \u2026" : bytes;
            auto raw = ::midiexplorer::MakeMono(winrt::hstring{ shownBytes }, 11, L"TextFillColorTertiaryBrush");
            raw.TextWrapping(xaml::TextWrapping::NoWrap);
            raw.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            text.Children().Append(raw);
            controls::Grid::SetColumn(text, 2);
            grid.Children().Append(text);

            controls::StackPanel buttons{};
            buttons.Orientation(controls::Orientation::Horizontal);
            buttons.Spacing(6);

            auto copy = ::midiexplorer::MakeSmallButton(res::GetString(L"CiCopy"), L"\uE8C8");
            copy.Click([bytes](auto&&, auto&&) { ::midiexplorer::CopyText(bytes); });
            buttons.Children().Append(copy);

            if (!ciPayload.empty())
            {
                auto open = ::midiexplorer::MakeSmallButton(res::GetString(L"RepliesOpenOnCiPage"), L"\uE8A7");
                open.Click([weak = get_weak(), ciPayload](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->CiPageItem().IsChecked(true);

                        if (strong->m_ciPage)
                        {
                            strong->m_ciPage->SelectMessage(ciPayload);
                        }
                    }
                });
                buttons.Children().Append(open);
            }

            controls::Grid::SetColumn(buttons, 3);
            grid.Children().Append(buttons);

            // a thin line between replies, as in the design
            controls::Border divided{};
            divided.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 0, 0, 1));
            divided.BorderBrush(::midiapp::ThemeBrushes::Current().Get(L"ControlStrokeColorDefaultBrush"));
            divided.Padding(xaml::ThicknessHelper::FromLengths(0, 4, 0, 6));
            divided.Child(grid);

            controls::ListViewItem item{};
            item.Content(divided);
            item.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
            xaml::Automation::AutomationProperties::SetName(item, winrt::hstring{ std::wstring{ title } + L", " + std::wstring{ detail } });
            items.Append(item);
            RepliesList().ScrollIntoView(item);

            ApplyPage();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a reply.")
    }

    _Use_decl_annotations_
    void MainWindow::EditOnMessagesPage(std::wstring const& text, bool umpWords) noexcept
    {
        try
        {
            if (umpWords)
            {
                UmpModeButton().IsChecked(true);
            }
            else
            {
                Midi1ModeButton().IsChecked(true);
            }

            MessagesPageItem().IsChecked(true);

            auto current = std::wstring{ EditorTextBox().Text() };

            if (!current.empty() && current.back() != L'\r' && current.back() != L'\n')
            {
                current += L"\r";
            }

            current += text;
            EditorTextBox().Text(winrt::hstring{ current });
            EditorTextBox().Focus(xaml::FocusState::Programmatic);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to put the message on the Messages page.")
    }

    // ------------------------------------------------------------------------------------
    // MIDI-CI insert, from the catalog the MIDI-CI page uses
    // ------------------------------------------------------------------------------------

    void MainWindow::FillCiInsertChoices() noexcept
    {
        try
        {
            if (!m_ciPage)
            {
                return;
            }

            for (auto const& box : { CiInsertComboBox(), CiUmpInsertComboBox() })
            {
                box.Items().Clear();

                for (auto const& [id, title] : m_ciPage->InsertChoices())
                {
                    controls::ComboBoxItem item{};
                    item.Content(winrt::box_value(winrt::hstring{ title }));
                    item.Tag(winrt::box_value(winrt::hstring{ id }));
                    box.Items().Append(item);
                }

                box.SelectedIndex(box.Items().Size() > 0 ? 0 : -1);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the MIDI-CI messages to insert.")
    }

    _Use_decl_annotations_
    std::vector<uint8_t> MainWindow::ChosenCiInsertPayload(controls::ComboBox const& box) noexcept
    {
        try
        {
            if (auto const item = box.SelectedItem().try_as<controls::ComboBoxItem>(); item != nullptr && m_ciPage)
            {
                return m_ciPage->DefaultPayload(winrt::unbox_value_or<winrt::hstring>(item.Tag(), L""));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the MIDI-CI message.")

        return {};
    }

    _Use_decl_annotations_
    void MainWindow::OnCiInsertClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto const payload = ChosenCiInsertPayload(CiInsertComboBox());

        if (!payload.empty())
        {
            std::vector<uint8_t> bytes{ 0xF0 };
            bytes.insert(bytes.end(), payload.begin(), payload.end());
            bytes.push_back(0xF7);
            AppendText(::midiapp::ci::HexBytes(bytes));
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnCiUmpInsertClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const payload = ChosenCiInsertPayload(CiUmpInsertComboBox());

            if (payload.empty())
            {
                return;
            }

            // the API packs it, so these are the packets any app would send
            auto const packets = midi2ci::MidiCapabilityInquiryMessageBuilder::BuildFromSystemExclusiveData(
                0, UmpGroup(), winrt::single_threaded_vector<uint8_t>(std::vector<uint8_t>{ payload }));

            for (auto const& packet : packets)
            {
                AppendPacket(packet);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to insert the MIDI-CI message.")
    }

    void MainWindow::OpenMonitorForSelection() noexcept
    {
        try
        {
            auto const endpointId = SelectedEndpointDeviceId();

            if (!endpointId.empty())
            {
                midiapp::LaunchMonitorForEndpoint(endpointId);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open MIDI Monitor.")
    }
}
