// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiAppSettings.h"

namespace midiexplorer
{
    // appearance and window placement live in the shared base, but stay reachable through the
    // app's own namespace so call sites read the same
    using midiapp::AppTheme;
    using midiapp::WindowBackdrop;
    using midiapp::WindowPlacementInfo;

    enum class ScratchPadMode : int32_t
    {
        // hex bytes, converted to UMP for the group the customer picked
        Midi1Bytes = 0,

        // 32 bit UMP words, sent exactly as typed
        UmpWords = 1
    };

    class AppSettings : public midiapp::MidiAppSettings
    {
    public:
        static AppSettings& Current() noexcept;

        void Load() noexcept;

        ScratchPadMode Mode() const noexcept { return m_mode; }
        void Mode(ScratchPadMode value) noexcept;

        bool AllowRunningStatus() const noexcept { return m_allowRunningStatus; }
        void AllowRunningStatus(bool value) noexcept;

        bool ShowSendPreview() const noexcept { return m_showSendPreview; }
        void ShowSendPreview(bool value) noexcept;

        uint32_t EditorFontPercent() const noexcept { return m_editorFontPercent; }
        void EditorFontPercent(uint32_t value) noexcept;

        // the Messages page's list of what came back after a send
        bool ShowReplies() const noexcept { return m_showReplies; }
        void ShowReplies(bool value) noexcept;

        // Replies leaves out clock, active sensing and jitter reduction timestamps
        bool RepliesHideTiming() const noexcept { return m_repliesHideTiming; }
        void RepliesHideTiming(bool value) noexcept;

        // the MIDI-CI page answers a device's subscription updates sent to this app
        bool CiAnswerSubscriptions() const noexcept { return m_ciAnswerSubscriptions; }
        void CiAnswerSubscriptions(bool value) noexcept;

        // the conversation leaves out Discovery between other apps and devices
        bool CiHideOtherDiscovery() const noexcept { return m_ciHideOtherDiscovery; }
        void CiHideOtherDiscovery(bool value) noexcept;

        // 0 the Messages page, 1 the MIDI-CI page
        uint32_t Page() const noexcept { return m_page; }
        void Page(uint32_t value) noexcept;

        // the MIDI-CI page's pane widths, in pixels; 0 for the first layout
        uint32_t CiDevicesWidth() const noexcept { return m_ciDevicesWidth; }
        void CiDevicesWidth(uint32_t value) noexcept;
        uint32_t CiInspectorWidth() const noexcept { return m_ciInspectorWidth; }
        void CiInspectorWidth(uint32_t value) noexcept;

        // how long a MIDI-CI request waits for an answer before it says "No reply"
        uint32_t CiReplyTimeoutMilliseconds() const noexcept { return m_ciReplyTimeoutMilliseconds; }
        void CiReplyTimeoutMilliseconds(uint32_t value) noexcept;

        static constexpr uint32_t DefaultCiReplyTimeoutMilliseconds = 3000;

        static constexpr uint32_t MinimumEditorFontPercent = 75;
        static constexpr uint32_t MaximumEditorFontPercent = 200;
        static constexpr uint32_t DefaultEditorFontPercent = 100;

        static constexpr double BaseEditorFontSize = 15.0;

    private:
        AppSettings() noexcept;

        ScratchPadMode m_mode{ ScratchPadMode::Midi1Bytes };
        bool m_allowRunningStatus{ false };
        bool m_showSendPreview{ false };
        uint32_t m_editorFontPercent{ DefaultEditorFontPercent };
        bool m_showReplies{ true };
        bool m_repliesHideTiming{ true };
        bool m_ciAnswerSubscriptions{ true };
        bool m_ciHideOtherDiscovery{ false };
        uint32_t m_page{ 0 };
        uint32_t m_ciReplyTimeoutMilliseconds{ DefaultCiReplyTimeoutMilliseconds };
        uint32_t m_ciDevicesWidth{ 0 };
        uint32_t m_ciInspectorWidth{ 0 };
    };
}
