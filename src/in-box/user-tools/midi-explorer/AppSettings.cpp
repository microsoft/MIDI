// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppSettings.h"
#include "MiddleC.h"

namespace midiexplorer
{
    namespace
    {
        constexpr wchar_t SettingsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midiexplorer)";

        constexpr wchar_t ValueMode[] = L"Mode";
        constexpr wchar_t ValueAllowRunningStatus[] = L"AllowRunningStatus";
        constexpr wchar_t ValueShowSendPreview[] = L"ShowSendPreview";
        constexpr wchar_t ValueEditorFontPercent[] = L"EditorFontPercent";
        constexpr wchar_t ValueShowReplies[] = L"ShowReplies";
        constexpr wchar_t ValueRepliesHideTiming[] = L"RepliesHideTiming";
        constexpr wchar_t ValueCiAnswerSubscriptions[] = L"CiAnswerSubscriptions";
        constexpr wchar_t ValueCiHideOtherDiscovery[] = L"CiHideOtherDiscovery";
        constexpr wchar_t ValuePage[] = L"Page";
        constexpr wchar_t ValueCiReplyTimeout[] = L"CiReplyTimeoutMilliseconds";
        constexpr wchar_t ValueCiDevicesWidth[] = L"CiDevicesWidth";
        constexpr wchar_t ValueCiInspectorWidth[] = L"CiInspectorWidth";

        // MIDI Explorer was the MIDI Scratch Pad. Its settings are copied across once, the first
        // time MIDI Explorer starts, and the old key is left for anyone who goes back.
        constexpr wchar_t ScratchPadSettingsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midiscratchpad)";

        void CopyScratchPadSettingsOnce() noexcept
        {
            wil::unique_hkey existing{};
            if (::RegOpenKeyExW(HKEY_CURRENT_USER, SettingsKeyPath, 0, KEY_READ, existing.put()) == ERROR_SUCCESS)
            {
                return;
            }

            wil::unique_hkey oldKey{};
            if (::RegOpenKeyExW(HKEY_CURRENT_USER, ScratchPadSettingsKeyPath, 0, KEY_READ, oldKey.put()) != ERROR_SUCCESS)
            {
                return;
            }

            wil::unique_hkey newKey{};
            if (::RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKeyPath, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, newKey.put(), nullptr) != ERROR_SUCCESS)
            {
                return;
            }

            LOG_IF_WIN32_ERROR(::RegCopyTreeW(oldKey.get(), nullptr, newKey.get()));
        }
    }

    AppSettings::AppSettings() noexcept :
        midiapp::MidiAppSettings(SettingsKeyPath)
    {
    }

    AppSettings& AppSettings::Current() noexcept
    {
        static AppSettings instance{};
        return instance;
    }

    void AppSettings::Load() noexcept
    {
        CopyScratchPadSettingsOnce();
        LoadShared();
        midiapp::middlec::Initialize(SettingsKeyPath);

        auto const mode = ReadDword(ValueMode, static_cast<uint32_t>(ScratchPadMode::Midi1Bytes));
        m_mode = (mode <= static_cast<uint32_t>(ScratchPadMode::UmpWords))
            ? static_cast<ScratchPadMode>(mode)
            : ScratchPadMode::Midi1Bytes;

        m_allowRunningStatus = ReadDword(ValueAllowRunningStatus, 0) != 0;
        m_showSendPreview = ReadDword(ValueShowSendPreview, 0) != 0;

        auto const font = ReadDword(ValueEditorFontPercent, DefaultEditorFontPercent);
        m_editorFontPercent = std::clamp(font, MinimumEditorFontPercent, MaximumEditorFontPercent);

        m_showReplies = ReadDword(ValueShowReplies, 1) != 0;
        m_repliesHideTiming = ReadDword(ValueRepliesHideTiming, 1) != 0;
        m_ciAnswerSubscriptions = ReadDword(ValueCiAnswerSubscriptions, 1) != 0;
        m_ciHideOtherDiscovery = ReadDword(ValueCiHideOtherDiscovery, 0) != 0;
        m_page = ReadDword(ValuePage, 0) == 1 ? 1u : 0u;
        m_ciReplyTimeoutMilliseconds = std::clamp(ReadDword(ValueCiReplyTimeout, DefaultCiReplyTimeoutMilliseconds), 1000u, 60000u);

        // anything out of range is ignored rather than trusted; the page lays itself out again
        auto const devices = ReadDword(ValueCiDevicesWidth, 0);
        m_ciDevicesWidth = devices >= 200 && devices <= 2000 ? devices : 0;
        auto const inspector = ReadDword(ValueCiInspectorWidth, 0);
        m_ciInspectorWidth = inspector >= 300 && inspector <= 4000 ? inspector : 0;
    }

    void AppSettings::CiDevicesWidth(uint32_t value) noexcept
    {
        m_ciDevicesWidth = value;
        WriteDword(ValueCiDevicesWidth, value);
    }

    void AppSettings::CiInspectorWidth(uint32_t value) noexcept
    {
        m_ciInspectorWidth = value;
        WriteDword(ValueCiInspectorWidth, value);
    }

    void AppSettings::RepliesHideTiming(bool value) noexcept
    {
        m_repliesHideTiming = value;
        WriteDword(ValueRepliesHideTiming, value ? 1u : 0u);
    }

    void AppSettings::CiAnswerSubscriptions(bool value) noexcept
    {
        m_ciAnswerSubscriptions = value;
        WriteDword(ValueCiAnswerSubscriptions, value ? 1u : 0u);
    }

    void AppSettings::CiHideOtherDiscovery(bool value) noexcept
    {
        m_ciHideOtherDiscovery = value;
        WriteDword(ValueCiHideOtherDiscovery, value ? 1u : 0u);
    }

    void AppSettings::ShowReplies(bool value) noexcept
    {
        m_showReplies = value;
        WriteDword(ValueShowReplies, value ? 1u : 0u);
    }

    void AppSettings::Page(uint32_t value) noexcept
    {
        m_page = value == 1 ? 1u : 0u;
        WriteDword(ValuePage, m_page);
    }

    void AppSettings::CiReplyTimeoutMilliseconds(uint32_t value) noexcept
    {
        m_ciReplyTimeoutMilliseconds = std::clamp(value, 1000u, 60000u);
        WriteDword(ValueCiReplyTimeout, m_ciReplyTimeoutMilliseconds);
    }

    void AppSettings::Mode(ScratchPadMode value) noexcept
    {
        m_mode = value;
        WriteDword(ValueMode, static_cast<uint32_t>(value));
    }

    void AppSettings::AllowRunningStatus(bool value) noexcept
    {
        m_allowRunningStatus = value;
        WriteDword(ValueAllowRunningStatus, value ? 1u : 0u);
    }

    void AppSettings::ShowSendPreview(bool value) noexcept
    {
        m_showSendPreview = value;
        WriteDword(ValueShowSendPreview, value ? 1u : 0u);
    }

    void AppSettings::EditorFontPercent(uint32_t value) noexcept
    {
        m_editorFontPercent = std::clamp(value, MinimumEditorFontPercent, MaximumEditorFontPercent);
        WriteDword(ValueEditorFontPercent, m_editorFontPercent);
    }
}
