// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Chord chart: every chord type the Multitool knows, on one root, a family at a time. Each shows
// its notes on a keyboard and its easiest shape for the instrument chosen, like the fingering
// guide in a keyboard's manual or a guitar chord book. Select one to see it on the Chords and
// scales page.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "ChordPictures.h"
#include "StringResources.h"

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;
namespace theory = ::midiapp;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        constexpr double TileWidth = 196.0;

        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }
    }

    void MainWindow::BuildChordChartPage()
    {
        auto columns = std::make_shared<ui::CardColumns>();
        auto card = ui::MakeCard(res::GetString(L"ChartTitle"), L"\uE80A");
        card.Body.Children().Append(ui::MakeHelp(res::GetString(L"ChartHelp")));

        std::vector<winrt::hstring> roots{};

        for (uint8_t pitchClass = 0; pitchClass < 12; ++pitchClass)
        {
            roots.push_back(winrt::hstring{ theory::NoteNameInKey(pitchClass, nullptr) });
        }

        std::vector<winrt::hstring> tunings{};

        for (auto const& tuning : theory::StringTunings())
        {
            tunings.push_back(res::GetString(tuning.NameKey));
        }

        m_chartRoot = ui::MakeComboBox(res::GetString(L"ChartRootLabel"), roots, 0, 90);
        m_chartTuning = ui::MakeComboBox(res::GetString(L"ChartTuningLabel"), tunings, native::AppSettings::Current().StringTuning(), 260);
        card.Body.Children().Append(ui::MakeFieldRow({ m_chartRoot, m_chartTuning }));

        m_chartFamilies = controls::StackPanel{};
        m_chartFamilies.Spacing(12);
        card.Body.Children().Append(m_chartFamilies);

        m_chartRoot.SelectionChanged([weak = get_weak()](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->UpdateChordChart();
                }
            });

        m_chartTuning.SelectionChanged([weak = get_weak()](auto&&, auto&&)
            {
                auto s = weak.get();

                if (!s || s->m_chartTuning.SelectedIndex() < 0)
                {
                    return;
                }

                // the Guitar and strings page follows, so both show the same instrument
                if (s->m_stringTuning && s->m_stringTuning.SelectedIndex() != s->m_chartTuning.SelectedIndex())
                {
                    s->m_stringTuning.SelectedIndex(s->m_chartTuning.SelectedIndex());
                }
                else
                {
                    native::AppSettings::Current().StringTuning(s->m_chartTuning.SelectedIndex());
                }

                s->UpdateChordChart();
            });

        columns->Add(card, 0, true);
        ChordChartPage().Children().Append(columns->Root());
        m_columns.push_back(columns);

        // filled in when the page is first shown, since finding every shape takes a moment
        m_chartStale = true;
    }

    void MainWindow::UpdateChordChart() noexcept
    {
        try
        {
            if (!m_chartFamilies)
            {
                return;
            }

            // only the page that shows does the work; the rest waits for it
            if (m_page != native::MultitoolPage::ChordChart)
            {
                m_chartStale = true;
                return;
            }

            m_chartStale = false;
            m_chartFamilies.Children().Clear();

            auto const root = static_cast<uint8_t>((std::max)(m_chartRoot.SelectedIndex(), 0));
            auto const& tuning = theory::TuningInfo(static_cast<theory::StringTuning>(native::AppSettings::Current().StringTuning()));
            auto const capo = native::AppSettings::Current().Capo();

            if (m_chartTuning.SelectedIndex() != native::AppSettings::Current().StringTuning())
            {
                m_chartTuning.SelectedIndex(native::AppSettings::Current().StringTuning());
            }

            for (auto const& family : theory::ChordFamilies())
            {
                m_chartFamilies.Children().Append(ui::MakeFieldHeader(res::GetString(family.NameKey)));

                controls::VariableSizedWrapGrid tiles{};
                tiles.Orientation(controls::Orientation::Horizontal);
                tiles.ItemWidth(TileWidth + 8.0);
                winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(tiles, res::GetString(family.NameKey));

                for (auto const type : family.Types)
                {
                    theory::ChordSymbol const chord{ root, type, std::nullopt };
                    auto const name = theory::ChordName(chord, nullptr);
                    auto const notes = theory::ChordNotes(chord);

                    auto const noteNames = ChordPitchClassNames(chord);

                    controls::Button tile{};
                    tile.Width(TileWidth);
                    tile.Margin(xaml::Thickness{ 0, 0, 8, 8 });
                    tile.Padding(xaml::Thickness{ 10, 8, 10, 10 });
                    tile.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);

                    controls::StackPanel content{};
                    content.Spacing(6);

                    controls::TextBlock title{};
                    title.Text(name);
                    title.FontSize(18);
                    title.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                    content.Children().Append(title);

                    controls::TextBlock detail{};
                    detail.Text(noteNames);
                    detail.FontSize(12);
                    detail.Foreground(Brush(L"TextFillColorSecondaryBrush"));
                    content.Children().Append(detail);

                    controls::Viewbox keys{};
                    keys.Width(TileWidth - 24.0);
                    keys.Height(40);
                    keys.Stretch(media::Stretch::Uniform);
                    keys.HorizontalAlignment(xaml::HorizontalAlignment::Left);
                    keys.Child(theory::MakeMiniKeyboard(notes, res::FormatString(L"ChartKeysName", name), &Brush));
                    content.Children().Append(keys);

                    auto const pitchClasses = theory::ChordPitchClasses(chord);
                    auto const shapes = theory::ChordVoicings(tuning, pitchClasses, root, capo, 1);

                    if (shapes.empty())
                    {
                        controls::TextBlock none{};
                        none.Text(res::GetString(L"ChartNoShape"));
                        none.FontSize(12);
                        none.Foreground(Brush(L"TextFillColorTertiaryBrush"));
                        content.Children().Append(none);
                    }
                    else
                    {
                        auto const shapeName = res::FormatString(L"StringsShapeName", name, theory::ShapeText(shapes.front()));
                        auto box = theory::MakeChordBox(tuning, shapes.front(), shapeName, &Brush);
                        box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
                        content.Children().Append(box);
                    }

                    tile.Content(content);
                    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(tile, res::FormatString(L"ChartTileName", name, noteNames));

                    tile.Click([weak = get_weak(), chord](auto&&, auto&&)
                        {
                            if (auto s = weak.get(); s && s->m_chordText)
                            {
                                s->m_chordText.Text(theory::ChordName(chord, nullptr));
                                s->ShowPage(native::MultitoolPage::Chords);
                            }
                        });

                    tiles.Children().Append(tile);
                }

                m_chartFamilies.Children().Append(tiles);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to draw the chord chart.")
    }
}
