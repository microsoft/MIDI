// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Clock and sync, a page in Settings: where the tempo comes from, which devices get the clock,
// MIDI Time Code, device offsets and the end of the song. The choices belong to the PC, not to
// the sequence, and each one is kept as soon as it's made (ClockSync.h).

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ClockSync.h"
#include "DialogParts.h"
#include "MidiTimeCode.h"
#include "SettingsStatePage.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace dialogparts;

    namespace
    {
        // The device and group lists, the same widths everywhere on the page.
        constexpr double DeviceListWidth{ 220 };
        constexpr double GroupListWidth{ 200 };

        // The page is as wide as the Settings window shows, so the notes wrap at its edge. A window
        // narrower than this keeps it this wide, so the rows fit, and it scrolls sideways.
        constexpr double ClockPanelMinWidth{ 620 };

        // midiapp::MidiTimeCodeFrameRate values, in the order the list shows them.
        constexpr std::array<wchar_t const*, 4> RateNames{ L"TimeCodeRate24", L"TimeCodeRate25", L"TimeCodeRate2997", L"TimeCodeRate30" };

        // The parts of the page kept on their own, so a problem with one doesn't hold back another.
        enum ClockPart : uint32_t
        {
            FollowPart = 1,
            TimeCodePart = 2,
            OffsetsPart = 4,
            SongEndPart = 8,
        };

        // What the page shows and couldn't keep, because of a problem, carried to the page drawn
        // next. The rest of the page is drawn from what's saved.
        struct ClockDraft
        {
            bool Follow{ false };
            bool FromDevice{ false };
            ::midisequencer::EndpointRef FollowDevice{};
            uint8_t FollowGroup{ 0 };
            bool KeepPlayingWhenLost{ false };

            bool TimeCode{ false };
            bool TimeCodeOn{ false };
            ::midisequencer::EndpointRef TimeCodeDevice{};
            uint8_t TimeCodeGroup{ 0 };
            int32_t Rate{ 0 };
            std::wstring Start{};
        };

        // What the page's controls are, while it's built. Only the page holds it: the controls'
        // handlers hold weak references.
        struct ClockPage final : ::midisequencer::SettingsStateContent
        {
            controls::StackPanel Panel{ nullptr };

            controls::RadioButton FromDevice{ nullptr };
            controls::ComboBox FollowDevice{ nullptr };
            controls::ComboBox FollowGroup{ nullptr };
            controls::ComboBox WhenLost{ nullptr };
            controls::TextBlock FollowError{ nullptr };
            ::midisequencer::EndpointRef FollowShown{};
            bool FollowChanged{ false };

            controls::ToggleSwitch TimeCodeOn{ nullptr };
            controls::ComboBox TimeCodeDevice{ nullptr };
            controls::ComboBox TimeCodeGroup{ nullptr };
            controls::ComboBox Rate{ nullptr };
            controls::TextBox Start{ nullptr };
            controls::TextBlock TimeCodeError{ nullptr };
            ::midisequencer::EndpointRef TimeCodeShown{};
            bool TimeCodeChanged{ false };

            controls::CheckBox Offsets{ nullptr };
            controls::CheckBox StopAtEnd{ nullptr };

            // ClockPart values waiting to be kept, and those the last keep refused for a problem.
            uint32_t Pending{ 0 };
            uint32_t Unkept{ 0 };
            std::function<void(uint32_t)> Keep{};

            // A start that's been typed and not kept. It's compared with the start the page last
            // showed as kept, not with what's saved, so an Undo that changes the saved start
            // isn't taken for typing and kept again.
            std::wstring StartKept{};

            bool StartEdited() const
            {
                return Start != nullptr && std::wstring_view{ Start.Text() } != StartKept;
            }

            bool HasUnkept() const override
            {
                return Pending != 0 || StartEdited();
            }

            std::shared_ptr<void> Settle() override
            {
                auto parts = std::exchange(Pending, 0u);

                if (StartEdited())
                {
                    parts |= TimeCodePart;
                }

                if (parts != 0 && Keep)
                {
                    Keep(parts);
                }

                if ((Unkept & (FollowPart | TimeCodePart)) == 0)
                {
                    return nullptr;
                }

                auto const& pc = ::midisequencer::AppSettings::Current();
                auto draft = std::make_shared<ClockDraft>();

                if ((Unkept & FollowPart) != 0)
                {
                    draft->Follow = true;
                    draft->FromDevice = IsChecked(FromDevice);
                    draft->FollowDevice = ChosenEndpoint(FollowDevice, FollowShown, FollowChanged);
                    draft->FollowGroup = ChosenGroup(FollowGroup, pc.FollowClock().Group);
                    draft->KeepPlayingWhenLost = WhenLost.SelectedIndex() == 1;
                }

                if ((Unkept & TimeCodePart) != 0)
                {
                    draft->TimeCode = true;
                    draft->TimeCodeOn = TimeCodeOn.IsOn();
                    draft->TimeCodeDevice = ChosenEndpoint(TimeCodeDevice, TimeCodeShown, TimeCodeChanged);
                    draft->TimeCodeGroup = ChosenGroup(TimeCodeGroup, pc.TimeCode().Group);
                    draft->Rate = Rate.SelectedIndex();
                    draft->Start = std::wstring{ Start.Text() };
                }

                return draft;
            }
        };

        // Keeps parts of the page after the event being handled. A choice restyles nothing, but
        // it does reach the engine, the status bar and every device connection.
        void KeepLater(_In_ std::weak_ptr<ClockPage> const& weak, _In_ uint32_t parts)
        {
            auto const page = weak.lock();

            if (!page || page->Panel == nullptr)
            {
                return;
            }

            if (page->Pending != 0)
            {
                page->Pending |= parts;
                return;
            }

            THROW_HR_IF(E_UNEXPECTED, !page->Panel.DispatcherQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal,
                [weak]() noexcept
                {
                    try
                    {
                        if (auto const current = weak.lock())
                        {
                            auto const waiting = std::exchange(current->Pending, 0u);

                            if (current->Keep)
                            {
                                current->Keep(waiting);
                            }
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to keep a Clock and sync choice.")
                }));

            page->Pending = parts;
        }

        // The problem is announced as it's shown, because on a page that keeps each choice as it's
        // made, it's the only sign the choice wasn't kept.
        void ShowProblem(_In_ controls::TextBlock const& error, _In_opt_z_ wchar_t const* problem)
        {
            if (problem != nullptr)
            {
                // Shown before its text is set: the new text is what's announced, and a hidden
                // note isn't read.
                error.Visibility(xaml::Visibility::Visible);
                error.Text(res::GetString(problem));
            }
            else
            {
                // Cleared, so the same problem is announced again the next time it's shown.
                error.Visibility(xaml::Visibility::Collapsed);
                error.Text(L"");
            }
        }
    }

    void MainWindow::ShowClockSettings()
    {
        try
        {
            auto result = OpenShellSettingsTab(seq::settingsids::ClockTab);
            ReportShellDialogResult(result);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the clock settings.")
    }

    _Use_decl_annotations_
    std::shared_ptr<seq::SettingsStateContent> MainWindow::BuildClockSettingsPage(controls::StackPanel const& body, std::shared_ptr<void> const& draft, std::function<void()> saved)
    {
        THROW_HR_IF(RO_E_CLOSED, m_closing);

        auto const weak = get_weak();
        auto& settings = seq::AppSettings::Current();

        // Only this page's Settle makes a draft for it.
        auto const unkept = std::static_pointer_cast<ClockDraft>(draft);

        auto const secondary = BrushFor(m_palette.Text2);
        auto const warning = ThemeBrush(L"SeqWarnTextBrush");
        auto const endpointTemplate = RootGrid().Resources().Lookup(winrt::box_value(L"EndpointChoiceTemplate")).as<xaml::DataTemplate>();
        auto const namedTemplate = RootGrid().Resources().Lookup(winrt::box_value(L"NamedChoiceTemplate")).as<xaml::DataTemplate>();

        auto const page = std::make_shared<ClockPage>();
        std::weak_ptr<ClockPage> const weakPage{ page };

        controls::StackPanel panel{};
        panel.Spacing(8);
        panel.Width(ClockPanelMinWidth);
        panel.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        page->Panel = panel;

        panel.Children().Append(Note(res::GetString(L"ClockDialogIntro"), secondary));

        // ---- where the tempo comes from ----

        panel.Children().Append(Heading(res::GetString(L"ClockTempoFromHeading")));

        auto const firstTempo = m_doc.Tempo.empty() ? 120.0 : m_doc.Tempo.front().BeatsPerMinute;

        auto const makeRadio = [&secondary](winrt::hstring const& title, winrt::hstring const& detail)
        {
            controls::StackPanel content{};
            content.Spacing(2);

            controls::TextBlock titleText{};
            titleText.Text(title);
            content.Children().Append(titleText);
            content.Children().Append(Note(detail, secondary));

            controls::RadioButton radio{};
            radio.GroupName(L"ClockTempoSource");
            radio.Content(content);
            automation::AutomationProperties::SetName(radio, title);
            return radio;
        };

        auto const follow = settings.FollowClock();
        auto const followDraft = unkept != nullptr && unkept->Follow;
        auto const followOn = followDraft ? unkept->FromDevice : follow.Enabled;
        page->FollowShown = followDraft ? unkept->FollowDevice : seq::EndpointRef{ follow.EndpointName, follow.EndpointId };

        auto const fromSequence = makeRadio(res::GetString(L"ClockTempoThisSequence"),
            res::FormatString(L"ClockTempoThisSequenceFormat", std::format(L"{:g}", std::round(firstTempo * 100.0) / 100.0)));
        fromSequence.IsChecked(!followOn);
        panel.Children().Append(fromSequence);

        page->FromDevice = makeRadio(res::GetString(L"ClockTempoAnotherDevice"), res::GetString(L"ClockTempoAnotherDeviceHelp"));
        page->FromDevice.IsChecked(followOn);
        panel.Children().Append(page->FromDevice);

        // The device to follow, under its choice.
        controls::StackPanel followRow{};
        followRow.Orientation(controls::Orientation::Horizontal);
        followRow.Spacing(8);
        followRow.Margin(xaml::Thickness{ 28, 0, 0, 0 });

        page->FollowDevice = controls::ComboBox{};
        page->FollowDevice.Width(DeviceListWidth);
        page->FollowDevice.ItemTemplate(endpointTemplate);
        FillEndpointCombo(page->FollowDevice, true, page->FollowShown);
        automation::AutomationProperties::SetName(page->FollowDevice, res::GetString(L"FollowDeviceName"));
        followRow.Children().Append(page->FollowDevice);

        page->FollowGroup = controls::ComboBox{};
        page->FollowGroup.Width(GroupListWidth);
        page->FollowGroup.ItemTemplate(namedTemplate);
        FillGroupCombo(page->FollowGroup, true, page->FollowShown, followDraft ? unkept->FollowGroup : follow.Group, false);
        automation::AutomationProperties::SetName(page->FollowGroup, res::GetString(L"FollowGroupName"));
        followRow.Children().Append(page->FollowGroup);

        panel.Children().Append(followRow);

        // What happens when the followed clock stops coming, without a Stop from the device.
        controls::StackPanel whenLostRow{};
        whenLostRow.Orientation(controls::Orientation::Horizontal);
        whenLostRow.Spacing(8);
        whenLostRow.Margin(xaml::Thickness{ 28, 0, 0, 0 });

        controls::TextBlock whenLostLabel{};
        whenLostLabel.Text(res::GetString(L"FollowWhenLostLabel"));
        whenLostLabel.VerticalAlignment(xaml::VerticalAlignment::Center);
        whenLostRow.Children().Append(whenLostLabel);

        page->WhenLost = controls::ComboBox{};
        page->WhenLost.Width(DeviceListWidth);
        midiapp::AppendChoice(page->WhenLost.Items(), res::GetString(L"FollowWhenLostStop"));
        midiapp::AppendChoice(page->WhenLost.Items(), res::GetString(L"FollowWhenLostKeepPlaying"));
        page->WhenLost.SelectedIndex((followDraft ? unkept->KeepPlayingWhenLost : follow.KeepPlayingWhenLost) ? 1 : 0);
        automation::AutomationProperties::SetName(page->WhenLost, res::GetString(L"FollowWhenLostLabel"));
        whenLostRow.Children().Append(page->WhenLost);

        panel.Children().Append(whenLostRow);

        auto const whenLostHelp = Note(res::GetString(L"FollowWhenLostHelp"), secondary);
        whenLostHelp.Margin(xaml::Thickness{ 28, 0, 0, 0 });
        panel.Children().Append(whenLostHelp);

        page->FollowError = Note(L"", warning);
        page->FollowError.Visibility(xaml::Visibility::Collapsed);
        page->FollowError.Margin(xaml::Thickness{ 28, 0, 0, 0 });
        midiapp::MakeLiveStatusRegion(page->FollowError, true);
        panel.Children().Append(page->FollowError);

        // The lists only matter while following is chosen.
        auto const enableFollowRow = [weakPage]()
        {
            if (auto const current = weakPage.lock())
            {
                auto const on = IsChecked(current->FromDevice);
                current->FollowDevice.IsEnabled(on);
                current->FollowGroup.IsEnabled(on);
                current->WhenLost.IsEnabled(on);
            }
        };

        enableFollowRow();

        // ---- devices that get the clock: what each one gets is chosen in Studio setup ----

        panel.Children().Append(Heading(res::GetString(L"ClockSendHeading")));

        std::vector<std::wstring> followers{};

        for (auto const& output : settings.ClockOutputs())
        {
            seq::EndpointRef const endpoint{ output.EndpointName, output.EndpointId };

            // A group Studio setup turned off gets nothing.
            if ((GroupsTurnedOff(endpoint, true) & (1u << (output.Group & 0x0F))) != 0)
            {
                continue;
            }

            auto const summary = m_directory->Resolve(endpoint);
            auto name = summary.has_value() ? summary->Live.Name : output.EndpointName;

            if (name.empty())
            {
                name = std::wstring{ res::GetString(L"UnknownEndpoint") };
            }

            if (std::find(followers.begin(), followers.end(), name) == followers.end())
            {
                followers.push_back(std::move(name));
            }
        }

        panel.Children().Append(Note(followers.empty() ? res::GetString(L"ClockNoDevices") : res::FormatString(L"ClockSentToFormat", JoinNames(followers)), secondary));
        panel.Children().Append(Note(res::GetString(L"ClockStudioHelp"), secondary));

        controls::Button studio{};
        studio.Style(RootGrid().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
        studio.HorizontalAlignment(xaml::HorizontalAlignment::Left);

        {
            controls::StackPanel content{};
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(6);

            controls::FontIcon glyph{};
            glyph.Glyph(L"\uE772");
            glyph.FontSize(12);
            content.Children().Append(glyph);

            controls::TextBlock label{};
            label.Text(res::GetString(L"StudioSetupButton"));
            content.Children().Append(label);

            studio.Content(content);
            automation::AutomationProperties::SetName(studio, res::GetString(L"StudioSetupButton"));
        }

        panel.Children().Append(studio);

        // ---- MIDI Time Code ----

        panel.Children().Append(Heading(res::GetString(L"TimeCodeHeading")));

        auto const timeCode = settings.TimeCode();
        auto const timeCodeDraft = unkept != nullptr && unkept->TimeCode;
        page->TimeCodeShown = timeCodeDraft ? unkept->TimeCodeDevice : seq::EndpointRef{ timeCode.EndpointName, timeCode.EndpointId };

        controls::StackPanel timeCodeRow{};
        timeCodeRow.Orientation(controls::Orientation::Horizontal);
        timeCodeRow.Spacing(8);

        page->TimeCodeOn = controls::ToggleSwitch{};
        page->TimeCodeOn.OnContent(winrt::box_value(L""));
        page->TimeCodeOn.OffContent(winrt::box_value(L""));
        page->TimeCodeOn.MinWidth(0);
        page->TimeCodeOn.Width(44);
        page->TimeCodeOn.IsOn(timeCodeDraft ? unkept->TimeCodeOn : timeCode.Enabled);
        page->TimeCodeOn.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetName(page->TimeCodeOn, res::GetString(L"TimeCodeSwitchName"));
        timeCodeRow.Children().Append(page->TimeCodeOn);

        controls::TextBlock sendTo{};
        sendTo.Text(res::GetString(L"TimeCodeSendTo"));
        sendTo.VerticalAlignment(xaml::VerticalAlignment::Center);
        timeCodeRow.Children().Append(sendTo);

        page->TimeCodeDevice = controls::ComboBox{};
        page->TimeCodeDevice.Width(DeviceListWidth);
        page->TimeCodeDevice.ItemTemplate(endpointTemplate);
        FillEndpointCombo(page->TimeCodeDevice, false, page->TimeCodeShown);
        automation::AutomationProperties::SetName(page->TimeCodeDevice, res::GetString(L"TimeCodeDeviceName"));
        timeCodeRow.Children().Append(page->TimeCodeDevice);

        page->TimeCodeGroup = controls::ComboBox{};
        page->TimeCodeGroup.Width(GroupListWidth);
        page->TimeCodeGroup.ItemTemplate(namedTemplate);
        FillGroupCombo(page->TimeCodeGroup, false, page->TimeCodeShown, timeCodeDraft ? unkept->TimeCodeGroup : timeCode.Group, false);
        automation::AutomationProperties::SetName(page->TimeCodeGroup, res::GetString(L"TimeCodeGroupName"));
        timeCodeRow.Children().Append(page->TimeCodeGroup);

        panel.Children().Append(timeCodeRow);

        controls::StackPanel rateRow{};
        rateRow.Orientation(controls::Orientation::Horizontal);
        rateRow.Spacing(8);
        rateRow.Margin(xaml::Thickness{ 52, 0, 0, 0 });

        page->Rate = controls::ComboBox{};
        page->Rate.Width(190);

        for (auto const key : RateNames)
        {
            midiapp::AppendChoice(page->Rate.Items(), res::GetString(key));
        }

        page->Rate.SelectedIndex(std::clamp(timeCodeDraft ? unkept->Rate : timeCode.Rate, 0, 3));
        automation::AutomationProperties::SetName(page->Rate, res::GetString(L"TimeCodeRateName"));
        rateRow.Children().Append(page->Rate);

        controls::TextBlock startingAt{};
        startingAt.Text(res::GetString(L"TimeCodeStartingAt"));
        startingAt.VerticalAlignment(xaml::VerticalAlignment::Center);
        rateRow.Children().Append(startingAt);

        page->Start = controls::TextBox{};
        page->Start.Width(120);
        page->Start.Text(winrt::hstring{ timeCodeDraft ? unkept->Start : timeCode.Start });
        page->StartKept = timeCode.Start;
        page->Start.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
        automation::AutomationProperties::SetName(page->Start, res::GetString(L"TimeCodeStartName"));
        rateRow.Children().Append(page->Start);

        panel.Children().Append(rateRow);

        // Where and how it's sent only matter while it's on.
        auto const enableTimeCode = [weakPage, weakStartingAt = winrt::make_weak(startingAt)]()
        {
            auto const current = weakPage.lock();

            if (!current)
            {
                return;
            }

            auto const on = current->TimeCodeOn.IsOn();
            current->TimeCodeDevice.IsEnabled(on);
            current->TimeCodeGroup.IsEnabled(on);
            current->Rate.IsEnabled(on);
            current->Start.IsEnabled(on);

            if (auto const label = weakStartingAt.get())
            {
                label.Opacity(on ? 1.0 : 0.45);
            }
        };

        enableTimeCode();

        page->TimeCodeError = Note(L"", warning);
        page->TimeCodeError.Visibility(xaml::Visibility::Collapsed);
        page->TimeCodeError.Margin(xaml::Thickness{ 52, 0, 0, 0 });
        midiapp::MakeLiveStatusRegion(page->TimeCodeError, true);
        panel.Children().Append(page->TimeCodeError);

        auto const timeCodeHelp = Note(res::GetString(L"TimeCodeHelp"), secondary);
        timeCodeHelp.Margin(xaml::Thickness{ 52, 0, 0, 0 });
        panel.Children().Append(timeCodeHelp);

        // ---- timing ----

        panel.Children().Append(Heading(res::GetString(L"TimingTitle")));

        page->Offsets = controls::CheckBox{};
        page->Offsets.Content(winrt::box_value(res::GetString(L"ApplyOffsetsCheck")));
        page->Offsets.IsChecked(settings.ApplyDeviceOffsets());
        panel.Children().Append(page->Offsets);
        panel.Children().Append(Note(res::GetString(L"ApplyOffsetsHelp"), secondary));
        panel.Children().Append(Note(res::GetString(L"ApplyOffsetsWhenOff"), secondary));

        // ---- the end of the song (#1376) ----

        panel.Children().Append(Heading(res::GetString(L"SongEndTitle")));

        page->StopAtEnd = controls::CheckBox{};
        page->StopAtEnd.Content(winrt::box_value(res::GetString(L"StopAtSongEndCheck")));
        page->StopAtEnd.IsChecked(settings.StopAtSongEnd());
        panel.Children().Append(page->StopAtEnd);
        panel.Children().Append(Note(res::GetString(L"StopAtSongEndHelp"), secondary));

        // ---- keeping what's chosen ----

        // The settings belong to the PC, so they apply whatever sequence is open. A part with a
        // problem says so and keeps what was saved, until the problem is put right. Each part
        // kept is one step Edit > Undo can take back, and reaches the engine, the status bar and
        // every device connection (MainWindowPageSettings.cpp).
        page->Keep = [weak, weakPage, saved](uint32_t parts)
        {
            auto const window = weak.get();
            auto const current = weakPage.lock();

            if (!window || window->m_closing || !current)
            {
                return;
            }

            auto const& pc = seq::AppSettings::Current();
            auto kept = false;

            if ((parts & FollowPart) != 0)
            {
                auto const before = pc.FollowClock();
                seq::FollowClockChoice choice{};
                choice.FromDevice = IsChecked(current->FromDevice);
                choice.Device = ChosenEndpoint(current->FollowDevice, current->FollowShown, current->FollowChanged);
                choice.Group = ChosenGroup(current->FollowGroup, before.Group);
                choice.KeepPlayingWhenLost = current->WhenLost.SelectedIndex() == 1;

                auto const result = seq::ResolveFollowClock(before, choice);
                ShowProblem(current->FollowError, result.Problem);

                if (result.Problem == nullptr)
                {
                    current->Unkept &= ~static_cast<uint32_t>(FollowPart);
                    kept = window->ChangePageSetting(seq::FollowClockSettingKey, seq::EncodeFollowClockSetting(result.Kept)) || kept;
                }
                else
                {
                    current->Unkept |= FollowPart;
                }
            }

            if ((parts & TimeCodePart) != 0)
            {
                auto const before = pc.TimeCode();
                seq::TimeCodeChoice choice{};
                choice.On = current->TimeCodeOn.IsOn();
                choice.Device = ChosenEndpoint(current->TimeCodeDevice, current->TimeCodeShown, current->TimeCodeChanged);
                choice.Group = ChosenGroup(current->TimeCodeGroup, before.Group);
                choice.Rate = current->Rate.SelectedIndex();
                choice.Start = std::wstring{ current->Start.Text() };

                auto const result = seq::ResolveTimeCode(before, choice);
                ShowProblem(current->TimeCodeError, result.Problem);

                if (result.Problem == nullptr)
                {
                    current->Unkept &= ~static_cast<uint32_t>(TimeCodePart);

                    if (window->ChangePageSetting(seq::TimeCodeSettingKey, seq::EncodeTimeCodeSetting(result.Kept)))
                    {
                        kept = true;

                        // The start as it's kept. With time code off, a start it can't read goes
                        // back to the one that was saved, so the box doesn't hold text that's
                        // never kept.
                        if (choice.Start != result.Kept.Start)
                        {
                            current->Start.Text(winrt::hstring{ result.Kept.Start });
                        }

                        current->StartKept = result.Kept.Start;
                    }
                }
                else
                {
                    current->Unkept |= TimeCodePart;
                }
            }

            if ((parts & OffsetsPart) != 0)
            {
                kept = window->ChangePageSetting(seq::ApplyDeviceOffsetsSettingKey, seq::EncodePageSettingFlag(IsChecked(current->Offsets))) || kept;
            }

            if ((parts & SongEndPart) != 0)
            {
                kept = window->ChangePageSetting(seq::StopAtSongEndSettingKey, seq::EncodePageSettingFlag(IsChecked(current->StopAtEnd))) || kept;
            }

            // This page doesn't draw itself again for its own change: saved notes what it shows
            // now, before the pages are looked at.
            if (kept && saved)
            {
                saved();
            }
        };

        // ---- the controls' events: each keeps its part once the event is over ----

        auto const fromDeviceToggled = [weakPage, enableFollowRow](auto&&, auto&&)
        {
            try
            {
                enableFollowRow();
                KeepLater(weakPage, FollowPart);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change where the tempo comes from.")
        };

        page->FromDevice.Checked(fromDeviceToggled);
        page->FromDevice.Unchecked(fromDeviceToggled);

        page->FollowDevice.SelectionChanged([weak, weakPage](auto&&, auto&&)
        {
            try
            {
                auto const window = weak.get();
                auto const current = weakPage.lock();

                if (window && current)
                {
                    current->FollowChanged = true;
                    window->FillGroupCombo(current->FollowGroup, true, ChosenEndpoint(current->FollowDevice, current->FollowShown, true), 0, false);
                    KeepLater(weakPage, FollowPart);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the device to follow.")
        });

        page->FollowGroup.SelectionChanged([weakPage](auto&&, auto&&)
        {
            try
            {
                KeepLater(weakPage, FollowPart);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the group to follow.")
        });

        page->WhenLost.SelectionChanged([weakPage](auto&&, auto&&)
        {
            try
            {
                KeepLater(weakPage, FollowPart);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change what happens when the followed clock stops.")
        });

        studio.Click([weak](auto&&, auto&&)
        {
            try
            {
                auto const window = weak.get();

                if (!window || window->m_closing)
                {
                    return;
                }

                // Settings moves to another page. That changes the tree this button is in, so it
                // waits until the click is over.
                THROW_HR_IF(E_UNEXPECTED, !window->DispatcherQueue().TryEnqueue(
                    winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal,
                    [weak]() noexcept
                    {
                        try
                        {
                            if (auto const later = weak.get(); later && !later->m_closing)
                            {
                                later->ShowStudioSetup();
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to show Studio setup.")
                    }));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show Studio setup.")
        });

        page->TimeCodeOn.Toggled([weakPage, enableTimeCode](auto&&, auto&&)
        {
            try
            {
                enableTimeCode();
                KeepLater(weakPage, TimeCodePart);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to turn time code on or off.")
        });

        page->TimeCodeDevice.SelectionChanged([weak, weakPage](auto&&, auto&&)
        {
            try
            {
                auto const window = weak.get();
                auto const current = weakPage.lock();

                if (window && current)
                {
                    current->TimeCodeChanged = true;
                    window->FillGroupCombo(current->TimeCodeGroup, false, ChosenEndpoint(current->TimeCodeDevice, current->TimeCodeShown, true), 0, false);
                    KeepLater(weakPage, TimeCodePart);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the time code device.")
        });

        auto const timeCodeChanged = [weakPage](auto&&, auto&&)
        {
            try
            {
                KeepLater(weakPage, TimeCodePart);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the time code.")
        };

        page->TimeCodeGroup.SelectionChanged(timeCodeChanged);
        page->Rate.SelectionChanged(timeCodeChanged);

        // A typed start is kept when typing is done: with Enter, when focus leaves it, and when
        // the page goes, such as when Settings closes without moving focus. Before the page is
        // drawn again for another change, Settle keeps it.
        auto const keepTypedStart = [weakPage](auto&&, auto&&)
        {
            try
            {
                if (auto const current = weakPage.lock(); current && current->StartEdited())
                {
                    KeepLater(weakPage, TimeCodePart);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the time code start.")
        };

        page->Start.LostFocus(keepTypedStart);
        page->Start.Unloaded(keepTypedStart);
        page->Start.KeyDown([weakPage](auto&&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                {
                    KeepLater(weakPage, TimeCodePart);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the time code start.")
        });

        auto const offsetsChanged = [weakPage](auto&&, auto&&)
        {
            try
            {
                KeepLater(weakPage, OffsetsPart);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change device offsets.")
        };

        page->Offsets.Checked(offsetsChanged);
        page->Offsets.Unchecked(offsetsChanged);

        auto const songEndChanged = [weakPage](auto&&, auto&&)
        {
            try
            {
                KeepLater(weakPage, SongEndPart);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change Stop at the end of the song.")
        };

        page->StopAtEnd.Checked(songEndChanged);
        page->StopAtEnd.Unchecked(songEndChanged);

        // The rows keep their widths and scroll sideways in a narrow window, as the notes wrap to
        // the panel's width. The scroller gives its content all the width it asks for, so the panel
        // is sized to what the scroller shows (see ClockPanelMinWidth).
        controls::ScrollViewer scroller{};
        scroller.Content(panel);
        scroller.SizeChanged([weakPanel = winrt::make_weak(panel)](auto&&, xaml::SizeChangedEventArgs const& args)
        {
            try
            {
                if (auto const shown = weakPanel.get())
                {
                    shown.Width(std::max(ClockPanelMinWidth, static_cast<double>(args.NewSize().Width)));
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to size the Clock and sync page.")
        });
        scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        scroller.HorizontalScrollMode(controls::ScrollMode::Auto);
        scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
        scroller.VerticalScrollMode(controls::ScrollMode::Disabled);
        scroller.Padding(xaml::Thickness{ 0, 0, 0, 12 });
        automation::AutomationProperties::SetName(scroller, res::GetString(L"ClockDialogTitle"));
        body.Children().Append(scroller);

        // A choice that couldn't be kept before the page was drawn again says why again, against
        // the devices that are here now.
        if (unkept != nullptr)
        {
            auto const parts = (unkept->Follow ? static_cast<uint32_t>(FollowPart) : 0u) | (unkept->TimeCode ? static_cast<uint32_t>(TimeCodePart) : 0u);

            if (parts != 0)
            {
                KeepLater(weakPage, parts);
            }
        }

        return page;
    }
}
