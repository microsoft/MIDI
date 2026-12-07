// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Drum names on the keys. A device says over MIDI-CI that a channel plays drums in the Default
// Drum Note Map layout (M2-125-UM), and which notes have a sound; the keys on that channel show
// the drum each one plays. Also the one-line note label the drum name sits above.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"

namespace native = ::midikeyboard;
namespace res = ::midikeyboard::resources;

namespace winrt::midikeyboard::implementation
{
    namespace
    {
        // a line of text is about this much taller than its font size
        constexpr double LineHeightFactor = 1.35;

        // roughly how wide a character is, against its font size, for the note label
        constexpr double CharacterWidthFactor = 0.56;

        constexpr double SmallestFontSize = 6.0;

        // gap kept clear at the top of the key, so a name never runs into the next key's edge
        constexpr double TopClearance = 6.0;

        // shorter than this and a name is too clipped to read
        constexpr double ShortestDrumLabel = 24.0;

        double VisibleHeight(_In_ controls::TextBlock const& label, _In_ double extra) noexcept
        {
            try
            {
                if (label == nullptr || label.Visibility() != xaml::Visibility::Visible)
                {
                    return 0.0;
                }

                return label.FontSize() * LineHeightFactor + label.Margin().Bottom + label.Margin().Top + extra;
            }
            catch (...)
            {
            }

            return 0.0;
        }
    }

    void MainWindow::ResetDrumNoteMap() noexcept
    {
        try
        {
            if (m_drumNoteMapQuery != nullptr)
            {
                m_drumNoteMapQuery->Cancel();
                m_drumNoteMapQuery = nullptr;
            }

            bool const wasShowing = m_drumNoteMap.Offered;
            m_drumNoteMap = {};

            if (wasShowing && !m_keys.empty())
            {
                LayoutKeyboard();
            }
        }
        MIDI_KEYBOARD_CATCH_AND_LOG(L"Unable to clear the drum names.")
    }

    void MainWindow::StartDrumNoteMapQuery() noexcept
    {
        try
        {
            if (m_drumNoteMapQuery != nullptr)
            {
                m_drumNoteMapQuery->Cancel();
                m_drumNoteMapQuery = nullptr;
            }

            // MIDI-CI off means no session, so nothing is asked and nothing is shown
            auto const session = m_ciPresence.Session();
            auto const connection = m_ciPresence.Connection();

            if (session == nullptr || connection == nullptr)
            {
                ApplyDrumNoteMap({});
                return;
            }

            auto const queue = m_dispatcherQueue;
            auto const weak = get_weak();
            auto const asked = std::make_shared<std::atomic<uintptr_t>>(0);

            m_drumNoteMapQuery = ::midiapp::MidiCiDrumNoteMapQuery::Start(
                session,
                connection,
                TransmitChannelIndex(),
                [weak, queue, asked](::midiapp::DrumNoteMap map)
                {
                    // this arrives on a background thread
                    if (queue == nullptr)
                    {
                        return;
                    }

                    queue.TryEnqueue([weak, asked, map]()
                        {
                            auto strong = weak.get();

                            // An answer from a query since replaced, by a channel change for one,
                            // describes a channel the keys no longer play.
                            if (strong == nullptr ||
                                reinterpret_cast<uintptr_t>(strong->m_drumNoteMapQuery.get()) != asked->load())
                            {
                                return;
                            }

                            strong->m_drumNoteMapQuery = nullptr;
                            strong->ApplyDrumNoteMap(map);
                        });
                });

            asked->store(reinterpret_cast<uintptr_t>(m_drumNoteMapQuery.get()));
        }
        MIDI_KEYBOARD_CATCH_AND_LOG(L"Unable to ask the device for its drum names.")
    }

    _Use_decl_annotations_
    void MainWindow::ApplyDrumNoteMap(::midiapp::DrumNoteMap const& map) noexcept
    {
        try
        {
            bool const changed = map.Offered != m_drumNoteMap.Offered || map.HasSound != m_drumNoteMap.HasSound;

            m_drumNoteMap = map;

            if (changed && !m_keys.empty())
            {
                LayoutKeyboard();
            }
        }
        MIDI_KEYBOARD_CATCH_AND_LOG(L"Unable to show the drum names.")
    }

    _Use_decl_annotations_
    void MainWindow::LayoutNoteLabel(
        KeyVisual& key,
        native::KeyGeometry const& geometry,
        int32_t note,
        bool show,
        double fontSize) noexcept
    {
        try
        {
            if (!show || note < 0 || note > 127)
            {
                key.NoteLabel.Visibility(xaml::Visibility::Collapsed);
                return;
            }

            auto const name = native::NoteName(note);
            auto const number = note;
            auto const text = std::wstring{ res::FormatString(L"KeyNoteLabelFormat", name, number) };

            // one line, so the size comes down until it fits across the key
            auto const room = std::max(1.0, geometry.Width - 4.0);
            auto const fitting = room / (std::max<size_t>(text.size(), 1) * CharacterWidthFactor);
            auto const size = std::min(fontSize, fitting);

            if (size < SmallestFontSize)
            {
                key.NoteLabel.Visibility(xaml::Visibility::Collapsed);
                return;
            }

            key.NoteLabel.FontSize(size);
            key.NoteLabel.TextWrapping(xaml::TextWrapping::NoWrap);
            key.NoteLabel.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, geometry.IsBlack ? 6.0 : 8.0));
            key.NoteLabel.Text(winrt::hstring{ text });
            key.NoteLabel.Visibility(xaml::Visibility::Visible);
        }
        MIDI_KEYBOARD_CATCH_AND_LOG(L"Unable to lay out a note name.")
    }

    _Use_decl_annotations_
    void MainWindow::LayoutDrumLabel(
        KeyVisual& key,
        native::KeyGeometry const& geometry,
        int32_t note,
        bool roomForLabels,
        media::Brush const& textBrush) noexcept
    {
        try
        {
            if (key.DrumLabelHost == nullptr || key.DrumLabel == nullptr)
            {
                return;
            }

            auto const hide = [&]() { key.DrumLabelHost.Visibility(xaml::Visibility::Collapsed); };

            if (!roomForLabels || !native::AppSettings::Current().ShowDrumNames() || !m_drumNoteMap.ShowsName(note))
            {
                hide();
                return;
            }

            // turned on its side, the text's height has to fit across the key
            auto const fontSize = std::min(12.0, (geometry.Width - 4.0) / LineHeightFactor);

            if (fontSize < SmallestFontSize)
            {
                hide();
                return;
            }

            auto const lineHeight = std::ceil(fontSize * LineHeightFactor);
            auto const length = geometry.Height - TopClearance - 4.0 -
                VisibleHeight(key.NoteLabel, 0.0) - VisibleHeight(key.ComputerKeyLabel, 0.0);

            if (length < ShortestDrumLabel)
            {
                hide();
                return;
            }

            auto const name = std::wstring{ L"DrumName_" } + std::to_wstring(note);

            key.DrumLabel.Text(res::GetString(name));
            key.DrumLabel.FontSize(fontSize);
            key.DrumLabel.Foreground(textBrush);
            key.DrumLabel.Width(length);
            key.DrumLabel.Height(lineHeight);

            // Laid out across, centered on the host, then turned a quarter to the left about its
            // own middle so it reads from the bottom of the key up.
            controls::Canvas::SetLeft(key.DrumLabel, (lineHeight - length) / 2.0);
            controls::Canvas::SetTop(key.DrumLabel, (length - lineHeight) / 2.0);

            key.DrumLabelHost.Width(lineHeight);
            key.DrumLabelHost.Height(length);
            key.DrumLabelHost.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 4));
            key.DrumLabelHost.Visibility(xaml::Visibility::Visible);
        }
        MIDI_KEYBOARD_CATCH_AND_LOG(L"Unable to lay out a drum name.")
    }

    _Use_decl_annotations_
    void MainWindow::OnShowDrumNamesChanged(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            if (m_suppressSettingHandlers)
            {
                return;
            }

            auto const checked = ShowDrumNamesCheckBox().IsChecked();
            auto const show = checked != nullptr && checked.Value();

            if (show == native::AppSettings::Current().ShowDrumNames())
            {
                return;
            }

            native::AppSettings::Current().ShowDrumNames(show);

            LayoutKeyboard();
        }
        MIDI_KEYBOARD_CATCH_AND_LOG(L"Unable to change the drum name display.")
    }
}
