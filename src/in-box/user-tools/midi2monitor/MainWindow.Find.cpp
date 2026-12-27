// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ChoiceList.h"
#include "MiddleC.h"
#include "NoteNames.h"
#include "PopupBackdrop.h"
#include "StringResources.h"

namespace native = ::midi2monitor;
namespace res = ::midi2monitor::resources;

namespace winrt::midi2monitor::implementation
{
    namespace
    {
        enum class ValueKind { None, Note, Controller };
        using Kind = native::SearchMessageKind;

        struct FindChoice
        {
            Kind MessageKind;
            uint8_t Code;
            ValueKind Value;
            wchar_t const* Label;
        };

        constexpr FindChoice Choices[]
        {
            { Kind::ChannelVoice, 0x9, ValueKind::Note, L"FilterVoiceNoteOn" },
            { Kind::ChannelVoice, 0x8, ValueKind::Note, L"FilterVoiceNoteOff" },
            { Kind::ChannelVoice, 0xA, ValueKind::Note, L"FilterVoicePolyPressure" },
            { Kind::ChannelVoice, 0xB, ValueKind::Controller, L"FilterVoiceControlChange" },
            { Kind::ChannelVoice, 0xC, ValueKind::None, L"FilterVoiceProgramChange" },
            { Kind::ChannelVoice, 0xD, ValueKind::None, L"FilterVoiceChannelPressure" },
            { Kind::ChannelVoice, 0xE, ValueKind::None, L"FilterVoicePitchBend" },
            { Kind::ChannelVoice, 0x0, ValueKind::Note, L"FindRegisteredPerNote" },
            { Kind::ChannelVoice, 0x1, ValueKind::Note, L"FindAssignablePerNote" },
            { Kind::ChannelVoice, 0x6, ValueKind::Note, L"FindPerNotePitchBend" },
            { Kind::ChannelVoice, 0xF, ValueKind::Note, L"FindPerNoteManagement" },
            { Kind::ChannelVoice, 0x2, ValueKind::None, L"FindRegisteredController" },
            { Kind::ChannelVoice, 0x3, ValueKind::None, L"FindAssignableController" },
            { Kind::ChannelVoice, 0x4, ValueKind::None, L"FindRelativeRegisteredController" },
            { Kind::ChannelVoice, 0x5, ValueKind::None, L"FindRelativeAssignableController" },
            { Kind::System, 0xF1, ValueKind::None, L"FilterSystemTimeCode" },
            { Kind::System, 0xF2, ValueKind::None, L"FilterSystemSongPosition" },
            { Kind::System, 0xF3, ValueKind::None, L"FilterSystemSongSelect" },
            { Kind::System, 0xF6, ValueKind::None, L"FilterSystemTuneRequest" },
            { Kind::System, 0xF8, ValueKind::None, L"FilterSystemClock" },
            { Kind::System, 0xFA, ValueKind::None, L"FindSystemStart" },
            { Kind::System, 0xFB, ValueKind::None, L"FindSystemContinue" },
            { Kind::System, 0xFC, ValueKind::None, L"FindSystemStop" },
            { Kind::System, 0xFE, ValueKind::None, L"FilterSystemActiveSensing" },
            { Kind::System, 0xFF, ValueKind::None, L"FilterSystemReset" },
            { Kind::PacketType, 0x0, ValueKind::None, L"FilterTypeUtility" },
            { Kind::PacketType, 0x3, ValueKind::None, L"FilterTypeSysEx7" },
            { Kind::PacketType, 0x5, ValueKind::None, L"FilterTypeData128" },
            { Kind::PacketType, 0xD, ValueKind::None, L"FilterTypeFlexData" },
            { Kind::PacketType, 0xF, ValueKind::None, L"FilterTypeStream" },
        };
    }

    _Use_decl_annotations_
    void MainWindow::OnFindAcceleratorInvoked(xaml::Input::KeyboardAccelerator const&, xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        args.Handled(true);
        OpenFind();
    }

    _Use_decl_annotations_
    void MainWindow::OnFindNextAcceleratorInvoked(xaml::Input::KeyboardAccelerator const&, xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args)
    {
        args.Handled(true);
        if (FindFlyout().IsOpen())
        {
            return;
        }
        if (m_activeFind)
        {
            FindNextMessage();
        }
        else
        {
            OpenFind();
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnFindClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        OpenFind();
    }

    void MainWindow::OpenFind() noexcept
    {
        try
        {
            if (FindFlyout().IsOpen())
            {
                return;
            }

            auto const picker = FindType();
            if (picker.Items().Size() == 0)
            {
                for (auto const& choice : Choices)
                {
                    ::midiapp::AppendChoice(picker.Items(), res::GetString(choice.Label));
                }
            }

            picker.SelectedIndex(m_activeFindType);
            FindValue().Text(m_activeFind && m_activeFind->Number ?
                winrt::to_hstring(*m_activeFind->Number) : winrt::hstring{});
            FindValueError().Visibility(xaml::Visibility::Collapsed);
            ::midiapp::UseMenuBackdrop(FindFlyout());
            FindFlyout().ShowAt(FindButton());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open Find.")
    }

    _Use_decl_annotations_
    void MainWindow::OnFindOpened(foundation::IInspectable const&, foundation::IInspectable const&)
    {
        FindType().Focus(xaml::FocusState::Programmatic);
    }

    _Use_decl_annotations_
    void MainWindow::OnFindTypeChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const&)
    {
        auto const index = sender.as<controls::ComboBox>().SelectedIndex();
        if (index < 0 || static_cast<size_t>(index) >= std::size(Choices))
        {
            return;
        }

        auto const kind = Choices[index].Value;
        auto const box = FindValue();
        box.Text(L"");
        FindValueError().Visibility(xaml::Visibility::Collapsed);
        if (kind == ValueKind::None)
        {
            box.Visibility(xaml::Visibility::Collapsed);
            return;
        }

        auto const note = kind == ValueKind::Note;
        auto const label = res::GetString(note ? L"FindNoteLabel" : L"FindControllerLabel");
        box.Header(winrt::box_value(label));
        xaml::Automation::AutomationProperties::SetName(box, label);
        box.PlaceholderText(res::GetString(note ? L"FindNoteHint" : L"FindControllerHint"));
        box.Visibility(xaml::Visibility::Visible);
    }

    _Use_decl_annotations_
    void MainWindow::OnFindValueChanged(foundation::IInspectable const&, controls::TextChangedEventArgs const&)
    {
        FindValueError().Visibility(xaml::Visibility::Collapsed);
    }

    _Use_decl_annotations_
    void MainWindow::OnFindValueKeyDown(foundation::IInspectable const&, xaml::Input::KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
        {
            args.Handled(true);
            SubmitFind();
        }
    }

    _Use_decl_annotations_
    void MainWindow::OnFindNextClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        SubmitFind();
    }

    _Use_decl_annotations_
    void MainWindow::OnFindCancelClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        FindFlyout().Hide();
    }

    void MainWindow::SubmitFind() noexcept
    {
        try
        {
            auto const index = FindType().SelectedIndex();
            if (index < 0 || static_cast<size_t>(index) >= std::size(Choices))
            {
                return;
            }

            auto const& choice = Choices[index];
            native::MessageSearch search{ choice.MessageKind, choice.Code };
            auto const input = FindValue().Text();
            auto const text = ::midiapp::notenames::Trim(input);
            if (choice.Value != ValueKind::None && !text.empty())
            {
                auto const note = choice.Value == ValueKind::Note;
                auto const number = note ?
                    ::midiapp::ParseNoteNumber(text, ::midiapp::middlec::LowestOctave()) :
                    ::midiapp::notenames::ReadWhole(text);
                if (!number || *number < 0 || *number > 127)
                {
                    FindValueError().Text(res::GetString(note ? L"FindInvalidNote" : L"FindInvalidController"));
                    FindValueError().Visibility(xaml::Visibility::Visible);
                    FindValue().Focus(xaml::FocusState::Programmatic);
                    return;
                }
                search.Number = static_cast<uint8_t>(*number);
            }

            m_activeFindType = index;
            m_activeFind = search;
            FindFlyout().Hide();
            FindNextMessage();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the Find criteria.")
    }

    void MainWindow::FindNextMessage() noexcept
    {
        try
        {
            if (!m_activeFind || !m_listSource)
            {
                return;
            }

            auto const list = MessagesListView();
            auto const selected = list.SelectedItem().try_as<winrt::midi2monitor::MidiMessageViewModel>();
            auto const after = selected ? std::optional<uint64_t>{ selected.Sequence() } : std::nullopt;

            // Capture can move the visible list between the search and XAML lookup. Use the
            // record's sequence, not its old index, and never select a replacement at that index.
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                auto const match = m_pipeline.FindNextVisible(*m_activeFind, after);
                if (!match)
                {
                    break;
                }

                m_listSource->Refresh();
                auto const position = m_pipeline.VisibleIndexOf(*match);
                if (!position || *position >= m_listSource->Size())
                {
                    continue;
                }
                auto const row = m_listSource->GetAt(static_cast<uint32_t>(*position))
                    .as<winrt::midi2monitor::MidiMessageViewModel>();
                if (row.Sequence() != *match)
                {
                    continue;
                }

                m_messageListScrollToEndPending = false;
                FindStatus().IsOpen(false);
                list.SelectedItems().Clear();
                list.SelectedItem(row);
                list.ScrollIntoView(row);
                return;
            }

            auto const status = FindStatus();
            status.Message(res::GetString(after ? L"FindNoFurtherMatch" : L"FindNoMatch"));
            status.IsOpen(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find the next message.")
    }
}
