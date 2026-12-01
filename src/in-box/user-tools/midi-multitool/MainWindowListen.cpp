// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Listening to MIDI: the device picker, measuring the tempo of incoming MIDI Clock on the Tempo
// and beats page, tapping the tempo with notes, and naming the chord played on a MIDI keyboard
// in Name a chord. Notes held together, or played within a second of each other, make one chord.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "CalcText.h"
#include "StringResources.h"

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;
namespace text = ::midimultitool::text;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        // notes this far apart, with none held between, start a new chord
        constexpr double NewChordSeconds = 1.0;
    }

    std::shared_ptr<ui::OutputPicker> MainWindow::MakeInputPicker()
    {
        auto picker = std::make_shared<ui::OutputPicker>(m_output,
            [weak = get_weak()]()
            {
                if (auto s = weak.get())
                {
                    s->m_clockTempo.Reset();
                    s->m_pressedNotes.clear();
                    s->ShowMeasuredTempo(std::nullopt);

                    for (auto const& picker : s->m_outputPickers)
                    {
                        picker->Sync();
                    }
                }
            }, true);

        m_outputPickers.push_back(picker);
        return picker;
    }

    _Use_decl_annotations_
    ui::Card MainWindow::BuildMidiClockCard(winrt::hstring const& page)
    {
        auto card = ui::MakeCard(res::GetString(L"ClockTitle"), L"\uE916");
        card.Body.Children().Append(ui::MakeHelp(res::GetString(L"ClockHelp")));
        card.Body.Children().Append(MakeInputPicker()->Root());

        m_clockResult = ui::MakeBigResult(res::GetString(L"ClockResultName"), CopyFor(page));
        card.Body.Children().Append(m_clockResult.Root);

        auto use = ui::MakeSmallButton(res::GetString(L"ClockUseAsSession"), L"\uE8FB", false, false);
        use.Click([weak = get_weak(), page](auto&&, auto&&)
            {
                if (auto s = weak.get(); s && s->m_measuredTempo)
                {
                    s->UseAsSessionTempo(std::round(*s->m_measuredTempo * 100.0) / 100.0, page, res::GetString(L"ClockQuestion"));
                }
            });
        m_clockResult.Actions.Children().Append(use);
        m_clockUse = use;

        m_tapFromNotes = controls::ToggleSwitch{};
        m_tapFromNotes.Header(ui::MakeFieldHeader(res::GetString(L"ClockTapFromNotes")));
        winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(m_tapFromNotes, res::GetString(L"ClockTapFromNotes"));
        card.Body.Children().Append(m_tapFromNotes);

        ShowMeasuredTempo(std::nullopt);
        return card;
    }

    _Use_decl_annotations_
    void MainWindow::ShowMeasuredTempo(std::optional<double> tempo) noexcept
    {
        try
        {
            if (!m_clockResult.Value)
            {
                return;
            }

            m_measuredTempo = tempo;

            if (m_clockUse)
            {
                m_clockUse.IsEnabled(tempo.has_value());
            }

            if (tempo)
            {
                ui::SetBigText(m_clockResult.Value, std::wstring_view{ winrt::hstring{ res::FormatString(L"TempoValueFormat", text::Number(*tempo, 2)) } });
                m_clockResult.Detail.Text(res::FormatString(L"ClockDetail", static_cast<int32_t>(m_clockTempo.ClockCount())));
            }
            else
            {
                ui::SetBigText(m_clockResult.Value, std::wstring_view{ winrt::hstring{ L"\u2014" } });
                m_clockResult.Detail.Text(res::GetString(native::AppSettings::Current().InputEndpointId().empty() ? L"ClockChooseDevice" : L"ClockWaiting"));
            }
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void MainWindow::OnMidiInput(::midicalc::InputMessage const& message, double seconds) noexcept
    {
        try
        {
            switch (message.Kind)
            {
            case ::midicalc::InputKind::Clock:
                if (auto const tempo = m_clockTempo.Clock(seconds); tempo && ++m_clocksShown % 6 == 0)
                {
                    ShowMeasuredTempo(tempo);
                }
                break;

            case ::midicalc::InputKind::Start:
                m_clockTempo.Reset();
                break;

            case ::midicalc::InputKind::Stop:
                m_clockTempo.Reset();
                break;

            case ::midicalc::InputKind::NoteOn:
            {
                if (m_tapFromNotes && m_tapFromNotes.IsOn())
                {
                    Tap();
                }

                // a new chord when nothing's held and it's been a moment since the last note
                if (m_pressedNotes.empty() && seconds - m_lastNoteOnSeconds > NewChordSeconds)
                {
                    m_heldNotes.clear();
                }

                m_lastNoteOnSeconds = seconds;

                if (std::find(m_pressedNotes.begin(), m_pressedNotes.end(), message.Note) == m_pressedNotes.end())
                {
                    m_pressedNotes.push_back(message.Note);
                }

                if (std::find(m_heldNotes.begin(), m_heldNotes.end(), message.Note) == m_heldNotes.end())
                {
                    m_heldNotes.push_back(message.Note);
                }

                UpdateNamedChord();
                break;
            }

            case ::midicalc::InputKind::NoteOff:
                // the chord stays named after the keys come up
                m_pressedNotes.erase(std::remove(m_pressedNotes.begin(), m_pressedNotes.end(), message.Note), m_pressedNotes.end());
                break;
            }
        }
        CATCH_LOG()
    }
}
