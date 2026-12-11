// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Generator clips in the editor, laid out like comp 4. The header has the type, the length, the
// step, the seed and whether each pass is the same. A Euclidean rhythm draws its rings beside a
// table of them and a roll of what it plays. A chance melody has its settings down the left and
// its first four passes on the right. Settings that used to sit in the inspector live here now,
// so the inspector is hidden for generators.

#include "pch.h"
#include "MiddleC.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"
#include "DialogParts.h"

#include "GeneratorKinds.h"
#include "GeneratorNames.h"
#include "GeneratorView.h"
#include "SequenceArpeggiator.h"
#include "SequenceGenerator.h"
#include "SequenceStrum.h"
#include "StringResources.h"
#include "NoteNames.h"

#include <cwctype>

#include <winrt/Windows.Globalization.NumberFormatting.h>

namespace res = ::midisequencer::resources;
namespace numbering = ::winrt::Windows::Globalization::NumberFormatting;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // The ring drawing fits the editor's height, between these.
        constexpr double MinimumRingSize = 160.0;
        constexpr double MaximumRingSize = 380.0;

        // The rings table's columns: the dot, the number, note, pulses, steps, rotate, velocity,
        // chance and remove. Its rows are a little shorter than a standard number box.
        constexpr std::array<double, 9> RingColumnWidths{ 10, 34, 170, 80, 80, 80, 84, 84, 28 };
        constexpr double RingColumnSpacing = 8.0;
        constexpr double RingRowHeight = 28.0;
        constexpr double RingsTableWidth = []()
        {
            auto width = RingColumnSpacing * static_cast<double>(RingColumnWidths.size() - 1);

            for (auto const column : RingColumnWidths)
            {
                width += column;
            }

            return width;
        }();

        // What a Euclidean rhythm plays goes beside its table when it gets at least this much
        // width, and under it, this tall, when it doesn't.
        constexpr double MinimumBesideRollWidth = 300.0;
        constexpr double MinimumBesideRollHeight = 110.0;
        constexpr double UnderRollHeight = 140.0;

        // What it plays: two bars, and each of a chance melody's passes.
        constexpr double PassRollHeight = 58.0;
        constexpr float RollKeyWidth = 34.0f;

        // A slider's change waits this long for the next before it's kept.
        constexpr auto SliderRest = std::chrono::milliseconds{ 450 };

        // The step sizes the header offers: an arpeggiator also gets the chip speeds, first.
        std::vector<int64_t> StepChoices(bool arpeggiator)
        {
            return seq::GeneratorStepChoices(arpeggiator);
        }

        double Percent(uint32_t value) noexcept
        {
            return std::round(static_cast<double>(value) * 100.0 / 65535.0);
        }

        uint16_t FromPercent(double value) noexcept
        {
            return static_cast<uint16_t>(std::clamp(std::lround(value * 65535.0 / 100.0), 0L, 65535L));
        }

        bool SameGenerator(seq::GeneratorSettings const& a, seq::GeneratorSettings const& b) noexcept
        {
            return seq::SameGeneratorSettings(a, b);
        }

        // The panel's expanders, in the order it shows them. A closed expander's content is still
        // its child here, even though it isn't in the visual tree.
        void FindExpanders(_In_opt_ xaml::DependencyObject const& node, _Inout_ std::vector<controls::Expander>& found)
        {
            if (!node)
            {
                return;
            }

            if (auto const expander = node.try_as<controls::Expander>())
            {
                found.push_back(expander);
                FindExpanders(expander.Content().try_as<xaml::DependencyObject>(), found);
            }
            else if (auto const panel = node.try_as<controls::Panel>())
            {
                for (auto const& child : panel.Children())
                {
                    FindExpanders(child, found);
                }
            }
            else if (auto const border = node.try_as<controls::Border>())
            {
                FindExpanders(border.Child(), found);
            }
            else if (auto const content = node.try_as<controls::ContentControl>())
            {
                FindExpanders(content.Content().try_as<xaml::DependencyObject>(), found);
            }
        }

        controls::TextBlock Text(winrt::hstring const& text, media::Brush const& brush, double size = 12)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(size);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Foreground(brush);
            block.VerticalAlignment(xaml::VerticalAlignment::Center);
            return block;
        }

        // A section's heading (seq.css .sec-title).
        controls::TextBlock SectionTitle(winrt::hstring const& text, media::Brush const& brush)
        {
            auto block = Text(text, brush, 12);
            block.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            return block;
        }

        void Place(controls::Grid const& grid, xaml::FrameworkElement const& element, int32_t row, int32_t column)
        {
            controls::Grid::SetRow(element, row);
            controls::Grid::SetColumn(element, column);
            grid.Children().Append(element);
        }

        void AddColumns(controls::Grid const& grid, std::initializer_list<xaml::GridLength> widths)
        {
            for (auto const& width : widths)
            {
                controls::ColumnDefinition column{};
                column.Width(width);
                grid.ColumnDefinitions().Append(column);
            }
        }

        void AddRows(controls::Grid const& grid, size_t count)
        {
            for (size_t i = 0; i < count; ++i)
            {
                controls::RowDefinition row{};
                row.Height(xaml::GridLengthHelper::Auto());
                grid.RowDefinitions().Append(row);
            }
        }

        xaml::GridLength Pixels(double value) noexcept
        {
            return xaml::GridLength{ value, xaml::GridUnitType::Pixel };
        }

        xaml::GridLength Star() noexcept
        {
            return xaml::GridLength{ 1, xaml::GridUnitType::Star };
        }

        // Shows a number box's value as a note, "E2 (52)", or a percent, "90%", and reads either
        // back however it's typed: "52", "E2", "e2 (52)", "C#3", "Bb1", or "75" and "75%".
        struct ValueFormatter : winrt::implements<ValueFormatter, numbering::INumberFormatter2, numbering::INumberParser>
        {
            explicit ValueFormatter(bool note) noexcept : m_note(note)
            {
            }

            winrt::hstring FormatInt(int64_t value) const
            {
                return FormatDouble(static_cast<double>(value));
            }

            winrt::hstring FormatUInt(uint64_t value) const
            {
                return FormatDouble(static_cast<double>(value));
            }

            winrt::hstring FormatDouble(double value) const
            {
                auto const rounded = std::isfinite(value) ? std::lround(value) : 0L;

                if (m_note)
                {
                    return winrt::hstring{ seq::NoteLabel(static_cast<uint8_t>(std::clamp(rounded, 0L, 127L))) };
                }

                return winrt::hstring{ std::to_wstring(rounded) + L"%" };
            }

            foundation::IReference<int64_t> ParseInt(winrt::hstring const& text) const
            {
                auto const value = Parse(text);
                return value.has_value() ? foundation::IReference<int64_t>{ static_cast<int64_t>(std::llround(*value)) } : nullptr;
            }

            foundation::IReference<uint64_t> ParseUInt(winrt::hstring const& text) const
            {
                auto const value = Parse(text);
                return value.has_value() && *value >= 0 ? foundation::IReference<uint64_t>{ static_cast<uint64_t>(std::llround(*value)) } : nullptr;
            }

            foundation::IReference<double> ParseDouble(winrt::hstring const& text) const
            {
                auto const value = Parse(text);
                return value.has_value() ? foundation::IReference<double>{ *value } : nullptr;
            }

        private:
            std::optional<double> Parse(std::wstring_view text) const
            {
                std::wstring value{ text };
                auto const first = value.find_first_not_of(L" \t");

                if (first == std::wstring::npos)
                {
                    return std::nullopt;
                }

                value = value.substr(first, value.find_last_not_of(L" \t") - first + 1);

                try
                {
                    if (!m_note)
                    {
                        if (!value.empty() && value.back() == L'%')
                        {
                            value.pop_back();
                        }

                        size_t used{ 0 };
                        auto const number = std::stod(value, &used);
                        return used > 0 && std::isfinite(number) ? std::optional<double>{ number } : std::nullopt;
                    }

                    // "E2 (52)", "E2", "C#3", "Bb1" or "52", read the way every tool reads a note.
                    auto const number = midiapp::ParseNoteNumber(value, midiapp::middlec::LowestOctave());
                    return number.has_value() ? std::optional<double>{ static_cast<double>(*number) } : std::nullopt;
                }
                catch (...)
                {
                    return std::nullopt;
                }
            }

            bool m_note{ false };
        };

        controls::NumberBox MakeNumberBox(winrt::hstring const& name, double minimum, double maximum, double value, std::optional<bool> note)
        {
            controls::NumberBox box{};
            automation::AutomationProperties::SetName(box, name);
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.SmallChange(1);
            box.LargeChange(note.value_or(false) ? 12 : 10);
            midiapp::UseTouchSpinButtons(box);
            box.FontSize(13);

            if (note.has_value())
            {
                box.NumberFormatter(winrt::make<ValueFormatter>(*note));
            }

            box.Value(value);
            return box;
        }
    }

    _Use_decl_annotations_
    controls::NumberBox ClipEditorController::MakeGeneratorNumberBox(winrt::hstring const& name, double minimum, double maximum, double value, std::optional<bool> note)
    {
        return MakeNumberBox(name, minimum, maximum, value, note);
    }

    bool ClipEditorController::EditorShowsGenerator() const noexcept
    {
        if (ClipId().empty())
        {
            return false;
        }

        auto const clip = seq::FindClip(App().m_doc, ClipId());
        return clip != nullptr && clip->Kind == seq::ClipKind::Generator && clip->Generator.has_value();
    }

    void ClipEditorController::InitializeGeneratorEditor() noexcept
    {
        try
        {
            m_updatingPatternUi = true;

            // The header's number box shows its spin pop-up for touch only.
            midiapp::UseTouchSpinButtons(Widgets().GeneratorBarsBox);

            // Which clip the box is being typed for: it commits as it loses the focus, which can
            // be after another clip has opened.
            Widgets().GeneratorBarsBox.GotFocus([weak = WeakEditor()](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->m_generatorBarsClip = s->ClipId();
                }
            });

            FillGeneratorStepSizes(false);

            // The type list: each type's symbol, with what it does under its name, in groups.
            BuildGeneratorTypePicker();

            // Humanize, in the pattern's header and the generator's.
            AddHumanizeButtons();

            // A pattern's timing: swing, grooves, flams and drags (MainWindowPatternTiming.cpp).
            AddPatternTimingButton();

            // Dynamics and the velocity strip (MainWindowPatternDynamics.cpp).
            AddPatternDynamicsButtons();

            // How a melodic pattern's steps slide (MainWindowPatternSlide.cpp).
            AddPatternSlideButton();

            // The rings drawing follows the editor's height, and what it plays the editor's width.
            Widgets().GeneratorPanel.SizeChanged([weak = WeakEditor()](auto&&, auto&&)
            {
                if (auto strong = weak.get()) { strong->FitGeneratorPanel(); }
            });

            m_updatingPatternUi = false;
        }
        catch (...)
        {
            m_updatingPatternUi = false;
        }
    }

    void ClipEditorController::UpdateGeneratorToolbar() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Generator.has_value())
            {
                return;
            }

            auto const& generator = *clip->Generator;
            auto const& meter = App().m_doc.Meter.empty() ? seq::MeterChange{} : App().m_doc.Meter.front();

            m_updatingPatternUi = true;

            Widgets().GeneratorTypeButton.Content(winrt::box_value(res::GetString(seq::GeneratorTypeKey(generator.Type))));

            for (size_t i = 0; i < m_generatorTypeChoices.size(); ++i)
            {
                if (auto const& choice = m_generatorTypeChoices[i]; choice != nullptr)
                {
                    choice.IsChecked(i == static_cast<size_t>(generator.Type));
                }
            }

            Widgets().GeneratorBarsBox.Value(std::round(static_cast<double>(clip->Length) * 100.0 / static_cast<double>(seq::TicksPerBar(meter))) / 100.0);

            // An arpeggiator's Rate also has the chip speeds.
            auto const arpeggiator = generator.Type == seq::GeneratorType::Arpeggiator;

            if (arpeggiator != m_stepChoicesForArp)
            {
                FillGeneratorStepSizes(arpeggiator);
            }

            auto const choices = StepChoices(arpeggiator);
            int32_t sizeIndex{ -1 };

            for (size_t i = 0; i < choices.size(); ++i)
            {
                if (choices[i] == generator.StepTicks)
                {
                    sizeIndex = static_cast<int32_t>(i);
                }
            }

            Widgets().GeneratorStepSizeCombo.SelectedIndex(sizeIndex);
            Widgets().GeneratorSameToggle.IsChecked(!generator.ChangesEachPass);
            Widgets().GeneratorChangesToggle.IsChecked(generator.ChangesEachPass);
            UpdateHumanizeButtons();

            // The seed as words when it was typed as words, or as its number. It shows only when it
            // changes what the generator plays: an arpeggiator's random order, say, but not words.
            // An arpeggiator plays what it's given, so it shows neither the seed nor each pass,
            // unless its order is random.
            Widgets().GeneratorSeedBox.Text(clip->SeedWords.empty() ? winrt::hstring{ std::format(L"{:04X}", clip->Seed) } : winrt::hstring{ clip->SeedWords });
            Widgets().GeneratorSeedPart.Visibility(seq::GeneratorUsesSeed(generator) ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            Widgets().GeneratorSeedTools.Visibility((generator.Type != seq::GeneratorType::Arpeggiator || generator.ArpOrder == seq::ArpeggiatorOrder::Random) &&
                (generator.Type != seq::GeneratorType::BlockChords || seq::GeneratorUsesSeed(generator))
                ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            // Freeze shows for a generator that changes each pass (MainWindowLiveControls.cpp).
            UpdateFreezeButton();

            m_updatingPatternUi = false;
        }
        catch (...)
        {
            m_updatingPatternUi = false;
        }
    }

    void ClipEditorController::UpdateGeneratorInspector() noexcept
    {
        // What the inspector said, what each type does and whether it repeats, is in the type list
        // and along the bottom of the generator now, so it isn't shown for generators at all.
        try
        {
            Widgets().NoteInspectorBody.Children().Clear();
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    canvasXaml::CanvasControl ClipEditorController::MakeGeneratorCanvas(std::function<void(canvas::CanvasDrawingSession const&, float, float)> draw)
    {
        canvasXaml::CanvasControl canvas{};
        canvas.ClearColor(winrt::Microsoft::UI::Colors::Transparent());

        canvas.Draw([draw = std::move(draw)](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
        {
            try
            {
                draw(args.DrawingSession(), static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to draw a generator.")
        });
        WatchGeneratorCanvas(canvas, L"generator");

        m_generatorCanvases.push_back(canvas);
        return canvas;
    }

    _Use_decl_annotations_
    void ClipEditorController::WatchGeneratorCanvas(canvasXaml::CanvasControl const& canvas, wchar_t const* what)
    {
        // The callers wire their own handlers onto these, so a stuck one is replaced by building
        // the panel again rather than one canvas at a time (ThemeCanvas.h).
        themeengine::WatchCanvas(canvas, what, [weak = WeakEditor()](canvasXaml::CanvasControl const& stale)
        {
            try
            {
                auto const view = weak.get();
                if (!view || view->m_retired || !view->HoldsGeneratorCanvas(stale))
                {
                    return themeengine::CanvasReplacement::NotNeeded;
                }

                // Building the panel again would end a drag, and take a field from under the
                // keyboard or words still waiting to be committed.
                if (view->InGesture() || view->HasFocusedField() ||
                    (view->m_generatorTextTimer != nullptr && view->m_generatorTextTimer.IsEnabled()))
                {
                    return themeengine::CanvasReplacement::Deferred;
                }

                return view->RecoverGeneratorPanel() ? themeengine::CanvasReplacement::Replaced : themeengine::CanvasReplacement::Failed;
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to replace a generator's drawings.")
            return themeengine::CanvasReplacement::Failed;
        });
    }

    _Use_decl_annotations_
    bool ClipEditorController::HoldsGeneratorCanvas(canvasXaml::CanvasControl const& canvas) const
    {
        auto const holds = [&canvas](std::vector<canvasXaml::CanvasControl> const& canvases)
        {
            return std::find(canvases.begin(), canvases.end(), canvas) != canvases.end();
        };

        return holds(m_generatorCanvases) || holds(m_generatorTiles) ||
            (m_generatorRecovery.has_value() && holds(m_generatorRecovery->Old));
    }

    _Use_decl_annotations_
    void ClipEditorController::ReleaseGeneratorCanvases(std::vector<canvasXaml::CanvasControl> const& canvases) noexcept
    {
        for (auto const& canvas : canvases)
        {
            try
            {
                canvas.ReleasePointerCaptures();
                canvas.RemoveFromVisualTree();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to release a generator's old drawing.")
        }
    }

    void ClipEditorController::DropGeneratorRecovery() noexcept
    {
        if (!m_generatorRecovery.has_value())
        {
            return;
        }

        if (!m_generatorRecovery->Drafts.empty())
        {
            MIDIAPP_LOG_WARNING(L"A generator's panel that couldn't be built again was closed or now shows something else, so words not yet committed in it were not put back.");
        }

        ReleaseGeneratorCanvases(m_generatorRecovery->Old);
        m_generatorRecovery.reset();
    }

    bool ClipEditorController::RecoverGeneratorPanel() noexcept
    {
        // Out of the member while the panel is built, so a refresh during the build can't use it or
        // drop it. It goes back when this try fails, for the next one.
        auto kept = std::exchange(m_generatorRecovery, std::nullopt);

        try
        {
            auto const panel = Widgets().GeneratorPanel;

            // After a failed try the panel is empty or partly built, so the next try uses what the
            // first one kept.
            if (!kept.has_value())
            {
                GeneratorRecovery fresh{};

                if (auto const clip = seq::FindClip(App().m_doc, ClipId()); clip != nullptr && clip->Generator.has_value())
                {
                    fresh.Clip = clip->Id;
                    fresh.Type = clip->Generator->Type;
                }

                fresh.Across = panel.HorizontalOffset();
                fresh.Down = panel.VerticalOffset();

                // Words typed but not committed, such as a rule that isn't finished. The new fields
                // show what's committed, so these go back in, in the same order.
                fresh.FieldCount = m_generatorFields.size();

                for (size_t i = 0; i < fresh.FieldCount; ++i)
                {
                    auto const& field = m_generatorFields[i];
                    auto const box = field.Box.get();

                    if (box && field.Kept && box.Text() != *field.Kept)
                    {
                        fresh.Drafts.push_back(GeneratorDraft{ i, box.Text(), box.SelectionStart(), box.SelectionLength() });
                    }
                }

                // A rebuilt panel opens each expander as a new panel would, which can hide a rule
                // that's still being written, so each goes back the way it was.
                std::vector<controls::Expander> expanders{};
                FindExpanders(Widgets().GeneratorBody, expanders);
                fresh.Opened.reserve(expanders.size());

                for (auto const& expander : expanders)
                {
                    fresh.Opened.push_back(expander.IsExpanded());
                }

                fresh.Old = m_generatorCanvases;
                fresh.Old.insert(fresh.Old.end(), m_generatorTiles.begin(), m_generatorTiles.end());
                kept = std::move(fresh);
            }

            // Built in full, even during an edit the panel already shows, since the panel is what's
            // being replaced. A panel that wasn't built is never taken for a new one.
            // BuildGeneratorPanel says why.
            if (BuildGeneratorPanel())
            {
                std::vector<controls::Expander> expanders{};
                FindExpanders(Widgets().GeneratorBody, expanders);

                if (expanders.size() == kept->Opened.size())
                {
                    for (size_t i = 0; i < expanders.size(); ++i)
                    {
                        expanders[i].IsExpanded(kept->Opened[i]);
                    }
                }
                else
                {
                    MIDIAPP_LOG_WARNING(L"A generator's panel was built again with different sections, so the open ones were not opened again.");
                }

                if (!kept->Drafts.empty())
                {
                    if (m_generatorFields.size() == kept->FieldCount)
                    {
                        for (auto const& draft : kept->Drafts)
                        {
                            if (auto const box = m_generatorFields[draft.Index].Box.get())
                            {
                                box.Text(draft.Text);
                                box.Select(draft.Start, draft.Length);
                            }
                        }
                    }
                    else
                    {
                        MIDIAPP_LOG_WARNING(L"A generator's panel was built again with different fields, so words not yet committed were not put back.");
                    }
                }

                ReleaseGeneratorCanvases(kept->Old);

                panel.UpdateLayout();
                panel.ChangeView(foundation::IReference<double>{ kept->Across }, foundation::IReference<double>{ kept->Down }, nullptr, true);

                return true;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build a generator's panel again.")

        // The old drawings may be out of the panel by now. The watch asks again through one of
        // them all the same (ThemeCanvas.cpp), and the next try puts back what this one kept, as
        // does a refresh of the panel before then (UpdateGeneratorPanel).
        m_generatorRecovery = std::move(kept);
        return false;
    }

    bool ClipEditorController::UpdateGeneratorPanel() noexcept
    {
        try
        {
            // An edit the panel already shows, such as words being typed: only the drawings change.
            // The flag lasts the whole edit (EditGeneratorInPlace clears it), since an edit refreshes
            // the editor more than once.
            if (m_keepGeneratorPanel && Widgets().GeneratorBody.Children().Size() > 0)
            {
                for (auto const& canvas : m_generatorCanvases)
                {
                    canvas.Invalidate();
                }

                UpdateGeneratorFooter();
                UpdatePassCaption();
                return true;
            }

            // A try at building the panel again failed, and kept the words not yet committed. This
            // builds the panel as the next try would, so they go back in. What was kept for another
            // clip, or another kind of generator, doesn't fit.
            if (m_generatorRecovery.has_value())
            {
                auto const clip = seq::FindClip(App().m_doc, ClipId());

                if (clip != nullptr && clip->Generator.has_value() && !m_generatorRecovery->Clip.empty() &&
                    clip->Id == m_generatorRecovery->Clip && clip->Generator->Type == m_generatorRecovery->Type)
                {
                    return RecoverGeneratorPanel();
                }
            }

            DropGeneratorRecovery();
            return BuildGeneratorPanel();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the generator.")
        return false;
    }

    bool ClipEditorController::BuildGeneratorPanel() noexcept
    {
        try
        {
            auto const body = Widgets().GeneratorBody;
            body.Children().Clear();
            m_ringCanvas = nullptr;
            m_passCaption = nullptr;
            m_generatorFooter = nullptr;
            m_ringsRoll = nullptr;
            m_ringsRollTitle = nullptr;
            m_generatorCanvases.clear();
            m_generatorTiles.clear();
            m_generatorFields.clear();
            m_ringRows.clear();
            m_ringDrag = RingDrag{};
            m_lifePaint = LifePaint{};
            m_rangeDrag = RangeDrag{};
            m_velocityDrag = VelocityDrag{};
            m_velocityLowBox = nullptr;
            m_velocityHighBox = nullptr;
            m_listenSources = nullptr;
            m_fitGenerator = nullptr;

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Generator.has_value())
            {
                return true;
            }

            // A pass picked in another clip's drawing doesn't carry over.
            if (m_pickedPassClip != clip->Id)
            {
                m_pickedPassClip = clip->Id;
                m_pickedPass = 0;
            }

            auto const& generator = *clip->Generator;
            auto const secondary = App().BrushFor(App().m_palette.Text3);
            std::wstring const undoName{ res::GetString(L"UndoGeneratorSettings") };

            // An edit rebuilds this panel, so it runs after the control's event rather than inside
            // it, and only on the clip it was made for.
            auto const edit = [defer = DeferClipEditorAction(), undoName](std::function<void(seq::GeneratorSettings&)> change)
            {
                defer([undoName, change = std::move(change)](ClipEditorController& window) { window.EditGenerator(undoName, change); });
            };

            switch (generator.Type)
            {
            case seq::GeneratorType::Euclidean:
                AddEuclidSettings(body, *clip, edit);
                break;

            case seq::GeneratorType::ChanceMelody:
                AddMelodySettings(body, *clip, edit);
                break;

            case seq::GeneratorType::Arpeggiator:
                AddArpeggiatorSettings(body, generator, edit);
                break;

            case seq::GeneratorType::Strum:
                AddStrumSettings(body, generator, edit);
                break;

            case seq::GeneratorType::BlockChords:
                AddBlockChordsSettings(body, *clip, edit);
                break;

            case seq::GeneratorType::Life:
            case seq::GeneratorType::LifeDrums:
                AddLifeSettings(body, *clip, edit);
                break;

            case seq::GeneratorType::Learn:
                AddLearnSettings(body, *clip, edit);
                break;

            case seq::GeneratorType::Words:
                AddWordsSettings(body, *clip, edit);
                break;

            case seq::GeneratorType::Evolve:
                AddEvolveSettings(body, *clip, edit);
                break;

            case seq::GeneratorType::Infinity:
                AddInfinitySettings(body, *clip, edit);
                break;

            case seq::GeneratorType::LSystem:
                AddLSystemSettings(body, *clip, edit);
                break;

            case seq::GeneratorType::ChangeRinging:
                AddRingingSettings(body, *clip, edit);
                break;

            default:
                break;
            }

            // Where it plays, and what the seed does, along the bottom (comp 4).
            m_generatorFooter = Text(winrt::hstring{}, secondary, 11);
            m_generatorFooter.Margin(xaml::Thickness{ 0, 4, 0, 0 });
            body.Children().Append(m_generatorFooter);
            UpdateGeneratorFooter();

            FitGeneratorPanel();
            UpdatePassCaption();
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the generator.")
        return false;
    }

    // Shown again when devices come and go, so a track that gets its device after the sequence
    // opens says where it plays.
    void ClipEditorController::UpdateGeneratorFooter() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (m_generatorFooter == nullptr || clip == nullptr || !clip->Generator.has_value())
            {
                return;
            }

            auto const& generator = *clip->Generator;
            std::wstring footer{};

            if (auto const track = EditorTrack(); track != nullptr)
            {
                // "Plays to" only goes in front of a device. A track without one says so on its own.
                footer = track->Destination.Endpoint.IsEmpty() ? App().DescribeDestination(*track) :
                    std::wstring{ res::FormatString(L"PatternPlaysToFormat", App().DescribeDestination(*track)) };

                if (track->Destination.Channel < 0 && !track->Destination.Endpoint.IsEmpty())
                {
                    footer += L" \u00B7 " + std::wstring{ res::FormatString(L"ChannelShortFormat", static_cast<int32_t>(generator.Channel) + 1) };
                }
            }

            auto const hintKey =
                generator.Type == seq::GeneratorType::Arpeggiator ? (generator.ArpSource == seq::ArpeggiatorSource::Held ? L"ArpHeldNote" :
                    generator.ArpSource == seq::ArpeggiatorSource::Chords ? L"ArpChordsNote" : L"ArpTrackNote") :
                generator.Type == seq::GeneratorType::Strum ? (generator.ArpSource == seq::ArpeggiatorSource::Track ? L"StrumTrackNote" :
                    generator.ArpSource == seq::ArpeggiatorSource::Held ? L"StrumHeldNote" : L"StrumChordsNote") :
                generator.Type == seq::GeneratorType::BlockChords ? (generator.ArpSource == seq::ArpeggiatorSource::Track ? L"BlockChordsTrackNote" : L"BlockChordsChordsNote") :
                generator.Type == seq::GeneratorType::Euclidean ? (generator.ChangesEachPass ? L"GeneratorChangesHint" : L"GeneratorSameHint") :
                L"GeneratorRepeatable";

            footer += footer.empty() ? L"" : L"     ";
            footer += std::wstring{ res::GetString(hintKey) };

            m_generatorFooter.Text(winrt::hstring{ footer });
        }
        catch (...)
        {
        }
    }

    // ---------------------------------------------------------------- a Euclidean rhythm

    _Use_decl_annotations_
    void ClipEditorController::AddEuclidSettings(controls::StackPanel const& body, seq::Clip const& clip, std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit)
    {
        auto const& generator = *clip.Generator;
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const strong = App().BrushFor(App().m_palette.Text2);
        auto const weak = WeakEditor();

        controls::Grid layout{};
        layout.ColumnSpacing(20);
        AddColumns(layout, { xaml::GridLengthHelper::Auto(), Star() });

        // The rings, drawn. Dragging round a ring turns it, and the wheel over it changes its pulses.
        controls::StackPanel left{};
        left.Spacing(6);
        left.VerticalAlignment(xaml::VerticalAlignment::Top);

        m_ringCanvas = MakeGeneratorCanvas([weak](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();
            auto const clip = s ? seq::FindClip(s->App().m_doc, s->ClipId()) : nullptr;

            if (clip == nullptr || !clip->Generator.has_value() || clip->Generator->Type != seq::GeneratorType::Euclidean)
            {
                return;
            }

            auto const& rings = s->m_ringDrag.Active ? s->m_ringDrag.Rings : clip->Generator->Rings;
            auto const playing = s->App().m_engine != nullptr && s->App().m_engine->IsPlaying() && s->m_editorPlayhead >= 0;
            auto const stepTicks = std::max<int64_t>(1, clip->Generator->StepTicks);
            auto const global = playing ? static_cast<int64_t>(s->m_editorPass) * seq::GeneratorStepCount(*clip) + s->m_editorPlayhead / stepTicks : -1;
            auto const turn = playing ? static_cast<double>(s->m_editorPlayhead) / static_cast<double>(std::max<int64_t>(1, clip->Length)) : -1.0;

            seq::DrawRings(ds, width, height, rings, s->ClipColor(*clip), global, turn, s->m_selectedRing, s->App().m_palette);
        });

        automation::AutomationProperties::SetName(m_ringCanvas, res::GetString(L"GeneratorRingsDrawing"));
        controls::ToolTipService::SetToolTip(m_ringCanvas, winrt::box_value(res::GetString(L"GeneratorRingsTip")));

        m_ringCanvas.PointerPressed([weak](auto&&, input::PointerRoutedEventArgs const& args) { if (auto s = weak.get()) { s->OnRingPressed(args); } });
        AttachEditorStatusHints(m_ringCanvas, [weak](seq::status::Context const& context)
        {
            auto view = weak.get();
            auto const clip = view ? seq::FindClip(view->App().m_doc, view->ClipId()) : nullptr;
            if (!clip || !clip->Generator || view->App().m_readOnly) { return seq::status::Hints{}; }
            auto const canvas = context.Element.as<canvasXaml::CanvasControl>();
            auto const count = clip->Generator->Rings.size();
            auto const geometry = seq::MeasureRings(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), count);
            return seq::RingAtPoint(geometry, count, context.Position.X, context.Position.Y) == SIZE_MAX ? seq::status::Hints{} :
                seq::status::Hints{ seq::status::Gesture(L"ActionHintDrag", L"ActionHintRotateRing") };
        });
        m_ringCanvas.PointerMoved([weak](auto&&, input::PointerRoutedEventArgs const& args) { if (auto s = weak.get()) { s->OnRingMoved(args); } });
        m_ringCanvas.PointerReleased([weak](auto&&, auto&&) { if (auto s = weak.get()) { s->OnRingReleased(); } });
        m_ringCanvas.PointerCaptureLost([weak](auto&&, auto&&) { if (auto s = weak.get()) { s->OnRingReleased(); } });
        m_ringCanvas.PointerWheelChanged([weak](auto&&, input::PointerRoutedEventArgs const& args) { if (auto s = weak.get()) { s->OnRingWheel(args); } });

        left.Children().Append(m_ringCanvas);

        m_passCaption = Text(winrt::hstring{}, secondary, 12);
        m_passCaption.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        left.Children().Append(m_passCaption);

        controls::Border leftEdge{};
        leftEdge.BorderThickness(xaml::Thickness{ 0, 0, 1, 0 });
        leftEdge.BorderBrush(App().BrushFor(App().m_palette.Divider));
        leftEdge.Padding(xaml::Thickness{ 0, 0, 20, 0 });
        leftEdge.Child(left);
        Place(layout, leftEdge, 0, 0);

        // The rings as a table: note, pulses, steps, rotate, velocity and chance. What they play
        // goes beside the table or under it, whichever fits (FitGeneratorPanel).
        controls::Grid right{};
        right.ColumnSpacing(20);
        right.RowSpacing(8);
        AddColumns(right, { xaml::GridLengthHelper::Auto(), Star() });
        AddRows(right, 4);

        controls::StackPanel ringsTitle{};
        ringsTitle.Orientation(controls::Orientation::Horizontal);
        ringsTitle.Spacing(12);
        ringsTitle.Children().Append(SectionTitle(res::GetString(L"GeneratorRings"), secondary));
        Place(right, ringsTitle, 0, 0);

        controls::Grid table{};
        table.ColumnSpacing(RingColumnSpacing);
        table.RowSpacing(3);
        table.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        table.VerticalAlignment(xaml::VerticalAlignment::Top);

        for (auto const width : RingColumnWidths)
        {
            AddColumns(table, { Pixels(width) });
        }

        AddRows(table, generator.Rings.size() + 1);

        // Shorter number boxes than the standard, so more rings fit before the table scrolls.
        table.Resources().Insert(winrt::box_value(L"TextControlThemeMinHeight"), winrt::box_value(RingRowHeight));
        table.Resources().Insert(winrt::box_value(L"TextControlThemePadding"), winrt::box_value(xaml::Thickness{ 8, 3, 6, 3 }));

        int32_t column{ 1 };

        for (auto const key : { L"GeneratorRingHeader", L"GeneratorNoteHeader", L"GeneratorPulsesHeader", L"GeneratorStepsHeader",
            L"GeneratorRotateHeader", L"GeneratorVelocityHeader", L"GeneratorChanceHeader" })
        {
            Place(table, Text(res::GetString(key), secondary), 0, column++);
        }

        auto const color = ClipColor(clip);
        auto const drums = EditorPlaysDrums();

        for (size_t i = 0; i < generator.Rings.size(); ++i)
        {
            auto const& ring = generator.Rings[i];
            auto const row = static_cast<int32_t>(i) + 1;
            auto const number = static_cast<uint32_t>(i) + 1;

            // Behind the row, lit when its ring is selected.
            controls::Grid band{};
            band.CornerRadius(xaml::CornerRadius{ 4, 4, 4, 4 });
            band.Margin(xaml::Thickness{ -4, -2, -4, -2 });
            controls::Grid::SetColumnSpan(band, 9);
            Place(table, band, row, 0);
            m_ringRows.push_back(band);

            shapes::Ellipse dot{};
            dot.Width(8);
            dot.Height(8);
            dot.Fill(App().BrushFor(seq::RingColor(color, i)));
            Place(table, dot, row, 0);

            Place(table, Text(winrt::hstring{ std::to_wstring(number) }, strong), row, 1);

            auto const ringBox = [&](wchar_t const* nameKey, double minimum, double maximum, double value, std::optional<bool> note, int32_t at, std::function<void(seq::EuclidRing&, double)> apply)
            {
                auto box = MakeNumberBox(res::FormatString(nameKey, number), minimum, maximum, value, note);

                box.ValueChanged([edit, apply, i](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    auto const newValue = args.NewValue();

                    if (std::isfinite(newValue) && newValue != args.OldValue())
                    {
                        edit([apply, newValue, i](seq::GeneratorSettings& edited)
                        {
                            if (i < edited.Rings.size())
                            {
                                apply(edited.Rings[i], newValue);
                            }
                        });
                    }
                });

                // Working on a ring's row picks it out in the drawing.
                box.GotFocus([weak, i](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->m_selectedRing = i;
                        s->RefreshRingRows();
                    }
                });

                Place(table, box, row, at);
            };

            // The note uses the note field every generator shares (comp 11).
            Place(table, MakeNoteField(NoteFieldSpec{
                .Label = res::FormatString(L"GeneratorRingNoteFormat", number),
                .Value = ring.Note,
                .Drums = drums,
                .Width = RingColumnWidths[2],
                .Changed = [edit, i](uint8_t note)
                {
                    edit([i, note](seq::GeneratorSettings& edited)
                    {
                        if (i < edited.Rings.size())
                        {
                            edited.Rings[i].Note = note;
                        }
                    });
                },
                .Focused = [weak, i]()
                {
                    if (auto s = weak.get())
                    {
                        s->m_selectedRing = i;
                        s->RefreshRingRows();
                    }
                } }), row, 2);

            ringBox(L"GeneratorRingPulsesFormat", 0, ring.Steps, ring.Pulses, std::nullopt, 3, [](seq::EuclidRing& edited, double value) { edited.Pulses = static_cast<uint8_t>(std::lround(value)); });
            ringBox(L"GeneratorRingStepsFormat", 1, seq::MaximumRingSteps, ring.Steps, std::nullopt, 4, [](seq::EuclidRing& edited, double value) { edited.Steps = static_cast<uint8_t>(std::lround(value)); });
            ringBox(L"GeneratorRingRotateFormat", 0, std::max(0, ring.Steps - 1), ring.Rotate, std::nullopt, 5, [](seq::EuclidRing& edited, double value) { edited.Rotate = static_cast<uint8_t>(std::lround(value)); });
            ringBox(L"GeneratorRingVelocityFormat", 0, 100, Percent(ring.Velocity), false, 6, [](seq::EuclidRing& edited, double value) { edited.Velocity = FromPercent(value); });
            ringBox(L"GeneratorRingChanceFormat", 0, 100, ring.Chance, false, 7, [](seq::EuclidRing& edited, double value) { edited.Chance = static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 100L)); });

            controls::Button remove{};
            remove.Content(winrt::box_value(L"\uE74D"));
            remove.FontFamily(media::FontFamily{ L"Segoe Fluent Icons" });
            remove.Width(RingRowHeight);
            remove.Height(RingRowHeight);
            remove.MinHeight(0);
            remove.Padding(xaml::Thickness{ 0 });
            remove.Background(App().BrushFor(winrt::Microsoft::UI::Colors::Transparent()));
            remove.BorderThickness(xaml::Thickness{ 0 });
            automation::AutomationProperties::SetName(remove, res::FormatString(L"GeneratorRemoveRingFormat", number));
            controls::ToolTipService::SetToolTip(remove, winrt::box_value(res::FormatString(L"GeneratorRemoveRingFormat", number)));
            remove.Click([edit, i](auto&&, auto&&)
            {
                edit([i](seq::GeneratorSettings& edited)
                {
                    if (i < edited.Rings.size())
                    {
                        edited.Rings.erase(edited.Rings.begin() + static_cast<ptrdiff_t>(i));
                    }
                });
            });
            Place(table, remove, row, 8);
        }

        Place(right, table, 1, 0);
        RefreshRingRows();

        // Adding a ring sits beside the table's title, which keeps the table and the roll in view.
        if (generator.Rings.size() < seq::MaximumEuclidRings)
        {
            controls::StackPanel addContent{};
            addContent.Orientation(controls::Orientation::Horizontal);
            addContent.Spacing(6);

            controls::FontIcon plus{};
            plus.Glyph(L"\uE710");
            plus.FontSize(12);
            addContent.Children().Append(plus);

            controls::TextBlock addText{};
            addText.Text(res::GetString(L"GeneratorAddRing"));
            addContent.Children().Append(addText);

            controls::Button add{};
            add.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>());
            add.Content(addContent);
            automation::AutomationProperties::SetName(add, res::GetString(L"GeneratorAddRing"));
            add.Click([edit](auto&&, auto&&)
            {
                edit([](seq::GeneratorSettings& edited)
                {
                    seq::EuclidRing ring{};
                    ring.Note = edited.Rings.empty() ? uint8_t{ 60 } : static_cast<uint8_t>(std::min(127, edited.Rings.back().Note + 5));
                    ring.Pulses = 4;
                    ring.Steps = 16;
                    edited.Rings.push_back(ring);
                });
            });
            ringsTitle.Children().Append(add);
        }

        // What it plays, two bars of it.
        auto playsTitle = SectionTitle(res::GetString(L"GeneratorWhatItPlays"), secondary);
        Place(right, playsTitle, 2, 0);
        m_ringsRollTitle = playsTitle;

        auto const roll = MakeGeneratorCanvas([weak](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();
            auto const found = s ? seq::FindClip(s->App().m_doc, s->ClipId()) : nullptr;

            if (found == nullptr || !found->Generator.has_value() || found->Length <= 0)
            {
                return;
            }

            // While a ring is being turned, what it would play.
            auto clip = *found;

            if (s->m_ringDrag.Active)
            {
                clip.Generator->Rings = s->m_ringDrag.Rings;
            }

            auto const& meter = s->App().m_doc.Meter.empty() ? seq::MeterChange{} : s->App().m_doc.Meter.front();
            auto const bar = seq::TicksPerBar(meter);
            auto const span = bar * 2;

            std::vector<seq::RollNote> notes{};
            uint8_t low{ 127 };
            uint8_t high{ 0 };

            for (uint64_t pass = 0; static_cast<int64_t>(pass) * clip.Length < span && pass < 64; ++pass)
            {
                auto const start = static_cast<int64_t>(pass) * clip.Length;

                seq::ForEachGeneratorNote(clip, start, start + clip.Length, pass, 0, span, true, [&](seq::Note const& note)
                {
                    notes.push_back(seq::RollNote{ note.Tick, note.Length, note.Number, note.Velocity, false });
                    low = std::min(low, note.Number);
                    high = std::max(high, note.Number);
                });
            }

            if (notes.empty())
            {
                low = 48;
                high = 72;
            }

            low = static_cast<uint8_t>(std::max(0, low - 2));
            high = static_cast<uint8_t>(std::min(127, high + 2));

            while (high - low < 12)
            {
                low = static_cast<uint8_t>(std::max(0, low - 1));
                high = static_cast<uint8_t>(std::min(127, high + 1));
            }

            auto const playing = s->App().m_engine != nullptr && s->App().m_engine->IsPlaying() && s->m_editorPlayhead >= 0;
            auto const playhead = playing ? (static_cast<int64_t>(s->m_editorPass) * clip.Length + s->m_editorPlayhead) % span : -1;

            seq::DrawRoll(ds, width, height, notes, span, bar, seq::TicksPerBeat(meter), low, high, RollKeyWidth, s->ClipColor(clip), playhead, s->App().m_palette);
        });

        automation::AutomationProperties::SetName(roll, res::GetString(L"GeneratorWhatItPlays"));

        controls::Border rollFrame{};
        rollFrame.CornerRadius(xaml::CornerRadius{ 4, 4, 4, 4 });
        rollFrame.BorderThickness(xaml::Thickness{ 1 });
        rollFrame.BorderBrush(App().BrushFor(App().m_palette.StrokeStrong));
        rollFrame.Height(UnderRollHeight);
        rollFrame.Child(roll);
        controls::Grid::SetColumnSpan(rollFrame, 2);
        Place(right, rollFrame, 3, 0);
        m_ringsRoll = rollFrame;

        Place(layout, right, 0, 1);
        body.Children().Append(layout);
    }

    void ClipEditorController::RefreshRingRows() noexcept
    {
        try
        {
            for (size_t i = 0; i < m_ringRows.size(); ++i)
            {
                m_ringRows[i].Background(App().BrushFor(i == m_selectedRing ? seq::WithAlpha(App().m_palette.Accent, 0.10) : winrt::Microsoft::UI::Colors::Transparent()));
            }

            if (m_ringCanvas != nullptr)
            {
                m_ringCanvas.Invalidate();
            }
        }
        catch (...)
        {
        }
    }

    void ClipEditorController::FitGeneratorPanel() noexcept
    {
        try
        {
            // Section 28's panels size their own drawings.
            if (m_fitGenerator)
            {
                m_fitGenerator();
            }

            if (m_ringCanvas == nullptr)
            {
                return;
            }

            // As tall as the panel allows, leaving room for the caption and the line along the bottom.
            auto const available = Widgets().GeneratorPanel.ActualHeight() - 28.0 - 26.0 - 28.0;
            auto const size = std::clamp(available, MinimumRingSize, MaximumRingSize);

            m_ringCanvas.Width(size);
            m_ringCanvas.Height(size);

            if (m_ringsRoll == nullptr || m_ringsRollTitle == nullptr)
            {
                return;
            }

            // What's left of the width once the panel's padding, the drawing with its edge and the
            // table have theirs. Beside the table the roll is as tall as the table, or a little
            // taller for a ring or two. Under it, it has a height of its own.
            auto const left = Widgets().GeneratorPanel.ActualWidth() - 40.0 - (size + 21.0) - 20.0 - RingsTableWidth - 20.0;
            auto const beside = left >= MinimumBesideRollWidth;

            controls::Grid::SetRow(m_ringsRollTitle, beside ? 0 : 2);
            controls::Grid::SetColumn(m_ringsRollTitle, beside ? 1 : 0);
            controls::Grid::SetColumnSpan(m_ringsRollTitle, beside ? 1 : 2);

            controls::Grid::SetRow(m_ringsRoll, beside ? 1 : 3);
            controls::Grid::SetColumn(m_ringsRoll, beside ? 1 : 0);
            controls::Grid::SetColumnSpan(m_ringsRoll, beside ? 1 : 2);
            m_ringsRoll.Height(beside ? std::numeric_limits<double>::quiet_NaN() : UnderRollHeight);
            m_ringsRoll.MinHeight(beside ? MinimumBesideRollHeight : 0.0);
        }
        catch (...)
        {
        }
    }

    void ClipEditorController::UpdatePassCaption() noexcept
    {
        try
        {
            if (m_passCaption == nullptr)
            {
                return;
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Generator.has_value())
            {
                return;
            }

            auto const steps = seq::GeneratorStepCount(*clip);
            winrt::hstring text{};

            if (App().m_engine != nullptr && App().m_engine->IsPlaying() && m_editorPlayhead >= 0)
            {
                auto const step = m_editorPlayhead / std::max<int64_t>(1, clip->Generator->StepTicks);
                text = res::FormatString(L"GeneratorPassStepFormat", m_editorPass + 1, step + 1, steps);
            }
            else if (seq::IsSectionTwentyEightGenerator(clip->Generator->Type))
            {
                // The pass the drawing shows, which the person can pick.
                text = res::FormatString(L"GeneratorPassShownFormat", ShownGeneratorPass(*clip) + 1, steps);
            }
            else
            {
                text = res::FormatString(L"GeneratorStepsFormat", steps);
            }

            if (m_passCaption.Text() != text)
            {
                m_passCaption.Text(text);
            }
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    seq::Color ClipEditorController::ClipColor(seq::Clip const& clip) const
    {
        if (clip.Color.has_value())
        {
            return seq::FromRgb(*clip.Color);
        }

        auto const track = EditorTrack();
        return seq::FromRgb(track != nullptr ? track->Color : 0x6CCB5F);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnRingPressed(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (m_ringCanvas == nullptr || clip == nullptr || !clip->Generator.has_value() || App().m_readOnly)
            {
                return;
            }

            auto const point = args.GetCurrentPoint(m_ringCanvas);

            if (!point.Properties().IsLeftButtonPressed())
            {
                return;
            }

            auto const& rings = clip->Generator->Rings;
            auto const geometry = seq::MeasureRings(static_cast<float>(m_ringCanvas.ActualWidth()), static_cast<float>(m_ringCanvas.ActualHeight()), rings.size());
            auto const ring = seq::RingAtPoint(geometry, rings.size(), point.Position().X, point.Position().Y);

            if (ring == SIZE_MAX)
            {
                return;
            }

            m_selectedRing = ring;

            RingDrag drag{};
            drag.Active = true;
            drag.Ring = ring;
            drag.StartTurn = seq::TurnAtPoint(geometry, point.Position().X, point.Position().Y);
            drag.StartRotate = rings[ring].Rotate;
            drag.Rings = rings;
            m_ringDrag = std::move(drag);

            m_ringCanvas.CapturePointer(args.Pointer());
            RefreshRingRows();
            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick up a ring.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnRingMoved(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            if (!m_ringDrag.Active || m_ringCanvas == nullptr || m_ringDrag.Ring >= m_ringDrag.Rings.size())
            {
                return;
            }

            auto const point = args.GetCurrentPoint(m_ringCanvas).Position();
            auto const geometry = seq::MeasureRings(static_cast<float>(m_ringCanvas.ActualWidth()), static_cast<float>(m_ringCanvas.ActualHeight()), m_ringDrag.Rings.size());

            // Clockwise turns the hits later, the way Rotate does.
            auto delta = seq::TurnAtPoint(geometry, point.X, point.Y) - m_ringDrag.StartTurn;

            if (delta > 0.5)
            {
                delta -= 1.0;
            }
            else if (delta < -0.5)
            {
                delta += 1.0;
            }

            auto& ring = m_ringDrag.Rings[m_ringDrag.Ring];
            auto const steps = static_cast<int64_t>(std::max<uint8_t>(1, ring.Steps));
            auto const moved = static_cast<int64_t>(std::lround(delta * static_cast<double>(steps)));
            auto const rotate = static_cast<uint8_t>(((static_cast<int64_t>(m_ringDrag.StartRotate) + moved) % steps + steps) % steps);

            if (rotate != ring.Rotate)
            {
                ring.Rotate = rotate;
                m_ringDrag.Moved = true;

                for (auto const& canvas : m_generatorCanvases)
                {
                    canvas.Invalidate();
                }
            }

            args.Handled(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn a ring.")
    }

    void ClipEditorController::OnRingReleased()
    {
        try
        {
            if (!m_ringDrag.Active)
            {
                return;
            }

            // Cleared first: letting go of the capture comes straight back here.
            auto drag = std::move(m_ringDrag);
            m_ringDrag = RingDrag{};

            if (m_ringCanvas != nullptr)
            {
                m_ringCanvas.ReleasePointerCaptures();
                m_ringCanvas.Invalidate();
            }

            if (!drag.Moved)
            {
                return;
            }

            // Kept now, so the ring doesn't turn back while it waits; the table under it, which
            // shows each ring's numbers, follows once the release is over.
            EditGeneratorInPlace([&drag](seq::GeneratorSettings& generator)
            {
                if (drag.Ring < generator.Rings.size() && drag.Ring < drag.Rings.size())
                {
                    generator.Rings[drag.Ring].Rotate = drag.Rings[drag.Ring].Rotate;
                }
            });

            if (m_ringCanvas != nullptr)
            {
                m_ringCanvas.Invalidate();
            }

            QueueGeneratorPanelUpdate();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to turn a ring.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnRingWheel(input::PointerRoutedEventArgs const& args)
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (m_ringCanvas == nullptr || clip == nullptr || !clip->Generator.has_value() || App().m_readOnly || m_ringDrag.Active)
            {
                return;
            }

            auto const point = args.GetCurrentPoint(m_ringCanvas);
            auto const at = point.Position();
            auto const delta = point.Properties().MouseWheelDelta();
            auto const& rings = clip->Generator->Rings;
            auto const geometry = seq::MeasureRings(static_cast<float>(m_ringCanvas.ActualWidth()), static_cast<float>(m_ringCanvas.ActualHeight()), rings.size());
            auto const ring = seq::RingAtPoint(geometry, rings.size(), at.X, at.Y);

            if (ring == SIZE_MAX)
            {
                return;
            }

            args.Handled(true);

            // One notch changes the ring once. As on the range keyboard, a notch that comes again
            // once the panel was built under the pointer is skipped, and so is one from outside.
            if (delta == 0 || point.Timestamp() == m_lastRingWheel || at.X < 0 || at.Y < 0 ||
                at.X > m_ringCanvas.ActualWidth() || at.Y > m_ringCanvas.ActualHeight())
            {
                return;
            }

            m_lastRingWheel = point.Timestamp();

            // The wheel adds or takes away a pulse, and with Shift a step.
            auto const up = delta > 0;
            auto const shift = (args.KeyModifiers() & winrt::Windows::System::VirtualKeyModifiers::Shift) == winrt::Windows::System::VirtualKeyModifiers::Shift;

            m_selectedRing = ring;

            // Changed in place, so the next notch starts from this one; the table follows once
            // the wheel's event is over.
            QueueGeneratorPanelUpdate();
            EditGeneratorInPlace([ring, up, shift](seq::GeneratorSettings& generator)
            {
                if (ring >= generator.Rings.size())
                {
                    return;
                }

                auto& edited = generator.Rings[ring];

                if (shift)
                {
                    edited.Steps = static_cast<uint8_t>(std::clamp(edited.Steps + (up ? 1 : -1), 1, static_cast<int32_t>(seq::MaximumRingSteps)));
                    edited.Pulses = std::min(edited.Pulses, edited.Steps);
                }
                else
                {
                    edited.Pulses = static_cast<uint8_t>(std::clamp(edited.Pulses + (up ? 1 : -1), 0, static_cast<int32_t>(edited.Steps)));
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change a ring.")
    }

    // ---------------------------------------------------------------- a chance melody

    _Use_decl_annotations_
    controls::Slider ClipEditorController::MakeGeneratorSlider(winrt::hstring const& name, double maximum, double value, controls::TextBlock const& readout, std::function<void(double)> commit)
    {
        controls::Slider slider{};
        slider.Minimum(0);
        slider.Maximum(maximum);
        slider.StepFrequency(1);
        slider.SmallChange(1);
        slider.LargeChange(10);
        slider.Value(value);
        slider.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetName(slider, name);
        readout.Text(winrt::hstring{ std::format(L"{}%", std::lround(value)) });

        // Kept once it rests and isn't held, so a drag is one edit and the panel isn't rebuilt
        // under the pointer.
        auto const pending = std::make_shared<double>(value);
        auto const state = std::make_shared<SliderEdit>();
        auto const kept = std::make_shared<double>(value);

        xaml::DispatcherTimer rest{};
        rest.Interval(SliderRest);

        auto const keep = [pending, kept, commit]()
        {
            if (*pending != *kept)
            {
                *kept = *pending;
                commit(*pending);
            }
        };

        state->Finish = [timer = winrt::make_weak(rest), keep](bool apply)
        {
            if (auto current = timer.get()) { current.Stop(); }
            if (apply) { keep(); }
        };
        std::erase_if(m_sliderEdits, [](auto const& edit) { return edit.expired(); });
        m_sliderEdits.emplace_back(state);

        rest.Tick([state, keep](foundation::IInspectable const& sender, auto&&)
        {
            if (!state->Held)
            {
                sender.as<xaml::DispatcherTimer>().Stop();
                keep();
            }
        });

        slider.ValueChanged([readout, pending, rest](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            *pending = args.NewValue();
            readout.Text(winrt::hstring{ std::format(L"{}%", std::lround(args.NewValue())) });
            rest.Stop();
            rest.Start();
        });

        slider.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler([state](auto&&, auto&&)
        {
            state->Held = true;
        })), true);

        auto const letGo = winrt::box_value(input::PointerEventHandler([state, rest, keep](auto&&, auto&&)
        {
            state->Held = false;
            rest.Stop();
            keep();
        }));

        slider.AddHandler(xaml::UIElement::PointerReleasedEvent(), letGo, true);
        slider.AddHandler(xaml::UIElement::PointerCaptureLostEvent(), letGo, true);
        slider.Unloaded([state, rest, keep](auto&&, auto&&)
        {
            state->Held = false;
            rest.Stop();
            keep();
        });

        return slider;
    }

    _Use_decl_annotations_
    void ClipEditorController::AddMelodySettings(controls::StackPanel const& body, seq::Clip const& clip, std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit)
    {
        auto const& generator = *clip.Generator;
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const strong = App().BrushFor(App().m_palette.Text2);

        controls::Grid layout{};
        layout.ColumnSpacing(20);
        AddColumns(layout, { Pixels(300), Star() });

        // Its settings, down the left (comp 4).
        controls::StackPanel form{};
        form.Spacing(6);

        auto const pair = [&](xaml::FrameworkElement const& first, xaml::FrameworkElement const& second, wchar_t const* joinKey)
        {
            controls::Grid grid{};
            grid.ColumnSpacing(8);

            if (joinKey != nullptr)
            {
                AddColumns(grid, { Star(), xaml::GridLengthHelper::Auto(), Star() });
                Place(grid, first, 0, 0);
                Place(grid, Text(res::GetString(joinKey), secondary), 0, 1);
                Place(grid, second, 0, 2);
            }
            else
            {
                AddColumns(grid, { Star(), Pixels(44) });
                Place(grid, first, 0, 0);
                Place(grid, second, 0, 1);
            }

            first.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            form.Children().Append(grid);
        };

        auto const heading = [&](wchar_t const* key)
        {
            auto block = Text(res::GetString(key), secondary, 12);
            block.Margin(xaml::Thickness{ 0, 6, 0, 0 });
            form.Children().Append(block);
        };

        // The key and the scale.
        heading(L"GeneratorScale");

        controls::ComboBox key{};
        automation::AutomationProperties::SetName(key, res::GetString(L"GeneratorKey"));

        controls::ComboBox scale{};
        automation::AutomationProperties::SetName(scale, res::GetString(L"GeneratorScale"));

        // Song key first, then the roots (MainWindowChordFollow.cpp).
        FillGeneratorKeyPickers(key, scale, clip, edit);

        {
            controls::Grid grid{};
            grid.ColumnSpacing(8);
            AddColumns(grid, { Pixels(110), Star() });
            key.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            scale.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            Place(grid, key, 0, 0);
            Place(grid, scale, 0, 1);
            form.Children().Append(grid);
        }

        form.Children().Append(App().MakeChordTonesSwitch(generator, edit));

        auto const numberBox = [&](wchar_t const* nameKey, double minimum, double maximum, double value, std::optional<bool> note, std::function<void(seq::GeneratorSettings&, double)> apply)
        {
            auto box = MakeNumberBox(res::GetString(nameKey), minimum, maximum, value, note);

            box.ValueChanged([edit, apply](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
            {
                auto const newValue = args.NewValue();

                if (std::isfinite(newValue) && newValue != args.OldValue())
                {
                    edit([apply, newValue](seq::GeneratorSettings& edited) { apply(edited, newValue); });
                }
            });

            return box;
        };

        // The range.
        heading(L"GeneratorRange");
        pair(numberBox(L"GeneratorLowNote", 0, 127, generator.LowNote, true, [](seq::GeneratorSettings& edited, double value) { edited.LowNote = static_cast<uint8_t>(std::lround(value)); }),
            numberBox(L"GeneratorHighNote", 0, 127, generator.HighNote, true, [](seq::GeneratorSettings& edited, double value) { edited.HighNote = static_cast<uint8_t>(std::lround(value)); }),
            L"GeneratorRangeTo");

        // How far it may jump, and whether it starts and ends on the root (design section 28).
        AddKeyRules(form, clip, edit);

        // How busy, and how much it keeps from the pass before, as sliders.
        auto const clipId = clip.Id;
        auto const weak = WeakEditor();

        heading(L"GeneratorBusy");
        auto busyValue = Text(winrt::hstring{}, strong);
        auto busy = MakeGeneratorSlider(res::GetString(L"GeneratorBusy"), 100, generator.Busy, busyValue, [edit](double value)
        {
            edit([value](seq::GeneratorSettings& edited) { edited.Busy = static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 100L)); });
        });
        AttachGeneratorControllerMenu(busy, seq::GeneratorControlBusy);
        AttachGeneratorControllerMenu(key, seq::GeneratorControlKey);
        pair(busy, busyValue, nullptr);

        heading(L"GeneratorKeep");
        auto keepValue = Text(winrt::hstring{}, strong);
        auto keep = MakeGeneratorSlider(res::GetString(L"GeneratorKeep"), 100, generator.Keep, keepValue, [edit](double value)
        {
            edit([value](seq::GeneratorSettings& edited) { edited.Keep = static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 100L)); });
        });
        keep.IsEnabled(generator.ChangesEachPass);
        pair(keep, keepValue, nullptr);
        form.Children().Append(Text(res::GetString(generator.ChangesEachPass ? L"GeneratorKeepHelp" : L"GeneratorKeepOff"), secondary, 11));

        // Velocity, and how long each note lasts.
        heading(L"GeneratorVelocity");
        pair(numberBox(L"GeneratorVelocityFrom", 0, 100, Percent(generator.VelocityLow), false, [](seq::GeneratorSettings& edited, double value) { edited.VelocityLow = FromPercent(value); }),
            numberBox(L"GeneratorVelocityTo", 0, 100, Percent(generator.VelocityHigh), false, [](seq::GeneratorSettings& edited, double value) { edited.VelocityHigh = FromPercent(value); }),
            L"GeneratorRangeTo");

        heading(L"GeneratorNoteLength");
        {
            auto length = numberBox(L"GeneratorNoteLength", 1, 1600, generator.NoteLength, false,
                [](seq::GeneratorSettings& edited, double value) { edited.NoteLength = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, 1600L)); });
            length.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            length.Width(140);
            form.Children().Append(length);
        }

        controls::Button makeNotes{};
        makeNotes.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>());
        makeNotes.Content(winrt::box_value(res::GetString(L"GeneratorMakeNotesFromPasses")));
        makeNotes.Margin(xaml::Thickness{ 0, 8, 0, 0 });
        makeNotes.Click([weak, clipId](auto&&, auto&&)
        {
            if (auto s = weak.get(); s && s->ClipId() == clipId)
            {
                s->MakeNotesFromPattern();
            }
        });
        form.Children().Append(makeNotes);

        controls::Border formEdge{};
        formEdge.BorderThickness(xaml::Thickness{ 0, 0, 1, 0 });
        formEdge.BorderBrush(App().BrushFor(App().m_palette.Divider));
        formEdge.Padding(xaml::Thickness{ 0, 0, 20, 0 });
        formEdge.Child(form);
        Place(layout, formEdge, 0, 0);

        // The first four passes, each with what's new since the one before outlined. One is enough
        // when every pass is the same.
        controls::StackPanel passes{};
        passes.Spacing(8);
        passes.Children().Append(SectionTitle(res::GetString(generator.ChangesEachPass ? L"GeneratorFirstPasses" : L"GeneratorEveryPass"), secondary));

        auto const count = generator.ChangesEachPass ? uint64_t{ 4 } : uint64_t{ 1 };
        auto const low = static_cast<uint8_t>(std::max(0, std::min(generator.LowNote, generator.HighNote) - 1));
        auto const high = static_cast<uint8_t>(std::min(127, std::max(generator.LowNote, generator.HighNote) + 1));
        auto const color = ClipColor(clip);

        std::vector<seq::RollNote> previous{};

        for (uint64_t pass = 0; pass < count; ++pass)
        {
            auto notes = std::make_shared<std::vector<seq::RollNote>>();
            size_t fresh{ 0 };

            seq::ForEachGeneratorNote(clip, 0, clip.Length, pass, 0, clip.Length, true, [&](seq::Note const& note)
            {
                auto const before = std::any_of(previous.begin(), previous.end(), [&note](seq::RollNote const& old)
                {
                    return old.Tick == note.Tick && old.Number == note.Number;
                });

                auto const isNew = pass > 0 && !before;
                fresh += isNew ? 1 : 0;
                notes->push_back(seq::RollNote{ note.Tick, note.Length, note.Number, note.Velocity, isNew });
            });

            previous = *notes;

            controls::Grid row{};
            row.ColumnSpacing(10);
            AddColumns(row, { Pixels(84), Star() });

            controls::StackPanel label{};
            label.VerticalAlignment(xaml::VerticalAlignment::Top);
            label.Margin(xaml::Thickness{ 0, 4, 0, 0 });

            auto passName = Text(res::FormatString(L"GeneratorPassFormat", pass + 1), strong, 12);
            passName.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            label.Children().Append(passName);

            auto const detail = pass == 0
                ? res::GetString(generator.ChangesEachPass ? L"GeneratorFirstPass" : L"GeneratorEveryPassDetail")
                : res::FormatString(fresh == 1 ? L"GeneratorNewNoteOne" : L"GeneratorNewNotesFormat", fresh);
            label.Children().Append(Text(detail, secondary, 11));
            Place(row, label, 0, 0);

            auto const length = clip.Length;
            auto const canvas = MakeGeneratorCanvas([weak, notes, length, low, high, color, pass](canvas::CanvasDrawingSession const& ds, float width, float height)
            {
                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                auto const& meter = s->App().m_doc.Meter.empty() ? seq::MeterChange{} : s->App().m_doc.Meter.front();
                auto const playing = s->App().m_engine != nullptr && s->App().m_engine->IsPlaying() && s->m_editorPlayhead >= 0 && s->m_editorPass % 4 == pass;

                seq::DrawRoll(ds, width, height, *notes, length, seq::TicksPerBar(meter), seq::TicksPerBeat(meter), low, high, 0.0f, color, playing ? s->m_editorPlayhead : -1, s->App().m_palette);
            });

            canvas.Height(PassRollHeight);
            automation::AutomationProperties::SetName(canvas, res::FormatString(L"GeneratorPassFormat", pass + 1));

            controls::Border frame{};
            frame.CornerRadius(xaml::CornerRadius{ 4, 4, 4, 4 });
            frame.BorderThickness(xaml::Thickness{ 1 });
            frame.BorderBrush(App().BrushFor(App().m_palette.StrokeStrong));
            frame.Child(canvas);
            Place(row, frame, 0, 1);

            passes.Children().Append(row);
        }

        Place(layout, passes, 0, 1);
        body.Children().Append(layout);
    }

    // ---------------------------------------------------------------- edits

    _Use_decl_annotations_
    seq::UndoStepHandle ClipEditorController::EditGenerator(std::wstring const& name, std::function<void(seq::GeneratorSettings&)> const& edit) noexcept
    {
        try
        {
            // Words still being typed go in first, as an edit of their own.
            FlushGeneratorText();

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || clip->Kind != seq::ClipKind::Generator || !clip->Generator.has_value())
            {
                return seq::NoUndoStep;
            }

            auto after = *clip->Generator;
            edit(after);
            seq::NormalizeGenerator(after);

            if (SameGenerator(*clip->Generator, after))
            {
                UpdateGeneratorPanel();
                return seq::NoUndoStep;
            }

            if (App().m_readOnly)
            {
                App().ShowMessage(res::GetString(L"ReadOnlyEdit"));
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipGeneratorChange(ClipId(), *clip->Generator, std::move(after)));

            auto const handle = App().m_undo.ApplyAndCommit(App().m_doc, name, std::move(changes));
            App().DocumentChanged();
            RefreshEditor();
            return handle;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the generator.")
        return seq::NoUndoStep;
    }

    _Use_decl_annotations_
    void ClipEditorController::SetGeneratorType(seq::GeneratorType type) noexcept
    {
        EditGenerator(std::wstring{ res::GetString(L"UndoGeneratorSettings") }, [type](seq::GeneratorSettings& generator)
        {
            auto const from = generator.Type;
            generator.Type = type;

            // A Euclidean rhythm starts with the comp's rings rather than none.
            if (generator.Type == seq::GeneratorType::Euclidean && generator.Rings.empty())
            {
                generator.Rings = seq::MakeEuclideanGenerator().Rings;
            }

            // Section 28's generators grow and change, so they start out changing each pass, with a
            // key and range wide enough to play in, and drums on channel 10.
            if (seq::IsSectionTwentyEightGenerator(type) && !seq::IsSectionTwentyEightGenerator(from))
            {
                auto const made = seq::MakeSectionTwentyEightGenerator(type);
                generator.ChangesEachPass = true;
                generator.VelocityBy = made.VelocityBy;

                if (seq::ScaleNotes(generator.ScaleRoot, generator.Scale, generator.LowNote, generator.HighNote).size() < 8)
                {
                    generator.ScaleRoot = made.ScaleRoot;
                    generator.Scale = made.Scale;
                    generator.LowNote = made.LowNote;
                    generator.HighNote = made.HighNote;
                }
            }

            if (type == seq::GeneratorType::LifeDrums && from != seq::GeneratorType::LifeDrums)
            {
                generator.Channel = 9;
                generator.Voice = seq::LifeVoice::All;
            }

            // Block chords starts with each chord held as long as it lasts.
            if (type == seq::GeneratorType::BlockChords && from != seq::GeneratorType::BlockChords)
            {
                generator.NoteLength = 100;
                generator.ArpSource = generator.ArpSource == seq::ArpeggiatorSource::Track ? seq::ArpeggiatorSource::Track : seq::ArpeggiatorSource::Chords;
            }

            seq::PrepareGenerator(generator);
        });

        UpdateGeneratorToolbar();
    }

    // ---------------------------------------------------------------- the header

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorBarsChanged(controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
    {
        try
        {
            if (m_updatingPatternUi)
            {
                return;
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());
            auto const value = args.NewValue();

            // Only a generator has this box, and a value it lets go of as another clip opens was
            // typed for the clip before: it changes nothing.
            if (clip == nullptr || clip->Kind != seq::ClipKind::Generator || !std::isfinite(value) ||
                (!m_generatorBarsClip.empty() && m_generatorBarsClip != ClipId()))
            {
                UpdateGeneratorToolbar();
                return;
            }

            auto const& meter = App().m_doc.Meter.empty() ? seq::MeterChange{} : App().m_doc.Meter.front();
            auto const bars = std::clamp(std::lround(value), 1L, 16L);
            auto const length = static_cast<int64_t>(bars) * seq::TicksPerBar(meter);

            if (length == clip->Length)
            {
                return;
            }

            auto changed = *clip;
            changed.Length = length;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipSettingsChange(*clip, changed));

            App().m_undo.ApplyAndCommit(App().m_doc, std::wstring{ res::GetString(L"UndoGeneratorSettings") }, std::move(changes));
            App().DocumentChanged();
            RefreshEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the generator's length.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorStepSizeChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        if (m_updatingPatternUi)
        {
            return;
        }

        auto const index = Widgets().GeneratorStepSizeCombo.SelectedIndex();
        auto const choices = StepChoices(m_stepChoicesForArp);

        if (index < 0 || static_cast<size_t>(index) >= choices.size())
        {
            return;
        }

        auto const ticks = choices[static_cast<size_t>(index)];

        // A chip speed plays its notes back to back, so they blur into one sound rather than
        // clicking. The note length goes to 100% with it, in the same undo step.
        auto const chip = m_stepChoicesForArp && seq::IsArpeggiatorChipRate(ticks);

        EditGenerator(std::wstring{ res::GetString(L"UndoGeneratorSettings") }, [ticks, chip](seq::GeneratorSettings& generator)
        {
            generator.StepTicks = ticks;

            if (chip && generator.NoteLength < 100)
            {
                generator.NoteLength = 100;
            }
        });
    }

    _Use_decl_annotations_
    void ClipEditorController::FillGeneratorStepSizes(bool arpeggiator) noexcept
    {
        try
        {
            auto const updating = m_updatingPatternUi;
            m_updatingPatternUi = true;

            Widgets().GeneratorStepSizeCombo.Items().Clear();

            for (auto const ticks : StepChoices(arpeggiator))
            {
                midiapp::AppendChoice(Widgets().GeneratorStepSizeCombo.Items(), res::GetString(L"PatternStepSize" + std::to_wstring(ticks)));
            }

            // Wide enough for the longest choice (Whole note triplet, Chip 1/256).
            dialogparts::FitComboToChoices(Widgets().GeneratorStepSizeCombo, 96.0);
            m_stepChoicesForArp = arpeggiator;
            m_updatingPatternUi = updating;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the step sizes.")
    }

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorSameClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        EditGenerator(std::wstring{ res::GetString(L"UndoGeneratorSettings") }, [](seq::GeneratorSettings& generator) { generator.ChangesEachPass = false; });
        UpdateGeneratorToolbar();
    }

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorChangesClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        EditGenerator(std::wstring{ res::GetString(L"UndoGeneratorSettings") }, [](seq::GeneratorSettings& generator) { generator.ChangesEachPass = true; });
        UpdateGeneratorToolbar();
    }

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorSeedKeyDown(foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
        {
            CommitGeneratorSeed();
            args.Handled(true);
        }
        else if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
        {
            UpdateGeneratorToolbar();
            args.Handled(true);
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::OnGeneratorSeedCommitted(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        CommitGeneratorSeed();
    }

    seq::CommandResult ClipEditorController::CommitGeneratorSeed() noexcept
    {
        try
        {
            if (m_updatingPatternUi)
            {
                return seq::CommandNotAvailable(L"ClipEditorFinishField");
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Generator.has_value())
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }

            // Up to eight hex digits are the seed itself. Anything else is words, which make the
            // seed and are kept, so the box still shows them (design section 28).
            std::wstring text{ Widgets().GeneratorSeedBox.Text() };
            auto const first = text.find_first_not_of(L" \t");
            text = first == std::wstring::npos ? std::wstring{} : text.substr(first, text.find_last_not_of(L" \t") - first + 1);

            if (text.empty())
            {
                App().ShowMessage(res::GetString(L"GeneratorSeedInvalid"));
                UpdateGeneratorToolbar();
                return seq::CommandNotAvailable(L"GeneratorSeedInvalid");
            }

            auto const number = seq::SeedFromHex(text);
            auto const seed = number.value_or(seq::SeedFromWords(text));
            auto const words = number.has_value() ? std::wstring{} : text.substr(0, 64);

            if (seed == clip->Seed && words == clip->SeedWords)
            {
                UpdateGeneratorToolbar();
                return seq::CommandDone();
            }

            auto changed = *clip;
            changed.Seed = seed;
            changed.SeedWords = words;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipSettingsChange(*clip, changed));

            App().m_undo.ApplyAndCommit(App().m_doc, std::wstring{ res::GetString(L"UndoSeed") }, std::move(changes));
            if (App().ShowRefusedEdit()) { return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The clip seed edit was refused."); }
            App().DocumentChanged();
            RefreshEditor();
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the seed.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Changing the clip seed threw.");
    }
}
