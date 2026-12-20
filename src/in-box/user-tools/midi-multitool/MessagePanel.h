// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI messages under an answer: each one with its label and its UMP words or MIDI 1.0
// bytes, a choice of format, Copy, Open in MIDI Explorer and, when the page can send them, Play.
// Every card that works out notes or chords shows one, so the messages are always in view.

#include "CalcMessages.h"
#include "CardBuilder.h"
#include "OutputPicker.h"

namespace midimultitool::ui
{
    class MessagePanel
    {
    public:
        // copyLabel names the messages in History, such as "Messages for Dm7/G". formatChanged
        // is called after the customer picks another format, so the page can build them again.
        MessagePanel(_In_ winrt::hstring const& name, _In_ CopyHandler const& copy, _In_ std::function<void()> const& formatChanged);
        MessagePanel(MessagePanel const&) = delete;
        MessagePanel& operator=(MessagePanel const&) = delete;

        controls::StackPanel Root() const noexcept { return m_root; }

        // the format chosen in this panel, which every panel shares and the app remembers
        midicalc::MessageFormat Format() const noexcept;

        void Show(_In_ std::vector<midicalc::MidiMessage> const& messages, _In_ winrt::hstring const& copyLabel);

        // Shows Play, which calls play. Its drop-down holds picker, to choose where Play sends.
        // Without play there's no Play; without picker Play has no drop-down, for a page that
        // picks the device itself.
        void SetPlay(_In_ std::function<void()> const& play, _In_opt_ std::shared_ptr<OutputPicker> const& picker);

        // After another panel changed the format, or the session changed.
        void SyncFormat();

    private:
        controls::StackPanel m_root{ nullptr };
        controls::Grid m_list{ nullptr };
        controls::TextBlock m_empty{ nullptr };
        controls::Button m_copy{ nullptr };
        controls::Button m_scratchPad{ nullptr };
        controls::SplitButton m_play{ nullptr };
        controls::Button m_playPlain{ nullptr };
        std::shared_ptr<OutputPicker> m_picker{};
        std::shared_ptr<Segmented> m_format{};
        std::vector<midicalc::MidiMessage> m_messages{};
        winrt::hstring m_copyLabel{};
        CopyHandler m_copyHandler{};
        std::function<void()> m_formatChanged{};
        std::function<void()> m_playHandler{};
    };
}
