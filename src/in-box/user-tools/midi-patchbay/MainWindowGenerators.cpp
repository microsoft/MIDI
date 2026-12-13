// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogParts.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

using namespace winrt::Microsoft::UI::Xaml;

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        using patchbay::parts::Card;
        using patchbay::parts::Heading;
        using patchbay::parts::HeadingHint;
        using patchbay::parts::RoundedTempo;

        // A line that follows a setting, such as how long a sweep takes at this tempo.
        controls::TextBlock GeneratorCaption()
        {
            controls::TextBlock block{};

            block.FontSize(12);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Margin(xaml::ThicknessHelper::FromLengths(0, 4, 0, 0));
            block.Foreground(patchbay::ThemeBrushes::Current().Get(L"TextFillColorSecondaryBrush"));

            return block;
        }

        controls::NumberBox GeneratorNumberBox(
            _In_ winrt::hstring const& header,
            _In_ double minimum,
            _In_ double maximum,
            _In_ double value)
        {
            auto box = patchbay::parts::NumberBox(header, minimum, maximum, value, 10);

            box.Width(150);

            return box;
        }

        // Sixteen choices counted from 1 on screen and stored from 0, for a group or a channel.
        controls::ComboBox SixteenChoices(
            _In_ winrt::hstring const& header,
            _In_ wchar_t const* itemFormat,
            _In_ int32_t selected)
        {
            controls::ComboBox box{};

            box.Header(winrt::box_value(header));
            box.MinWidth(150);

            for (int32_t i = 0; i < 16; i++)
            {
                ::midiapp::AppendChoice(box.Items(), resources::FormatString(itemFormat, i + 1));
            }

            box.SelectedIndex(std::clamp(selected, 0, 15));

            return box;
        }

        controls::StackPanel GeneratorRow()
        {
            controls::StackPanel row{};

            row.Orientation(controls::Orientation::Horizontal);
            row.Spacing(16);

            return row;
        }

        // What an LFO's number means for each kind, so changing the kind only resets it when the
        // old number would mean something else.
        int32_t NumberMeaning(_In_ midiapp::ValueMessageKind kind) noexcept
        {
            switch (kind)
            {
            case midiapp::ValueMessageKind::ControlChange:          return 1;
            case midiapp::ValueMessageKind::PolyPressure:           return 2;
            case midiapp::ValueMessageKind::RegisteredController:
            case midiapp::ValueMessageKind::AssignableController:   return 3;
            default:                                                return 0;
            }
        }
    }

    void MainWindow::BuildLfoGeneratorSections() noexcept
    {
        try
        {
            auto weak = get_weak();
            auto const content = BlockDialogContent();
            auto const& lfo = m_editingSettings.Lfo;

            // ---------------------------------------------------- shape and rate
            {
                controls::StackPanel body{};
                body.Spacing(4);

                body.Children().Append(Heading(resources::GetString(L"GeneratorSectionWave")));

                auto row = GeneratorRow();

                controls::ComboBox wave{};

                wave.Header(winrt::box_value(resources::GetString(L"GeneratorWave")));
                wave.MinWidth(170);

                for (size_t i = 0; i < std::size(midiapp::LfoWaveOrder); i++)
                {
                    ::midiapp::AppendChoice(wave.Items(), patchbay::DescribeLfoWave(midiapp::LfoWaveOrder[i]));

                    if (midiapp::LfoWaveOrder[i] == lfo.Wave)
                    {
                        wave.SelectedIndex(static_cast<int32_t>(i));
                    }
                }

                wave.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                    {
                        auto s = weak.get();
                        auto const combo = sender.try_as<controls::ComboBox>();

                        if (s == nullptr || combo == nullptr || combo.SelectedIndex() < 0 ||
                            static_cast<size_t>(combo.SelectedIndex()) >= std::size(midiapp::LfoWaveOrder))
                        {
                            return;
                        }

                        s->m_editingSettings.Lfo.Wave = midiapp::LfoWaveOrder[combo.SelectedIndex()];
                        s->UpdateBlockSummary();
                    });

                row.Children().Append(wave);

                // The musical lengths, and whatever else a file asked for.
                std::vector<double> lengths(std::begin(midiapp::LfoRateChoices), std::end(midiapp::LfoRateChoices));

                if (std::none_of(lengths.begin(), lengths.end(),
                    [&lfo](double length) { return std::abs(length - lfo.BeatsPerCycle) < 0.0001; }))
                {
                    lengths.push_back(lfo.BeatsPerCycle);
                }

                controls::ComboBox rate{};

                rate.Header(winrt::box_value(resources::GetString(L"GeneratorRate")));
                rate.MinWidth(150);

                for (size_t i = 0; i < lengths.size(); i++)
                {
                    ::midiapp::AppendChoice(rate.Items(), patchbay::DescribeLfoLength(lengths[i]));

                    if (std::abs(lengths[i] - lfo.BeatsPerCycle) < 0.0001)
                    {
                        rate.SelectedIndex(static_cast<int32_t>(i));
                    }
                }

                rate.SelectionChanged([weak, lengths](foundation::IInspectable const& sender, auto&&)
                    {
                        auto s = weak.get();
                        auto const combo = sender.try_as<controls::ComboBox>();

                        if (s == nullptr || combo == nullptr || combo.SelectedIndex() < 0 ||
                            static_cast<size_t>(combo.SelectedIndex()) >= lengths.size())
                        {
                            return;
                        }

                        s->m_editingSettings.Lfo.BeatsPerCycle = lengths[static_cast<size_t>(combo.SelectedIndex())];
                        s->RefreshGeneratorCaptions();
                        s->UpdateBlockSummary();
                    });

                row.Children().Append(rate);

                auto tempo = GeneratorNumberBox(resources::GetString(L"GeneratorBeatsPerMinute"),
                    patchbay::MinimumGeneratorBeatsPerMinute, patchbay::MaximumGeneratorBeatsPerMinute,
                    lfo.BeatsPerMinute);

                tempo.Width(220);

                tempo.ValueChanged([weak](auto&&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        auto s = weak.get();

                        if (s == nullptr || std::isnan(args.NewValue()))
                        {
                            return;
                        }

                        s->m_editingSettings.Lfo.BeatsPerMinute = RoundedTempo(args.NewValue());
                        s->RefreshGeneratorCaptions();
                        s->UpdateBlockSummary();
                    });

                // Kept for when the clock is taken away again.
                tempo.IsEnabled(!LfoFollowsClock(m_editingBlockId));

                row.Children().Append(tempo);
                body.Children().Append(row);

                m_lfoRateCaption = GeneratorCaption();
                body.Children().Append(m_lfoRateCaption);

                content.Children().Append(Card(body));
            }

            // ------------------------------------------------------------ range
            {
                controls::StackPanel body{};
                body.Spacing(4);

                body.Children().Append(Heading(resources::GetString(L"GeneratorSectionRange")));
                body.Children().Append(HeadingHint(resources::GetString(L"GeneratorRangeHint")));

                auto row = GeneratorRow();

                auto const addEnd = [weak, &row](winrt::hstring const& header, int32_t hundredths, bool isLowest)
                    {
                        auto const scale = patchbay::ShownScale();
                        auto const decimals = patchbay::ShownDecimals();

                        auto box = GeneratorNumberBox(header, 0, scale == patchbay::ValueScale::Percent ? 100 : 127,
                            patchbay::DisplayFromHundredths(hundredths, scale, decimals));

                        winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter{};

                        formatter.IntegerDigits(1);
                        formatter.FractionDigits(decimals);
                        formatter.IsGrouped(false);
                        box.NumberFormatter(formatter);

                        box.ValueChanged([weak, isLowest](auto&&, controls::NumberBoxValueChangedEventArgs const& args)
                            {
                                auto s = weak.get();

                                if (s == nullptr || std::isnan(args.NewValue()))
                                {
                                    return;
                                }

                                auto const value = std::clamp(
                                    patchbay::HundredthsFromDisplay(args.NewValue(), patchbay::ShownScale()),
                                    0, patchbay::FullScaleHundredths);

                                (isLowest ? s->m_editingSettings.Lfo.LowestHundredths : s->m_editingSettings.Lfo.HighestHundredths) = value;
                                s->UpdateBlockSummary();
                            });

                        row.Children().Append(box);
                    };

                addEnd(resources::GetString(L"GeneratorLowest"), lfo.LowestHundredths, true);
                addEnd(resources::GetString(L"GeneratorHighest"), lfo.HighestHundredths, false);

                body.Children().Append(row);

                content.Children().Append(Card(body));
            }

            // ---------------------------------------------------- what it sends
            {
                auto const& target = lfo.Target;

                controls::StackPanel body{};
                body.Spacing(8);

                body.Children().Append(Heading(resources::GetString(L"GeneratorSectionMessage")));

                auto row = GeneratorRow();

                controls::ComboBox kind{};

                kind.Header(winrt::box_value(resources::GetString(L"GeneratorMessage")));
                kind.MinWidth(280);

                for (size_t i = 0; i < std::size(midiapp::AllValueMessageKinds); i++)
                {
                    ::midiapp::AppendChoice(kind.Items(), patchbay::DescribeValueMessageKind(midiapp::AllValueMessageKinds[i]));

                    if (midiapp::AllValueMessageKinds[i] == target.Kind)
                    {
                        kind.SelectedIndex(static_cast<int32_t>(i));
                    }
                }

                kind.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                    {
                        auto s = weak.get();
                        auto const combo = sender.try_as<controls::ComboBox>();

                        if (s == nullptr || combo == nullptr || combo.SelectedIndex() < 0 ||
                            static_cast<size_t>(combo.SelectedIndex()) >= std::size(midiapp::AllValueMessageKinds))
                        {
                            return;
                        }

                        auto& settings = s->m_editingSettings.Lfo.Target;
                        auto const chosen = midiapp::AllValueMessageKinds[combo.SelectedIndex()];

                        if (chosen == settings.Kind)
                        {
                            return;
                        }

                        if (NumberMeaning(chosen) != NumberMeaning(settings.Kind))
                        {
                            settings.Number = patchbay::DefaultLfoNumber(chosen);
                        }

                        settings.Kind = chosen;

                        s->RefreshLfoMessageUi();
                        s->UpdateBlockSummary();
                    });

                row.Children().Append(kind);

                // Only the boxes the kind uses are shown. Each ignores a change while it is hidden,
                // because the others share the one number.
                m_lfoNumberBox = GeneratorNumberBox(resources::GetString(L"GeneratorController"), 0, 127, 0);

                m_lfoNumberBox.ValueChanged([weak](auto&&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        auto s = weak.get();

                        if (s == nullptr || std::isnan(args.NewValue()))
                        {
                            return;
                        }

                        auto& settings = s->m_editingSettings.Lfo.Target;

                        if (midiapp::ValueMessageNumberMaximum(settings.Kind) != 127)
                        {
                            return;
                        }

                        settings.Number = static_cast<uint32_t>(std::clamp(args.NewValue(), 0.0, 127.0));
                        s->UpdateBlockSummary();
                    });

                row.Children().Append(m_lfoNumberBox);

                auto const addBankPart = [weak, &row](winrt::hstring const& header, bool isBank)
                    {
                        auto box = GeneratorNumberBox(header, 0, 127, 0);

                        box.ValueChanged([weak, isBank](auto&&, controls::NumberBoxValueChangedEventArgs const& args)
                            {
                                auto s = weak.get();

                                if (s == nullptr || std::isnan(args.NewValue()))
                                {
                                    return;
                                }

                                auto& settings = s->m_editingSettings.Lfo.Target;

                                if (midiapp::ValueMessageNumberMaximum(settings.Kind) <= 127)
                                {
                                    return;
                                }

                                auto const part = static_cast<uint32_t>(std::clamp(args.NewValue(), 0.0, 127.0));
                                auto bank = (settings.Number >> 7) & 0x7F;
                                auto index = settings.Number & 0x7F;

                                (isBank ? bank : index) = part;

                                settings.Number = (bank << 7) | index;
                                s->UpdateBlockSummary();
                            });

                        row.Children().Append(box);

                        return box;
                    };

                m_lfoBankBox = addBankPart(resources::GetString(L"GeneratorBank"), true);
                m_lfoIndexBox = addBankPart(resources::GetString(L"GeneratorIndex"), false);

                body.Children().Append(row);

                auto where = GeneratorRow();

                auto channel = SixteenChoices(resources::GetString(L"GeneratorChannel"), L"FilterChannelFormat", target.Channel);

                channel.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                    {
                        auto s = weak.get();
                        auto const combo = sender.try_as<controls::ComboBox>();

                        if (s != nullptr && combo != nullptr && combo.SelectedIndex() >= 0)
                        {
                            s->m_editingSettings.Lfo.Target.Channel = static_cast<uint8_t>(combo.SelectedIndex());
                            s->UpdateBlockSummary();
                        }
                    });

                where.Children().Append(channel);

                auto group = SixteenChoices(resources::GetString(L"GeneratorGroup"), L"FilterGroupFormat", target.Group);

                group.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                    {
                        auto s = weak.get();
                        auto const combo = sender.try_as<controls::ComboBox>();

                        if (s != nullptr && combo != nullptr && combo.SelectedIndex() >= 0)
                        {
                            s->m_editingSettings.Lfo.Target.Group = static_cast<uint8_t>(combo.SelectedIndex());
                            s->UpdateBlockSummary();
                        }
                    });

                where.Children().Append(group);
                body.Children().Append(where);

                m_lfoProtocolButtons = controls::RadioButtons{};

                m_lfoProtocolButtons.Header(winrt::box_value(resources::GetString(L"GeneratorProtocol")));
                m_lfoProtocolButtons.MaxColumns(2);
                ::midiapp::AppendChoice(m_lfoProtocolButtons.Items(), resources::GetString(L"GeneratorProtocolMidi2"));
                ::midiapp::AppendChoice(m_lfoProtocolButtons.Items(), resources::GetString(L"GeneratorProtocolMidi1"));
                m_lfoProtocolButtons.SelectedIndex(target.Midi1Protocol ? 1 : 0);

                m_lfoProtocolButtons.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                    {
                        auto s = weak.get();
                        auto const list = sender.try_as<controls::RadioButtons>();

                        if (s != nullptr && list != nullptr && list.SelectedIndex() >= 0)
                        {
                            s->m_editingSettings.Lfo.Target.Midi1Protocol = list.SelectedIndex() == 1;
                            s->UpdateBlockSummary();
                        }
                    });

                body.Children().Append(m_lfoProtocolButtons);
                body.Children().Append(HeadingHint(resources::GetString(L"GeneratorProtocolHint")));

                content.Children().Append(Card(body));
            }

            // ------------------------------------------------ how often, and stopping
            {
                controls::StackPanel body{};
                body.Spacing(4);

                body.Children().Append(Heading(resources::GetString(L"GeneratorSectionInterval")));

                auto interval = GeneratorNumberBox(resources::GetString(L"GeneratorInterval"),
                    midiapp::MinimumLfoIntervalMilliseconds, midiapp::MaximumLfoIntervalMilliseconds,
                    lfo.IntervalMilliseconds);

                interval.ValueChanged([weak](auto&&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        auto s = weak.get();

                        if (s == nullptr || std::isnan(args.NewValue()))
                        {
                            return;
                        }

                        s->m_editingSettings.Lfo.IntervalMilliseconds = static_cast<int32_t>(std::lround(std::clamp(args.NewValue(),
                            static_cast<double>(midiapp::MinimumLfoIntervalMilliseconds),
                            static_cast<double>(midiapp::MaximumLfoIntervalMilliseconds))));

                        s->RefreshGeneratorCaptions();
                        s->UpdateBlockSummary();
                    });

                body.Children().Append(interval);

                m_lfoIntervalCaption = GeneratorCaption();
                body.Children().Append(m_lfoIntervalCaption);

                controls::CheckBox center{};

                center.Content(winrt::box_value(resources::GetString(L"GeneratorReturnToCenter")));
                center.IsChecked(lfo.ReturnsToMiddle);
                center.Margin(xaml::ThicknessHelper::FromLengths(0, 8, 0, 0));

                auto const setCenter = [weak](bool value)
                    {
                        if (auto s = weak.get())
                        {
                            s->m_editingSettings.Lfo.ReturnsToMiddle = value;
                            s->UpdateBlockSummary();
                        }
                    };

                center.Checked([setCenter](auto&&, auto&&) { setCenter(true); });
                center.Unchecked([setCenter](auto&&, auto&&) { setCenter(false); });

                body.Children().Append(center);
                body.Children().Append(HeadingHint(resources::GetString(L"GeneratorReturnToCenterHint")));

                controls::CheckBox startStop{};

                startStop.Content(winrt::box_value(resources::GetString(L"GeneratorLfoStartStop")));
                startStop.IsChecked(lfo.KeepsToStartAndStop);
                startStop.Margin(xaml::ThicknessHelper::FromLengths(0, 8, 0, 0));

                auto const setStartStop = [weak](bool value)
                    {
                        if (auto s = weak.get())
                        {
                            s->m_editingSettings.Lfo.KeepsToStartAndStop = value;
                            s->UpdateBlockSummary();
                        }
                    };

                startStop.Checked([setStartStop](auto&&, auto&&) { setStartStop(true); });
                startStop.Unchecked([setStartStop](auto&&, auto&&) { setStartStop(false); });

                body.Children().Append(startStop);
                body.Children().Append(HeadingHint(resources::GetString(L"GeneratorLfoStartStopHint")));

                content.Children().Append(Card(body));
            }

            RefreshLfoMessageUi();
            RefreshGeneratorCaptions();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the LFO sections.")
    }

    void MainWindow::RefreshLfoMessageUi() noexcept
    {
        try
        {
            auto const& target = m_editingSettings.Lfo.Target;
            auto const maximum = midiapp::ValueMessageNumberMaximum(target.Kind);

            auto const numbered = maximum == 127;
            auto const banked = maximum > 127;

            if (m_lfoNumberBox != nullptr)
            {
                m_lfoNumberBox.Header(winrt::box_value(resources::GetString(
                    target.Kind == midiapp::ValueMessageKind::PolyPressure ? L"GeneratorNote" : L"GeneratorController")));
                m_lfoNumberBox.Visibility(numbered ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

                if (numbered)
                {
                    m_lfoNumberBox.Value(target.Number);
                }
            }

            for (auto const& box : { m_lfoBankBox, m_lfoIndexBox })
            {
                if (box != nullptr)
                {
                    box.Visibility(banked ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                }
            }

            if (banked && m_lfoBankBox != nullptr && m_lfoIndexBox != nullptr)
            {
                m_lfoBankBox.Value((target.Number >> 7) & 0x7F);
                m_lfoIndexBox.Value(target.Number & 0x7F);
            }

            // RPN and NRPN only go as MIDI 2.0.
            if (m_lfoProtocolButtons != nullptr)
            {
                m_lfoProtocolButtons.IsEnabled(!banked);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the LFO message settings.")
    }

    // An LFO with anything connected to its In follows that clock, the same rule the routing uses.
    _Use_decl_annotations_
    bool MainWindow::LfoFollowsClock(std::wstring const& blockId) noexcept
    {
        auto const* patch = CurrentPatch();
        auto const* block = patch == nullptr ? nullptr : patch->FindBlock(blockId);

        if (block == nullptr || !patchbay::IsGenerator(block->Kind) || !patchbay::HasInput(block->Kind))
        {
            return false;
        }

        return std::any_of(patch->Connections.begin(), patch->Connections.end(),
            [&blockId](patchbay::PatchConnection const& link) { return link.DestinationId == blockId; });
    }

    void MainWindow::RefreshGeneratorCaptions() noexcept
    {
        try
        {
            if (m_lfoRateCaption != nullptr)
            {
                auto const& lfo = m_editingSettings.Lfo;
                auto const seconds = lfo.BeatsPerCycle * 60.0 / (std::max)(lfo.BeatsPerMinute, 1.0);

                auto const counted = [](winrt::hstring const& number, std::wstring_view oneKey, std::wstring_view formatKey)
                    {
                        return number == L"1" ? resources::GetString(oneKey) : resources::FormatString(formatKey, number);
                    };

                auto const beats = counted(patchbay::DescribeNumber(lfo.BeatsPerCycle, 3), L"GeneratorBeatsOne", L"GeneratorBeatsFormat");

                m_lfoRateCaption.Text(LfoFollowsClock(m_editingBlockId)
                    ? resources::FormatString(L"GeneratorLfoFollowsClockCaptionFormat", beats)
                    : resources::FormatString(L"GeneratorLfoRateCaptionFormat",
                        beats,
                        counted(patchbay::DescribeNumber(seconds, 2), L"GeneratorSecondsOne", L"GeneratorSecondsFormat"),
                        patchbay::DescribeTempo(lfo.BeatsPerMinute)));
            }

            if (m_lfoIntervalCaption != nullptr)
            {
                auto const perSecond = static_cast<int>(std::lround(
                    1000.0 / (std::max)(m_editingSettings.Lfo.IntervalMilliseconds, 1)));

                m_lfoIntervalCaption.Text(resources::FormatString(L"GeneratorIntervalCaptionFormat", perSecond));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the step's captions.")
    }
}
