// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Checks for Windows settings that people change by hand, or that tweak guides and "debloat"
// tools change for them, and that can break MIDI or audio, or keep MIDI fixes from arriving.
//
// mididiag and the MIDI Troubleshooting and Repair app both compile this file, so they report
// the same things. It uses only Win32 and the C++ standard library: no WinRT, no WIL and no
// resources. Each finding has a stable id, and each tool supplies its own text for it.
//
// Everything here only reads. Nothing needs to run elevated, but a few values may be missing
// when it isn't.

#include <windows.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mididiag::checks
{
    enum class Severity : uint8_t
    {
        // worth knowing, for example a sign that a tweak tool was used
        Info = 0,

        // breaks one feature, keeps MIDI fixes from arriving, or is a common cause of problems
        // that are hard to find
        Review = 1,

        // known to break MIDI or audio
        Problem = 2
    };

    struct Finding
    {
        // stable and machine-readable, such as "required_service_disabled"
        std::wstring Id{};

        Severity Level{ Severity::Info };

        // what it's about: a service, a program, a device or a task. Can be empty.
        std::wstring Subject{};

        // the value that was found, as Windows stores it. Can be empty.
        std::wstring Value{};
    };

    // Machine-readable names for the power plan kinds and the Settings power modes.
    namespace power
    {
        inline constexpr wchar_t PlanBalanced[] = L"balanced";
        inline constexpr wchar_t PlanHighPerformance[] = L"high_performance";
        inline constexpr wchar_t PlanPowerSaver[] = L"power_saver";
        inline constexpr wchar_t PlanUltimatePerformance[] = L"ultimate_performance";
        inline constexpr wchar_t PlanAtlas[] = L"atlas";
        inline constexpr wchar_t PlanReviOs[] = L"revios";
        inline constexpr wchar_t PlanBitsum[] = L"bitsum_highest_performance";
        inline constexpr wchar_t PlanCustom[] = L"custom";

        // The Settings power mode only applies to the Balanced plan. With any other plan it's
        // "not_used", whatever Windows still has stored for it.
        inline constexpr wchar_t ModeNotUsed[] = L"not_used";
        inline constexpr wchar_t ModeBestEfficiency[] = L"best_power_efficiency";
        inline constexpr wchar_t ModeBalanced[] = L"balanced";
        inline constexpr wchar_t ModeBestPerformance[] = L"best_performance";
        inline constexpr wchar_t ModeUnknown[] = L"unknown";
    }

    struct PowerSettings
    {
        bool Known{ false };

        // the plan's GUID as text, its own name, and one of the power::Plan names
        std::wstring PlanId{};
        std::wstring PlanName{};
        std::wstring PlanKind{};

        // one of the power::Mode names, plugged in and on battery
        std::wstring PowerModePluggedIn{};
        std::wstring PowerModeOnBattery{};

        bool OnBatteryKnown{ false };
        bool OnBattery{ false };

        bool HasBattery{ false };
        bool ModernStandby{ false };

        // percent, from the active plan
        std::optional<uint32_t> ProcessorMinimumPluggedIn{};
        std::optional<uint32_t> ProcessorMaximumPluggedIn{};
        std::optional<uint32_t> ProcessorMaximumOnBattery{};
        std::optional<uint32_t> CoreParkingMinimumCoresPluggedIn{};

        // 1 = on, 0 = off
        std::optional<uint32_t> UsbSelectiveSuspendPluggedIn{};
        std::optional<uint32_t> UsbSelectiveSuspendOnBattery{};

        // 0 = off, 1 = moderate, 2 = maximum power savings
        std::optional<uint32_t> PcieLinkPowerManagementPluggedIn{};

        // a USB device with a MIDI interface is connected
        bool UsbMidiDevicePresent{ false };

        bool Arm64{ false };
    };

    struct Results
    {
        std::vector<Finding> Findings{};
        PowerSettings Power{};
    };

    // Blocking: reads the registry, the device tree and the power settings. Takes well under a
    // second. Never throws.
    Results RunSystemChecks() noexcept;

    // "info", "review" or "problem"
    std::wstring_view SeverityName(_In_ Severity const severity) noexcept;
}
