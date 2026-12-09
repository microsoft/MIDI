// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Strum's Pattern card (comp 10, card 3): where the pattern starts from, the step, and the
// pattern as a lane of strokes with its Paint chips (MainWindowStrokeLane.cpp, which Block chords
// shares), or as letters in a box with Edit as text, then whether strings ring.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"
#include "DialogParts.h"

#include "MainWindowStrumParts.h"
#include "SequenceStrum.h"
#include "StringResources.h"
#include "StrumLane.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeStrumPatternCard(seq::GeneratorSettings const& generator, GeneratorEdit const& edit)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const comboStyle = LookUpStyle(ResourceRoot(), L"SmallComboStyle");
        auto const asText = m_strumPanel.PatternAsText;

        auto pattern = seq::CleanStrumPattern(generator.StrumPattern);

        if (pattern.empty())
        {
            pattern = L"-";
        }

        controls::StackPanel content{};
        content.Spacing(10);

        // ---- the title row: where it starts from, the step, how long, and text or lane

        controls::Grid top{};
        top.ColumnSpacing(8);
        AddColumns(top, { xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(),
            xaml::GridLengthHelper::Auto(), Star(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto() });

        auto const place = [&top](xaml::FrameworkElement const& element, int32_t column)
        {
            element.VerticalAlignment(xaml::VerticalAlignment::Center);
            controls::Grid::SetColumn(element, column);
            top.Children().Append(element);
        };

        auto heading = Heading(res::GetString(L"StrumPattern"), label);
        heading.Margin(xaml::Thickness{ 0, 0, 8, 0 });
        place(heading, 0);

        auto startLabel = Text(res::GetString(L"StrumStartFrom"), secondary, 11);
        startLabel.TextWrapping(xaml::TextWrapping::NoWrap);
        place(startLabel, 1);

        auto const& styles = seq::StrumStyles();
        controls::ComboBox style{};
        style.Style(comboStyle);
        style.Width(160);
        style.PlaceholderText(res::GetString(L"StrumStyleOwn"));
        automation::AutomationProperties::SetName(style, res::GetString(L"StrumStyle"));
        int32_t styleIndex{ -1 };

        for (size_t i = 0; i < styles.size(); ++i)
        {
            midiapp::AppendChoice(style.Items(), res::GetString(styles[i].NameKey));

            if (generator.StrumPattern == styles[i].Pattern && generator.StepTicks == styles[i].StepTicks)
            {
                styleIndex = static_cast<int32_t>(i);
            }
        }

        style.SelectedIndex(styleIndex);
        style.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const index = sender.as<controls::ComboBox>().SelectedIndex();
            auto const& all = seq::StrumStyles();

            if (index >= 0 && static_cast<size_t>(index) < all.size())
            {
                auto const chosen = all[static_cast<size_t>(index)];
                edit([chosen](seq::GeneratorSettings& edited) { seq::UseStrumStyle(edited, chosen); });
            }
        });
        place(style, 2);

        auto stepLabel = Text(res::GetString(L"StrumEachStep"), secondary, 11);
        stepLabel.TextWrapping(xaml::TextWrapping::NoWrap);
        stepLabel.Margin(xaml::Thickness{ 6, 0, 0, 0 });
        place(stepLabel, 3);

        controls::ComboBox step{};
        step.Style(comboStyle);
        step.Width(96);
        automation::AutomationProperties::SetName(step, res::GetString(L"StrumEachStep"));
        int32_t stepIndex{ -1 };

        for (size_t i = 0; i < std::size(seq::PatternStepSizes); ++i)
        {
            midiapp::AppendChoice(step.Items(), res::GetString(L"PatternStepSize" + std::to_wstring(seq::PatternStepSizes[i])));

            if (seq::PatternStepSizes[i] == generator.StepTicks)
            {
                stepIndex = static_cast<int32_t>(i);
            }
        }

        // 96 cut off 1/16 triplet; wide enough for the longest choice instead.
        dialogparts::FitComboToChoices(step, 96.0);
        step.SelectedIndex(stepIndex);
        step.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const index = sender.as<controls::ComboBox>().SelectedIndex();

            if (index >= 0 && static_cast<size_t>(index) < std::size(seq::PatternStepSizes))
            {
                auto const ticks = seq::PatternStepSizes[static_cast<size_t>(index)];
                edit([ticks](seq::GeneratorSettings& edited) { edited.StepTicks = ticks; });
            }
        });
        place(step, 4);

        // "2 bars · 16 steps", in the meter where the clip starts.
        {
            auto const steps = pattern.size();
            auto const ticks = static_cast<int64_t>(steps) * std::max<int64_t>(1, generator.StepTicks);
            int64_t start{ 0 };

            seq::ForEachTrack(App().m_doc, [&](seq::Track const& track, size_t)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == ClipId())
                    {
                        start = placement.Tick;
                        return false;
                    }
                }

                return true;
            });

            auto const bar = std::max<int64_t>(1, seq::TicksPerBar(seq::MeterAtTick(App().m_doc.Meter, start)));
            std::wstring length{};

            if (ticks % bar == 0)
            {
                auto const bars = ticks / bar;
                length = bars == 1 ? std::wstring{ res::GetString(L"StrumSpanBar") } : std::wstring{ res::FormatString(L"StrumSpanBarsFormat", bars) };
            }
            else
            {
                auto const beats = static_cast<double>(ticks) / static_cast<double>(seq::TicksPerQuarterNote);
                auto const shown = std::abs(beats - std::round(beats)) < 0.01 ? std::format(L"{}", std::lround(beats)) : std::format(L"{:.1f}", beats);
                length = beats == 1.0 ? std::wstring{ res::GetString(L"StrumSpanBeat") } : std::wstring{ res::FormatString(L"StrumSpanBeatsFormat", shown) };
            }

            std::wstring const count{ steps == 1 ? res::GetString(L"StrumSpanStep") : res::FormatString(L"StrumSpanStepsFormat", steps) };
            auto span = Text(res::FormatString(L"StrumSpanJoinFormat", length, count), secondary, 11);
            span.TextWrapping(xaml::TextWrapping::NoWrap);
            place(span, 6);
        }

        primitives::ToggleButton textToggle{};
        textToggle.Style(LookUpStyle(ResourceRoot(), L"SmallToggleStyle"));
        textToggle.Content(winrt::box_value(res::GetString(L"StrumEditAsText")));
        textToggle.IsChecked(asText);
        automation::AutomationProperties::SetName(textToggle, res::GetString(L"StrumEditAsText"));
        RefocusIfAsked(textToggle, L"strum:astext");
        textToggle.Click([weak](auto&&, auto&&)
        {
            if (auto s = weak.get())
            {
                s->m_strumPanel.PatternAsText = !s->m_strumPanel.PatternAsText;
                s->AskToRefocus(L"strum:astext");
                s->QueueGeneratorPanelUpdate();
            }
        });
        place(textToggle, 7);

        content.Children().Append(top);

        // Without a chord where the clip plays, the pattern can be changed but nothing sounds.
        if (auto const clip = seq::FindClip(App().m_doc, ClipId()); clip != nullptr && !ChordsToPlay(*clip))
        {
            auto quiet = Text(res::GetString(L"GeneratorLaneNoChords"), secondary, 11);
            quiet.TextWrapping(xaml::TextWrapping::Wrap);
            content.Children().Append(quiet);
        }

        if (asText)
        {
            // ---- the letters, as before the lane

            controls::TextBox box{};
            automation::AutomationProperties::SetName(box, res::GetString(L"StrumPattern"));
            automation::AutomationProperties::SetHelpText(box, res::GetString(L"StrumPatternHelp"));
            box.Text(winrt::hstring{ generator.StrumPattern });
            box.MaxLength(static_cast<int32_t>(seq::MaximumStrumPattern));
            box.FontFamily(media::FontFamily{ L"Cascadia Mono,Consolas" });
            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            auto const commitText = [edit](controls::TextBox const& sender)
            {
                auto const text = seq::CleanStrumPattern(std::wstring_view{ sender.Text() });

                if (!text.empty())
                {
                    edit([text](seq::GeneratorSettings& edited) { edited.StrumPattern = text; });
                }
            };

            box.LostFocus([commitText](foundation::IInspectable const& sender, auto&&)
            {
                commitText(sender.as<controls::TextBox>());
            });

            box.KeyDown([commitText](foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args)
            {
                if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                {
                    commitText(sender.as<controls::TextBox>());
                    args.Handled(true);
                }
            });

            content.Children().Append(box);
            content.Children().Append(Text(res::GetString(L"StrumPatternHelp"), secondary, 11));
        }
        else
        {
            // ---- the lane, and the Paint chips

            StrokeLaneSpec spec{};
            spec.Pattern = pattern;
            spec.StepTicks = generator.StepTicks;
            spec.High = generator.VelocityHigh;
            spec.Low = generator.VelocityLow;
            spec.Ring = generator.StrumRing;
            spec.NoteLength = generator.NoteLength;
            spec.Panel = &ClipEditorController::m_strumPanel;
            spec.FocusKey = L"strum:lane";
            spec.CommitPattern = [edit](std::wstring const& changed) { edit([changed](seq::GeneratorSettings& edited) { edited.StrumPattern = changed; }); };
            spec.CommitLevel = [edit](bool strokes, uint16_t velocity) { edit([strokes, velocity](seq::GeneratorSettings& edited) { (strokes ? edited.VelocityHigh : edited.VelocityLow) = velocity; }); };
            spec.CommitLength = [edit](uint16_t length) { edit([length](seq::GeneratorSettings& edited) { edited.NoteLength = length; }); };
            content.Children().Append(MakeStrokeLane(spec));
            content.Children().Append(MakeLanePaint(false, &ClipEditorController::m_strumPanel, true));
        }

        // ---- let strings ring, or how long each note sounds

        auto ringRow = Row(10);

        controls::ToggleSwitch ring{};
        ring.IsOn(generator.StrumRing);
        ring.OnContent(winrt::box_value(res::GetString(L"StrumRing")));
        ring.OffContent(winrt::box_value(res::GetString(L"StrumRing")));
        ring.MinWidth(0);
        automation::AutomationProperties::SetName(ring, res::GetString(L"StrumRing"));
        automation::AutomationProperties::SetHelpText(ring, res::GetString(L"StrumRingHelp"));
        controls::ToolTipService::SetToolTip(ring, winrt::box_value(res::GetString(L"StrumRingHelp")));
        RefocusIfAsked(ring, L"strum:ring");
        ring.Toggled([weak, edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const toggle = sender.as<controls::ToggleSwitch>();
            auto const on = toggle.IsOn();

            if (auto s = weak.get(); s && toggle.FocusState() == xaml::FocusState::Keyboard)
            {
                s->AskToRefocus(L"strum:ring");
            }

            edit([on](seq::GeneratorSettings& edited) { edited.StrumRing = on; });
        });
        ringRow.Children().Append(ring);

        auto offLabel = Text(res::GetString(L"StrumOffLength"), secondary, 11);
        offLabel.TextWrapping(xaml::TextWrapping::NoWrap);
        ringRow.Children().Append(offLabel);

        controls::NumberBox length{};
        length.Style(LookUpStyle(ResourceRoot(), L"SmallNumberBoxStyle"));
        length.Minimum(1);
        length.Maximum(1600);
        length.SmallChange(5);
        length.LargeChange(25);
        length.Value(generator.NoteLength);
        length.Width(76);
        length.IsEnabled(!generator.StrumRing);
        automation::AutomationProperties::SetName(length, res::GetString(L"StrumNoteLengthName"));
        length.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
        {
            auto const value = args.NewValue();

            if (std::isfinite(value) && value != args.OldValue())
            {
                edit([value](seq::GeneratorSettings& edited) { edited.NoteLength = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, 1600L)); });
            }
        });
        ringRow.Children().Append(length);

        auto afterLabel = Text(res::GetString(asText ? L"StrumOffLengthAfterText" : L"StrumOffLengthAfter"), secondary, 11);
        ringRow.Children().Append(afterLabel);
        content.Children().Append(ringRow);

        return MakeGeneratorCard(winrt::hstring{}, content);
    }
}
