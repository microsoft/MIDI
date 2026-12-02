// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "SystemSettingsPanel.xaml.h"
#if __has_include("SystemSettingsPanel.g.cpp")
#include "SystemSettingsPanel.g.cpp"
#endif

#include "BackgroundWork.h"
#include "StringResources.h"

namespace native = ::miditroubleshooter;
namespace checks = ::mididiag::checks;
namespace res = ::miditroubleshooter::resources;

namespace winrt::miditroubleshooter::implementation
{
    namespace
    {
        // StatusPill severities
        constexpr int32_t PillWarning = 1;
        constexpr int32_t PillError = 2;
        constexpr int32_t PillInformation = 3;

        int32_t PillSeverity(_In_ checks::Severity const level) noexcept
        {
            switch (level)
            {
            case checks::Severity::Problem: return PillError;
            case checks::Severity::Review:  return PillWarning;
            default:                        return PillInformation;
            }
        }

        winrt::hstring PillText(_In_ checks::Severity const level) noexcept
        {
            switch (level)
            {
            case checks::Severity::Problem: return res::GetString(L"SystemSettingsPillProblem");
            case checks::Severity::Review:  return res::GetString(L"SystemSettingsPillReview");
            default:                        return res::GetString(L"SystemSettingsPillInfo");
            }
        }

        winrt::hstring PowerModeName(_In_ std::wstring const& mode) noexcept
        {
            if (mode == checks::power::ModeBestEfficiency)  return res::GetString(L"SystemSettingsPowerModeBestEfficiency");
            if (mode == checks::power::ModeBalanced)        return res::GetString(L"SystemSettingsPowerModeBalanced");
            if (mode == checks::power::ModeBestPerformance) return res::GetString(L"SystemSettingsPowerModeBestPerformance");
            if (mode == checks::power::ModeNotUsed)         return res::GetString(L"SystemSettingsPowerModeNotUsed");

            return res::GetString(L"ValueUnknown");
        }

        winrt::hstring OnOff(_In_ std::optional<uint32_t> const& value) noexcept
        {
            if (!value.has_value())
            {
                return res::GetString(L"ValueUnknown");
            }

            return res::GetString(*value != 0 ? L"SystemSettingsOn" : L"SystemSettingsOff");
        }
    }

    SystemSettingsPanel::SystemSettingsPanel()
    {
        InitializeComponent();
    }

    _Use_decl_annotations_
    void SystemSettingsPanel::Initialize(Host host) noexcept
    {
        try
        {
            m_host = std::move(host);

            midiapp::MakeLiveStatusRegion(StatusText());

            m_initialized = true;
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to set up the system settings page.")
    }

    void SystemSettingsPanel::Refresh() noexcept
    {
        if (m_initialized && !m_busy && !m_closing)
        {
            RefreshAsync();
        }
    }

    void SystemSettingsPanel::Shutdown() noexcept
    {
        m_closing = true;
        m_initialized = false;
    }

    _Use_decl_annotations_
    void SystemSettingsPanel::OnRefreshClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        Refresh();
    }

    _Use_decl_annotations_
    winrt::hstring SystemSettingsPanel::FindingText(checks::Finding const& finding) noexcept
    {
        try
        {
            auto const key = L"SystemSetting_" + finding.Id;
            auto text = res::FormatString(key, finding.Subject, finding.Value);

            // a finding this version has no text for still says what it is
            if (text.empty() || std::wstring_view{ text } == key)
            {
                text = winrt::hstring{ finding.Subject.empty() ? finding.Id : finding.Id + L" " + finding.Subject };
            }

            return text;
        }
        catch (...)
        {
            return winrt::hstring{ finding.Id };
        }
    }

    winrt::fire_and_forget SystemSettingsPanel::RefreshAsync() noexcept
    {
        auto lifetime = get_strong();

        try
        {
            m_busy = true;
            RefreshButton().IsEnabled(false);
            BusyRing().IsActive(true);
            StatusText().Text(res::GetString(L"SystemSettingsChecking"));

            auto const clearBusy = wil::scope_exit([this]() noexcept
                {
                    try
                    {
                        m_busy = false;

                        if (!m_closing)
                        {
                            BusyRing().IsActive(false);
                            RefreshButton().IsEnabled(true);
                        }
                    }
                    catch (...)
                    {
                    }
                });

            checks::Results results{};

            co_await native::RunOnBackgroundAsync([&results]()
                {
                    results = checks::RunSystemChecks();
                });

            if (m_closing)
            {
                co_return;
            }

            ShowFindings(results.Findings);
            ShowPower(results.Power);

            if (m_host.Checked)
            {
                Summary summary{};

                for (auto const& finding : results.Findings)
                {
                    if (finding.Level != checks::Severity::Info)
                    {
                        // the Overview has room for the first sentence; this page has the rest
                        std::wstring text{ FindingText(finding) };
                        auto const end = text.find(L". ");

                        if (end != std::wstring::npos)
                        {
                            text.resize(end + 1);
                        }

                        summary.Items.push_back({ finding.Level, winrt::hstring{ text } });
                    }
                }

                m_host.Checked(summary);
            }
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to check the system settings.")
    }

    _Use_decl_annotations_
    void SystemSettingsPanel::ShowFindings(std::vector<checks::Finding> const& findings) noexcept
    {
        try
        {
            auto const list = FindingsList();
            list.Children().Clear();

            auto const count = [&findings](checks::Severity const level)
                {
                    return static_cast<uint32_t>(std::count_if(findings.begin(), findings.end(),
                        [level](checks::Finding const& finding) { return finding.Level == level; }));
                };

            StatusText().Text(findings.empty() ?
                res::GetString(L"SystemSettingsNothingFound") :
                res::FormatString(L"SystemSettingsCountsFormat",
                    count(checks::Severity::Problem), count(checks::Severity::Review), count(checks::Severity::Info)));

            auto const cardStyle = xaml::Application::Current().Resources().Lookup(winrt::box_value(L"CardStyle")).as<xaml::Style>();
            auto const textStyle = xaml::Application::Current().Resources().Lookup(winrt::box_value(L"RowTitleStyle")).as<xaml::Style>();

            for (auto const& finding : findings)
            {
                controls::Grid grid{};
                grid.ColumnSpacing(16);

                controls::ColumnDefinition textColumn{};
                textColumn.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                controls::ColumnDefinition pillColumn{};
                pillColumn.Width(xaml::GridLengthHelper::Auto());

                grid.ColumnDefinitions().Append(textColumn);
                grid.ColumnDefinitions().Append(pillColumn);

                controls::TextBlock text{};
                text.Style(textStyle);
                text.TextWrapping(xaml::TextWrapping::Wrap);
                text.IsTextSelectionEnabled(true);
                text.VerticalAlignment(xaml::VerticalAlignment::Center);
                text.Text(FindingText(finding));

                miditroubleshooter::StatusPill pill{};
                pill.Severity(PillSeverity(finding.Level));
                pill.Text(PillText(finding.Level));
                pill.VerticalAlignment(xaml::VerticalAlignment::Center);
                controls::Grid::SetColumn(pill, 1);

                // the pill's word first, so a screen reader says how serious it is
                xaml::Automation::AutomationProperties::SetName(grid,
                    res::FormatString(L"SystemSettingsFindingAccessibleFormat", PillText(finding.Level), text.Text()));

                grid.Children().Append(text);
                grid.Children().Append(pill);

                controls::Border card{};
                card.Style(cardStyle);
                card.Child(grid);

                list.Children().Append(card);
            }
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show the system settings findings.")
    }

    _Use_decl_annotations_
    void SystemSettingsPanel::ShowPower(checks::PowerSettings const& power) noexcept
    {
        try
        {
            if (!power.Known)
            {
                auto const unknown = res::GetString(L"ValueUnknown");

                PowerPlanValue().Text(unknown);
                PowerModeValue().Text(unknown);
                PowerSourceValue().Text(unknown);
                UsbSuspendValue().Text(unknown);
                ProcessorValue().Text(unknown);
                return;
            }

            auto const custom = power.PlanKind != checks::power::PlanBalanced &&
                power.PlanKind != checks::power::PlanHighPerformance &&
                power.PlanKind != checks::power::PlanPowerSaver &&
                power.PlanKind != checks::power::PlanUltimatePerformance;

            PowerPlanValue().Text(custom ?
                res::FormatString(L"SystemSettingsCustomPlanFormat", power.PlanName) :
                winrt::hstring{ power.PlanName });

            PowerModeValue().Text(power.PlanKind != checks::power::PlanBalanced ?
                res::GetString(L"SystemSettingsPowerModeNotUsed") :
                res::FormatString(L"SystemSettingsPowerModeFormat",
                    PowerModeName(power.PowerModePluggedIn), PowerModeName(power.PowerModeOnBattery)));

            PowerSourceValue().Text(!power.OnBatteryKnown ?
                res::GetString(L"ValueUnknown") :
                res::GetString(power.OnBattery ? L"SystemSettingsOnBattery" : L"SystemSettingsPluggedIn"));

            UsbSuspendValue().Text(res::FormatString(L"SystemSettingsPluggedInOnBatteryFormat",
                OnOff(power.UsbSelectiveSuspendPluggedIn), OnOff(power.UsbSelectiveSuspendOnBattery)));

            auto const percent = [](std::optional<uint32_t> const& value)
                {
                    return value.has_value() ?
                        res::FormatString(L"SystemSettingsPercentFormat", *value) :
                        res::GetString(L"ValueUnknown");
                };

            ProcessorValue().Text(res::FormatString(L"SystemSettingsPluggedInOnBatteryFormat",
                percent(power.ProcessorMaximumPluggedIn), percent(power.ProcessorMaximumOnBattery)));
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show the power settings.")
    }
}
