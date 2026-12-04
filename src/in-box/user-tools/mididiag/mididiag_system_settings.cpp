// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

// The power and system settings sections, and the flagged driver packages section. The checks
// themselves are in mididiag_system_checks.cpp and mididiag_driver_checks.cpp, which the MIDI
// Troubleshooting and Repair app shares. Nothing here calls the MIDI service.

#include "pch.h"
#include "mididiag_output.h"
#include "mididiag_sections.h"
#include "mididiag_driver_checks.h"
#include "mididiag_system_checks.h"

using namespace mididiag;

namespace
{
    struct FindingText
    {
        wchar_t const* Id;
        UINT ResourceId;
    };

    // {0} in each string is the subject, {1} the value
    constexpr FindingText FindingTexts[] =
    {
        { L"required_service_disabled", IDS_FINDING_SYS_REQUIRED_SERVICE_DISABLED },
        { L"bluetooth_service_disabled", IDS_FINDING_SYS_BLUETOOTH_SERVICE_DISABLED },
        { L"app_service_disabled", IDS_FINDING_SYS_APP_SERVICE_DISABLED },
        { L"device_service_disabled", IDS_FINDING_SYS_DEVICE_SERVICE_DISABLED },
        { L"update_service_disabled", IDS_FINDING_SYS_UPDATE_SERVICE_DISABLED },
        { L"eventlog_disabled", IDS_FINDING_SYS_EVENTLOG_DISABLED },
        { L"dns_client_disabled", IDS_FINDING_SYS_DNS_CLIENT_DISABLED },
        { L"optional_service_disabled", IDS_FINDING_SYS_OPTIONAL_SERVICE_DISABLED },
        { L"midi_device_disabled", IDS_FINDING_SYS_MIDI_DEVICE_DISABLED },
        { L"composite_bus_disabled", IDS_FINDING_SYS_COMPOSITE_BUS_DISABLED },
        { L"timer_device_disabled", IDS_FINDING_SYS_TIMER_DEVICE_DISABLED },
        { L"media_device_disabled", IDS_FINDING_SYS_MEDIA_DEVICE_DISABLED },
        { L"ifeo_debugger_on_audio_program", IDS_FINDING_SYS_IFEO_DEBUGGER_ON_AUDIO_PROGRAM },
        { L"ifeo_priority_on_audio_program", IDS_FINDING_SYS_IFEO_PRIORITY_ON_AUDIO_PROGRAM },
        { L"ifeo_priority", IDS_FINDING_SYS_IFEO_PRIORITY },
        { L"ifeo_segment_heap", IDS_FINDING_SYS_IFEO_SEGMENT_HEAP },
        { L"mmcss_task_fails", IDS_FINDING_SYS_MMCSS_TASK_FAILS },
        { L"mmcss_affinity_set", IDS_FINDING_SYS_MMCSS_AFFINITY_SET },
        { L"system_responsiveness_changed", IDS_FINDING_SYS_SYSTEM_RESPONSIVENESS_CHANGED },
        { L"network_throttling_changed", IDS_FINDING_SYS_NETWORK_THROTTLING_CHANGED },
        { L"priority_separation_changed", IDS_FINDING_SYS_PRIORITY_SEPARATION_CHANGED },
        { L"global_timer_resolution", IDS_FINDING_SYS_GLOBAL_TIMER_RESOLUTION },
        { L"power_throttling_off", IDS_FINDING_SYS_POWER_THROTTLING_OFF },
        { L"qpc_frequency_unusual", IDS_FINDING_SYS_QPC_FREQUENCY_UNUSUAL },
        { L"segment_heap_system_wide", IDS_FINDING_SYS_SEGMENT_HEAP_SYSTEM_WIDE },
        { L"fault_tolerant_heap_off", IDS_FINDING_SYS_FAULT_TOLERANT_HEAP_OFF },
        { L"ltsc_edition", IDS_FINDING_SYS_LTSC_EDITION },
        { L"updates_managed_features_off", IDS_FINDING_SYS_UPDATES_MANAGED_FEATURES_OFF },
        { L"automatic_updates_off", IDS_FINDING_SYS_AUTOMATIC_UPDATES_OFF },
        { L"updates_paused_long", IDS_FINDING_SYS_UPDATES_PAUSED_LONG },
        { L"updates_paused", IDS_FINDING_SYS_UPDATES_PAUSED },
        { L"driver_updates_blocked", IDS_FINDING_SYS_DRIVER_UPDATES_BLOCKED },
        { L"domain_joined", IDS_FINDING_SYS_DOMAIN_JOINED },
        { L"device_install_blocks_midi", IDS_FINDING_SYS_DEVICE_INSTALL_BLOCKS_MIDI },
        { L"device_install_restricted", IDS_FINDING_SYS_DEVICE_INSTALL_RESTRICTED },
        { L"ipv6_disabled", IDS_FINDING_SYS_IPV6_DISABLED },
        { L"llmnr_off", IDS_FINDING_SYS_LLMNR_OFF },
        { L"controlled_folder_access_on", IDS_FINDING_SYS_CONTROLLED_FOLDER_ACCESS_ON },
        { L"arm_power_saving", IDS_FINDING_SYS_ARM_POWER_SAVING },
        { L"power_saving_plugged_in", IDS_FINDING_SYS_POWER_SAVING_PLUGGED_IN },
        { L"custom_power_plan", IDS_FINDING_SYS_CUSTOM_POWER_PLAN },
        { L"processor_maximum_below_100", IDS_FINDING_SYS_PROCESSOR_MAXIMUM_BELOW_100 },
        { L"usb_selective_suspend_on", IDS_FINDING_SYS_USB_SELECTIVE_SUSPEND_ON },
        { L"tweak_tool_found", IDS_FINDING_SYS_TWEAK_TOOL_FOUND },
        { L"profile_interval_changed", IDS_FINDING_SYS_PROFILE_INTERVAL_CHANGED },
        { L"latency_check_left_running", IDS_FINDING_SYS_LATENCY_CHECK_LEFT_RUNNING },
    };

    std::wstring TextForFinding(_In_ checks::Finding const& finding)
    {
        for (auto const& entry : FindingTexts)
        {
            if (finding.Id == entry.Id)
            {
                try
                {
                    return FormatResourceString(entry.ResourceId, finding.Subject, finding.Value);
                }
                catch (...)
                {
                    break;
                }
            }
        }

        // an id with no text yet still says what it is
        return finding.Subject.empty() ? finding.Id : finding.Id + L" " + finding.Subject;
    }

    std::wstring OptionalNumber(_In_ std::optional<uint32_t> const& value)
    {
        return value.has_value() ? std::to_wstring(*value) : std::wstring{ L"not_set" };
    }

    void WritePowerSection(_In_ checks::PowerSettings const& power)
    {
        WriteSection(MIDIDIAG_SECTION_LABEL_POWER);

        if (!power.Known)
        {
            WriteField(MIDIDIAG_FIELD_LABEL_POWER_PLAN, L"Not available");
            return;
        }

        WriteField(MIDIDIAG_FIELD_LABEL_POWER_PLAN, KeyValueText{}
            .Add(L"kind", power.PlanKind)
            .Add(L"id", power.PlanId)
            .Add(L"name", power.PlanName));

        WriteField(MIDIDIAG_FIELD_LABEL_POWER_MODE_PLUGGED_IN, power.PowerModePluggedIn);
        WriteField(MIDIDIAG_FIELD_LABEL_POWER_MODE_ON_BATTERY, power.PowerModeOnBattery);

        if (power.OnBatteryKnown)
        {
            WriteBoolField(MIDIDIAG_FIELD_LABEL_POWER_ON_BATTERY, power.OnBattery);
        }

        WriteBoolField(MIDIDIAG_FIELD_LABEL_POWER_HAS_BATTERY, power.HasBattery);
        WriteBoolField(MIDIDIAG_FIELD_LABEL_POWER_MODERN_STANDBY, power.ModernStandby);

        WriteField(MIDIDIAG_FIELD_LABEL_POWER_PROCESSOR_STATE, KeyValueText{}
            .Add(L"min_plugged_in", OptionalNumber(power.ProcessorMinimumPluggedIn))
            .Add(L"max_plugged_in", OptionalNumber(power.ProcessorMaximumPluggedIn))
            .Add(L"max_on_battery", OptionalNumber(power.ProcessorMaximumOnBattery)));

        WriteField(MIDIDIAG_FIELD_LABEL_POWER_CORE_PARKING_MIN_CORES, OptionalNumber(power.CoreParkingMinimumCoresPluggedIn));

        WriteField(MIDIDIAG_FIELD_LABEL_POWER_USB_SELECTIVE_SUSPEND, KeyValueText{}
            .Add(L"plugged_in", OptionalNumber(power.UsbSelectiveSuspendPluggedIn))
            .Add(L"on_battery", OptionalNumber(power.UsbSelectiveSuspendOnBattery)));

        WriteField(MIDIDIAG_FIELD_LABEL_POWER_PCIE_LINK_POWER, OptionalNumber(power.PcieLinkPowerManagementPluggedIn));
        WriteBoolField(MIDIDIAG_FIELD_LABEL_POWER_USB_MIDI_DEVICE_PRESENT, power.UsbMidiDevicePresent);
    }
}

bool DoSectionSystemSettings()
{
    try
    {
        auto const results = checks::RunSystemChecks();

        WritePowerSection(results.Power);

        WriteSection(MIDIDIAG_SECTION_LABEL_SYSTEM_SETTINGS);
        WriteNumberField(MIDIDIAG_FIELD_LABEL_SYSTEM_SETTING_COUNT, results.Findings.size());

        for (auto const& finding : results.Findings)
        {
            auto const severity = checks::SeverityName(finding.Level);

            WriteField(MIDIDIAG_FIELD_LABEL_SYSTEM_SETTING, KeyValueText{}
                .Add(L"id", finding.Id)
                .Add(L"severity", severity)
                .AddIfNotEmpty(L"subject", finding.Subject)
                .AddIfNotEmpty(L"value", finding.Value));

            AddFinding(finding.Id, severity, TextForFinding(finding));
        }
    }
    catch (...)
    {
        WriteError(internal::ResourceGetWString(IDS_ERROR_EXCEPTION_COLLECTING_SECTION));
        return false;
    }

    return true;
}

bool DoSectionFlaggedDriverPackages()
{
    try
    {
        auto const packages = checks::FindFlaggedDriverPackages();

        WriteSection(MIDIDIAG_SECTION_LABEL_FLAGGED_DRIVER_PACKAGES);
        WriteNumberField(MIDIDIAG_FIELD_LABEL_FLAGGED_DRIVER_PACKAGE_COUNT, packages.size());

        std::wstring inMusicList{};
        std::wstring crashList{};
        std::wstring esiList{};

        auto const append = [](std::wstring& list, std::wstring const& item)
            {
                list += list.empty() ? item : L", " + item;
            };

        for (auto const& package : packages)
        {
            WriteField(MIDIDIAG_FIELD_LABEL_FLAGGED_DRIVER_PACKAGE, KeyValueText{}
                .Add(L"family", checks::FamilyName(package.Family))
                .Add(L"inf", package.PublishedName)
                .Add(L"brand", package.Brand)
                .AddIfNotEmpty(L"provider", package.Provider)
                .AddIfNotEmpty(L"driver_ver", package.DriverVer)
                .AddBool(L"known_to_crash", package.KnownToCrash));

            auto const item = FormatResourceString(IDS_FLAGGED_DRIVER_ITEM_FORMAT,
                package.PublishedName, package.Provider, package.DriverYear);

            if (package.Family == checks::FlaggedDriverFamily::EsiMidiPort)
            {
                append(esiList, item);
            }
            else
            {
                append(inMusicList, item);

                if (package.KnownToCrash)
                {
                    append(crashList, item);
                }
            }
        }

        if (!crashList.empty())
        {
            AddFinding(L"inmusic_driver_known_to_crash", checks::SeverityName(checks::Severity::Problem),
                FormatResourceString(IDS_FINDING_DRV_INMUSIC_KNOWN_TO_CRASH, crashList));
        }

        if (!inMusicList.empty())
        {
            AddFinding(L"old_inmusic_driver", checks::SeverityName(checks::Severity::Review),
                FormatResourceString(IDS_FINDING_DRV_OLD_INMUSIC, inMusicList));
        }

        if (!esiList.empty())
        {
            AddFinding(L"esi_midiport_driver", checks::SeverityName(checks::Severity::Review),
                FormatResourceString(IDS_FINDING_DRV_ESI_MIDIPORT, esiList));
        }
    }
    catch (...)
    {
        WriteError(internal::ResourceGetWString(IDS_ERROR_EXCEPTION_COLLECTING_SECTION));
        return false;
    }

    return true;
}
