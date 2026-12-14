// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The response curve editor's controls: the layouts for the inspector and the dialog, and every card
// in them. What the controls do is in ResponseCurveEditor.cpp. The layout follows the comps in
// prototypes\midi-patchbay\design (9 and 10 are the dialog, 11 is the graph's menu and keys).

#include "pch.h"
#include "ResponseCurveEditor.h"
#include "DialogParts.h"
#include "MessageText.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace midipatchbay
{
    namespace
    {
        // The square the curve is drawn in. The inspector is 300 pixels wide, and the graph's labels
        // take 64 more.
        constexpr double InspectorPlotSize = 180.0;
        constexpr double DialogPlotSize = 250.0;

        constexpr double ThumbnailSize = 36.0;
        constexpr double TileThumbnailSize = 48.0;
        constexpr double TileWidth = 104.0;

        // Start from shows each group of shapes in one row. WinUI's flyouts stop at 456 pixels, too
        // narrow for a row, so this one is let out to fit it, with room for the flyout's padding and
        // border and the content's margin.
        constexpr int32_t TilesPerRow = 5;
        constexpr double StartFromFlyoutMaxWidth = TilesPerRow * TileWidth + 64.0;

        // The other curves behind the one being edited, in turn. Soft colors, so they never fight with
        // the curve being drawn.
        constexpr winrt::Windows::UI::Color OtherColors[] =
        {
            { 255, 110, 160, 220 },
            { 255, 110, 190, 130 },
            { 255, 190, 140, 220 },
            { 255, 220, 175, 95 },
            { 255, 110, 190, 190 },
            { 255, 220, 130, 160 },
            { 255, 160, 160, 110 },
            { 255, 150, 150, 150 },
        };

        media::Brush ThemeBrush(_In_ std::wstring_view key)
        {
            return ThemeBrushes::Current().Get(key);
        }

        controls::TextBlock Words(
            _In_ winrt::hstring const& text,
            _In_ double size,
            _In_ std::wstring_view brush = L"TextFillColorPrimaryBrush",
            _In_ bool bold = false)
        {
            controls::TextBlock block{};

            block.Text(text);
            block.FontSize(size);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Foreground(ThemeBrush(brush));

            if (bold)
            {
                block.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            }

            return block;
        }

        controls::StackPanel Column(_In_ double spacing)
        {
            controls::StackPanel panel{};
            panel.Spacing(spacing);
            return panel;
        }

        controls::StackPanel Row(_In_ double spacing)
        {
            controls::StackPanel panel{};
            panel.Orientation(controls::Orientation::Horizontal);
            panel.Spacing(spacing);
            return panel;
        }

        controls::Button PlainButton(_In_ winrt::hstring const& text)
        {
            controls::Button button{};
            button.Content(winrt::box_value(text));
            return button;
        }

        xaml::GridLength Star()
        {
            return xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star);
        }

        // "36, 38, 42-46": a dash for three in a row or more.
        std::wstring FormatNumberList(_In_ std::array<bool, 128> const& list)
        {
            std::wstring text{};

            size_t i{ 0 };

            while (i < list.size())
            {
                if (!list[i])
                {
                    i++;
                    continue;
                }

                auto end = i;

                while (end + 1 < list.size() && list[end + 1])
                {
                    end++;
                }

                if (!text.empty())
                {
                    text += L", ";
                }

                if (end - i >= 2)
                {
                    text += std::format(L"{}-{}", i, end);
                }
                else
                {
                    for (auto n = i; n <= end; n++)
                    {
                        text += (n == i ? L"" : L", ");
                        text += std::to_wstring(n);
                    }
                }

                i = end + 1;
            }

            return text;
        }

        // Boxes hold the shown unit: 0-100 or 0-127, to the decimal places the setting asks for.
        void ConfigureValueBox(_In_ controls::NumberBox const& box)
        {
            auto const top = CurveShowsPercent() ? 100.0 : 127.0;

            box.Minimum(0.0);
            box.Maximum(top);

            winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter{};
            formatter.IntegerDigits(1);
            formatter.FractionDigits(CurveDecimals());
            formatter.IsGrouped(false);

            box.NumberFormatter(formatter);
        }

        controls::NumberBox ValueBox(_In_ winrt::hstring const& header)
        {
            auto box = parts::NumberBox(header, 0.0, 100.0, 0.0, 10.0);

            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            ConfigureValueBox(box);

            return box;
        }

        void SetBoxValue(_In_ controls::NumberBox const& box, _In_ double value)
        {
            if (std::isnan(box.Value()) || std::abs(box.Value() - value) > 1.0e-9)
            {
                box.Value(value);
            }
        }
    }

    // ------------------------------------------------------------------ the whole editor

    void ResponseCurveEditor::Build()
    {
        m_updating = true;
        auto const done = wil::scope_exit([this]() { m_updating = false; });

        m_graph = midiapp::CurveGraph::Create(GraphText(), IsDialog() ? DialogPlotSize : InspectorPlotSize);

        auto weak = weak_from_this();

        m_graph->Changed = [weak](std::vector<midiapp::CurvePoint> const& points, bool final)
            {
                auto const self = weak.lock();

                if (!self || self->m_stopped || self->m_updating)
                {
                    return;
                }

                self->CurrentPoints() = points;
                self->Commit(final);
            };

        m_graph->SelectionChanged = [weak](size_t)
            {
                auto const self = weak.lock();

                if (!self || self->m_stopped || self->m_updating)
                {
                    return;
                }

                self->m_updating = true;
                auto const reset = wil::scope_exit([self]() { self->m_updating = false; });

                self->RefreshPoint();
                self->RefreshTable();
            };

        m_compiled = midiapp::CompileCurve(CurrentPoints(), true);

        m_root = IsDialog() ? BuildDialogLayout() : BuildInspectorLayout();

        RefreshAll();
    }

    xaml::UIElement ResponseCurveEditor::BuildInspectorLayout()
    {
        auto body = Column(10);

        body.Children().Append(BuildReshapeChoices());

        m_curvePicker = controls::ComboBox{};
        m_curvePicker.Header(winrt::box_value(resources::GetString(L"ResponseCurveWhich")));
        m_curvePicker.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

        {
            auto weak = weak_from_this();

            m_curvePicker.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                {
                    auto const self = weak.lock();
                    auto const box = sender.try_as<controls::ComboBox>();

                    if (self && box && !self->m_stopped && !self->m_updating && box.SelectedIndex() >= 0)
                    {
                        self->SelectCurve(static_cast<size_t>(box.SelectedIndex()));
                    }
                });
        }

        m_curvePickerHost = Column(0);
        m_curvePickerHost.Children().Append(m_curvePicker);
        body.Children().Append(m_curvePickerHost);

        auto const element = m_graph->Element();
        element.as<xaml::FrameworkElement>().HorizontalAlignment(xaml::HorizontalAlignment::Left);
        body.Children().Append(element);

        body.Children().Append(parts::Hint(resources::GetString(L"ResponseCurveGraphHint")));
        body.Children().Append(BuildStartFromButton());

        m_sentenceText = Words(L"", 12, L"TextFillColorSecondaryBrush");
        body.Children().Append(m_sentenceText);

        body.Children().Append(BuildSnapCheck());
        body.Children().Append(BuildListenCheck());

        m_listenStatus = parts::Hint(L"");
        m_listenStatus.Visibility(xaml::Visibility::Collapsed);
        body.Children().Append(m_listenStatus);

        return body;
    }

    xaml::UIElement ResponseCurveEditor::BuildDialogLayout()
    {
        auto page = Column(16);

        // What it reshapes, and how the numbers read.
        {
            controls::Grid top{};
            top.ColumnSpacing(16);

            for (int i = 0; i < 2; i++)
            {
                controls::ColumnDefinition column{};
                column.Width(Star());
                top.ColumnDefinitions().Append(column);
            }

            auto const reshape = BuildReshapeCard();
            auto const values = BuildValuesCard();

            controls::Grid::SetColumn(values.as<xaml::FrameworkElement>(), 1);

            top.Children().Append(reshape);
            top.Children().Append(values);

            page.Children().Append(top);
        }

        // The graph on the left, and what is around it on the right.
        {
            controls::Grid main{};
            main.ColumnSpacing(16);

            controls::ColumnDefinition left{};
            left.Width(xaml::GridLengthHelper::Auto());
            main.ColumnDefinitions().Append(left);

            controls::ColumnDefinition right{};
            right.Width(Star());
            right.MinWidth(380);
            main.ColumnDefinitions().Append(right);

            auto const graphCard = BuildGraphCard();
            graphCard.as<xaml::FrameworkElement>().VerticalAlignment(xaml::VerticalAlignment::Top);
            main.Children().Append(graphCard);

            auto column = Column(12);

            m_curvesCard = BuildCurvesCard();
            m_scopeCard = BuildScopeCard();

            column.Children().Append(m_curvesCard);
            column.Children().Append(m_scopeCard);
            column.Children().Append(BuildPointCard());
            column.Children().Append(BuildTableCard());

            controls::Grid::SetColumn(column, 1);
            main.Children().Append(column);

            page.Children().Append(main);
        }

        page.Children().Append(BuildSentenceCard());

        return page;
    }

    // ------------------------------------------------------------------ the top row

    xaml::UIElement ResponseCurveEditor::BuildReshapeChoices()
    {
        auto weak = weak_from_this();

        auto const names = [](size_t i) { return DescribeCurveReshape(static_cast<CurveReshape>(i)); };

        auto const choose = [weak](int32_t index)
            {
                auto const self = weak.lock();

                if (self && !self->m_stopped && !self->m_updating && index >= 0 && index < static_cast<int32_t>(CurveReshapeCount))
                {
                    self->SetReshape(static_cast<CurveReshape>(index));
                }
            };

        if (IsDialog())
        {
            m_reshapeChoices = controls::RadioButtons{};
            m_reshapeChoices.MaxColumns(3);

            for (size_t i = 0; i < CurveReshapeCount; i++)
            {
                ::midiapp::AppendChoice(m_reshapeChoices.Items(), names(i));
            }

            m_reshapeChoices.SelectionChanged([choose](foundation::IInspectable const& sender, auto&&)
                {
                    if (auto const list = sender.try_as<controls::RadioButtons>())
                    {
                        choose(list.SelectedIndex());
                    }
                });

            return m_reshapeChoices;
        }

        m_reshapeBox = controls::ComboBox{};
        m_reshapeBox.Header(winrt::box_value(resources::GetString(L"ResponseCurveWhatItReshapes")));
        m_reshapeBox.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

        for (size_t i = 0; i < CurveReshapeCount; i++)
        {
            ::midiapp::AppendChoice(m_reshapeBox.Items(), names(i));
        }

        m_reshapeBox.SelectionChanged([choose](foundation::IInspectable const& sender, auto&&)
            {
                if (auto const box = sender.try_as<controls::ComboBox>())
                {
                    choose(box.SelectedIndex());
                }
            });

        return m_reshapeBox;
    }

    xaml::UIElement ResponseCurveEditor::BuildReshapeCard()
    {
        auto body = Column(8);

        body.Children().Append(parts::Heading(resources::GetString(L"ResponseCurveWhatItReshapes")));
        body.Children().Append(BuildReshapeChoices());

        m_reshapeHint = parts::Hint(L"");
        body.Children().Append(m_reshapeHint);

        return parts::Card(body);
    }

    xaml::UIElement ResponseCurveEditor::BuildValuesCard()
    {
        auto body = Column(8);

        body.Children().Append(parts::Heading(resources::GetString(L"ResponseCurveHowValuesAreShown")));

        m_valuesText = Words(L"", 13);
        body.Children().Append(m_valuesText);

        body.Children().Append(parts::Hint(resources::GetString(L"ResponseCurveHowValuesAreShownHint")));

        return parts::Card(body);
    }

    // ------------------------------------------------------------------ the graph

    controls::CheckBox ResponseCurveEditor::BuildSnapCheck()
    {
        m_snapCheck = parts::Check(resources::GetString(L"ResponseCurveSnap"), m_snap);

        controls::ToolTipService::SetToolTip(m_snapCheck, winrt::box_value(resources::GetString(L"ResponseCurveSnapHint")));

        auto weak = weak_from_this();

        auto const set = [weak](bool on)
            {
                auto const self = weak.lock();

                if (self && !self->m_stopped && !self->m_updating)
                {
                    self->m_snap = on;
                    self->m_graph->SetSnapToSevenBitSteps(on);
                }
            };

        m_snapCheck.Checked([set](auto&&, auto&&) { set(true); });
        m_snapCheck.Unchecked([set](auto&&, auto&&) { set(false); });

        return m_snapCheck;
    }

    controls::CheckBox ResponseCurveEditor::BuildOthersCheck()
    {
        m_othersCheck = parts::Check(resources::GetString(L"ResponseCurveShowOthers"), m_showOthers);

        auto weak = weak_from_this();

        auto const set = [weak](bool on)
            {
                auto const self = weak.lock();

                if (self && !self->m_stopped && !self->m_updating)
                {
                    self->m_showOthers = on;
                    self->RefreshGraph();
                }
            };

        m_othersCheck.Checked([set](auto&&, auto&&) { set(true); });
        m_othersCheck.Unchecked([set](auto&&, auto&&) { set(false); });

        return m_othersCheck;
    }

    controls::CheckBox ResponseCurveEditor::BuildListenCheck()
    {
        m_listenCheck = parts::Check(resources::GetString(L"ResponseCurveListen"), false);

        controls::ToolTipService::SetToolTip(m_listenCheck, winrt::box_value(resources::GetString(L"ResponseCurveListenHint")));

        auto weak = weak_from_this();

        auto const set = [weak](bool on)
            {
                auto const self = weak.lock();

                if (self && !self->m_stopped && !self->m_updating)
                {
                    self->SetListening(on, self->m_learn);
                }
            };

        m_listenCheck.Checked([set](auto&&, auto&&) { set(true); });
        m_listenCheck.Unchecked([set](auto&&, auto&&) { set(false); });

        return m_listenCheck;
    }

    xaml::UIElement ResponseCurveEditor::BuildLegend()
    {
        auto legend = Row(16);

        auto const item = [](xaml::UIElement const& sample, winrt::hstring const& text)
            {
                auto row = Row(6);

                row.Children().Append(sample);

                auto label = Words(text, 11, L"TextFillColorSecondaryBrush");
                label.VerticalAlignment(xaml::VerticalAlignment::Center);
                row.Children().Append(label);

                return row;
            };

        shapes::Rectangle solid{};
        solid.Width(18);
        solid.Height(3);
        solid.RadiusX(1.5);
        solid.RadiusY(1.5);
        solid.VerticalAlignment(xaml::VerticalAlignment::Center);
        solid.Fill(ThemeBrush(L"AccentFillColorDefaultBrush"));

        shapes::Line dashed{};
        dashed.X1(0);
        dashed.X2(18);
        dashed.Y1(0);
        dashed.Y2(0);
        dashed.Width(18);
        dashed.VerticalAlignment(xaml::VerticalAlignment::Center);
        dashed.StrokeThickness(1.0);
        dashed.Stroke(ThemeBrush(L"TextFillColorTertiaryBrush"));
        dashed.StrokeDashArray(MakeDashArray(3.0, 3.0));

        shapes::Ellipse dot{};
        dot.Width(10);
        dot.Height(10);
        dot.VerticalAlignment(xaml::VerticalAlignment::Center);
        dot.Fill(media::SolidColorBrush(winrt::Windows::UI::Color{ 255, 255, 122, 92 }));

        legend.Children().Append(item(solid, resources::GetString(L"ResponseCurveLegendThis")));
        legend.Children().Append(item(dashed, resources::GetString(L"ResponseCurveLegendStraight")));
        legend.Children().Append(item(dot, resources::GetString(L"ResponseCurveLegendLive")));

        return legend;
    }

    xaml::UIElement ResponseCurveEditor::BuildGraphCard()
    {
        auto body = Column(10);

        // As wide as the graph and its legend, so the hint wraps under it and the right side keeps the room.
        if (IsDialog())
        {
            body.Width(350.0);
        }

        // The curve's name, and where its starting shapes are.
        {
            controls::Grid header{};
            header.ColumnSpacing(12);

            controls::ColumnDefinition nameColumn{};
            nameColumn.Width(Star());
            header.ColumnDefinitions().Append(nameColumn);

            controls::ColumnDefinition buttonColumn{};
            buttonColumn.Width(xaml::GridLengthHelper::Auto());
            header.ColumnDefinitions().Append(buttonColumn);

            m_graphHeading = parts::Heading(L"");
            m_graphHeading.VerticalAlignment(xaml::VerticalAlignment::Center);
            header.Children().Append(m_graphHeading);

            auto const start = BuildStartFromButton();
            controls::Grid::SetColumn(start, 1);
            header.Children().Append(start);

            body.Children().Append(header);
        }

        auto const graph = m_graph->Element();
        graph.as<xaml::FrameworkElement>().HorizontalAlignment(xaml::HorizontalAlignment::Left);
        body.Children().Append(graph);

        body.Children().Append(BuildLegend());

        body.Children().Append(BuildSnapCheck());
        body.Children().Append(BuildOthersCheck());
        body.Children().Append(BuildListenCheck());

        m_listenStatus = parts::Hint(L"");
        m_listenStatus.Visibility(xaml::Visibility::Collapsed);
        body.Children().Append(m_listenStatus);

        body.Children().Append(parts::Hint(resources::GetString(L"ResponseCurveGraphHint")));

        return parts::Card(body);
    }

    controls::Button ResponseCurveEditor::BuildStartFromButton()
    {
        auto button = PlainButton(resources::GetString(L"ResponseCurveStartFrom"));
        button.HorizontalAlignment(xaml::HorizontalAlignment::Left);

        auto weak = weak_from_this();
        auto const weakButton = winrt::make_weak(button);

        controls::Flyout flyout{};

        auto content = Column(8);
        content.Margin(xaml::ThicknessHelper::FromUniformLength(4));

        content.Children().Append(parts::Hint(resources::GetString(L"ResponseCurveStartFromHint")));

        auto const addGroup = [&](wchar_t const* headingKey, std::initializer_list<midiapp::CurvePreset> presets)
            {
                content.Children().Append(parts::Heading(resources::GetString(headingKey)));

                controls::VariableSizedWrapGrid grid{};
                grid.Orientation(controls::Orientation::Horizontal);
                grid.MaximumRowsOrColumns(TilesPerRow);
                grid.ItemWidth(TileWidth);

                for (auto const preset : presets)
                {
                    auto tile = controls::Button{};
                    tile.Width(TileWidth - 4);
                    tile.Padding(xaml::ThicknessHelper::FromLengths(4, 6, 4, 6));
                    tile.HorizontalContentAlignment(xaml::HorizontalAlignment::Center);

                    auto stack = Column(4);
                    stack.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                    auto const thumbnail = midiapp::MakeCurveThumbnail(
                        midiapp::CurvePresetPoints(preset),
                        TileThumbnailSize,
                        ThemeBrush(L"AccentFillColorDefaultBrush"),
                        ThemeBrush(L"TextFillColorTertiaryBrush"),
                        ThemeBrush(L"SolidBackgroundFillColorTertiaryBrush"),
                        ThemeBrush(L"CardStrokeColorDefaultBrush"));
                    thumbnail.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    stack.Children().Append(thumbnail);

                    auto name = Words(DescribeCurvePreset(preset), 12);
                    name.TextAlignment(xaml::TextAlignment::Center);
                    stack.Children().Append(name);

                    auto note = Words(DescribeCurvePresetNote(preset), 10, L"TextFillColorTertiaryBrush");
                    note.TextAlignment(xaml::TextAlignment::Center);
                    stack.Children().Append(note);

                    tile.Content(stack);

                    xaml::Automation::AutomationProperties::SetName(tile, resources::FormatString(
                        L"ResponseCurveListDetailFormat", DescribeCurvePreset(preset), DescribeCurvePresetNote(preset)));

                    tile.Click([weak, weakButton, preset](auto&&, auto&&)
                        {
                            if (auto const start = weakButton.get())
                            {
                                if (auto const attached = start.Flyout())
                                {
                                    attached.Hide();
                                }
                            }

                            if (auto const self = weak.lock(); self && !self->m_stopped)
                            {
                                self->ApplyPreset(preset);
                            }
                        });

                    grid.Children().Append(tile);
                }

                content.Children().Append(grid);
            };

        addGroup(L"ResponseCurveStartFromShapes",
            { midiapp::CurvePreset::Straight, midiapp::CurvePreset::HeavierTouch, midiapp::CurvePreset::LighterTouch,
              midiapp::CurvePreset::SCurve, midiapp::CurvePreset::Invert });

        addGroup(L"ResponseCurveStartFromLimits",
            { midiapp::CurvePreset::NarrowRange, midiapp::CurvePreset::WiderRange, midiapp::CurvePreset::Fixed,
              midiapp::CurvePreset::TrimTheEnds, midiapp::CurvePreset::SwitchAtHalfway });

        flyout.Content(content);

        // Based on WinUI's own presenter style, so the corners, border, padding and fill stay. Not
        // scrolled sideways: in a window too narrow for a row, the tiles wrap instead.
        xaml::Style presenterStyle{ winrt::Windows::UI::Xaml::Interop::TypeName{
            winrt::hstring{ L"Microsoft.UI.Xaml.Controls.FlyoutPresenter" }, winrt::Windows::UI::Xaml::Interop::TypeKind::Metadata } };

        if (auto const basis = xaml::Application::Current().Resources().TryLookup(winrt::box_value(L"DefaultFlyoutPresenterStyle")))
        {
            presenterStyle.BasedOn(basis.as<xaml::Style>());
        }

        presenterStyle.Setters().Append(xaml::Setter{ xaml::FrameworkElement::MaxWidthProperty(), winrt::box_value(StartFromFlyoutMaxWidth) });
        presenterStyle.Setters().Append(xaml::Setter{
            controls::ScrollViewer::HorizontalScrollModeProperty(), winrt::box_value(controls::ScrollMode::Disabled) });
        presenterStyle.Setters().Append(xaml::Setter{
            controls::ScrollViewer::HorizontalScrollBarVisibilityProperty(), winrt::box_value(controls::ScrollBarVisibility::Disabled) });
        flyout.FlyoutPresenterStyle(presenterStyle);

        button.Flyout(flyout);

        return button;
    }

    // ------------------------------------------------------------------ the curves

    xaml::UIElement ResponseCurveEditor::BuildCurvesCard()
    {
        auto body = Column(8);

        body.Children().Append(parts::Heading(resources::GetString(L"ResponseCurveCurvesHeading")));
        body.Children().Append(parts::HeadingHint(resources::GetString(L"ResponseCurveCurvesHint")));

        m_curveList = Column(6);
        body.Children().Append(m_curveList);

        auto weak = weak_from_this();

        // The name is kept when the box is left or Enter is pressed, not on every letter, so the
        // list doesn't change under the person's hands.
        m_nameBox = controls::TextBox{};
        m_nameBox.Header(winrt::box_value(resources::GetString(L"ResponseCurveName")));
        m_nameBox.MaxLength(static_cast<int32_t>(MaximumCurveNameLength));

        {
            auto const commit = [weak]()
                {
                    auto const self = weak.lock();

                    if (!self || self->m_stopped || self->m_updating)
                    {
                        return;
                    }

                    auto const name = std::wstring{ self->m_nameBox.Text() };

                    if (name != self->CurrentEntry().Name)
                    {
                        self->CurrentEntry().Name = name;
                        self->Commit(true);
                    }
                };

            m_nameBox.LostFocus([commit](auto&&, auto&&) { commit(); });

            m_nameBox.KeyDown([commit](auto&&, input::KeyRoutedEventArgs const& args)
                {
                    if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                    {
                        args.Handled(true);
                        commit();
                    }
                });
        }

        body.Children().Append(m_nameBox);

        // Two rows of two, so no button is cut off when the dialog is narrow.
        controls::Grid buttons{};
        buttons.ColumnSpacing(8);
        buttons.RowSpacing(8);

        for (int i = 0; i < 2; i++)
        {
            controls::ColumnDefinition column{};
            column.Width(Star());
            buttons.ColumnDefinitions().Append(column);

            controls::RowDefinition row{};
            row.Height(xaml::GridLengthHelper::Auto());
            buttons.RowDefinitions().Append(row);
        }

        m_addCurveButton = PlainButton(resources::GetString(L"ResponseCurveAddCurve"));
        m_removeCurveButton = PlainButton(resources::GetString(L"ResponseCurveRemoveCurve"));
        m_moveUpButton = PlainButton(resources::GetString(L"ResponseCurveMoveUp"));
        m_moveDownButton = PlainButton(resources::GetString(L"ResponseCurveMoveDown"));

        m_addCurveButton.Click([weak](auto&&, auto&&) { if (auto const self = weak.lock()) { self->AddCurve(); } });
        m_removeCurveButton.Click([weak](auto&&, auto&&) { if (auto const self = weak.lock()) { self->RemoveCurve(); } });
        m_moveUpButton.Click([weak](auto&&, auto&&) { if (auto const self = weak.lock()) { self->MoveCurve(-1); } });
        m_moveDownButton.Click([weak](auto&&, auto&&) { if (auto const self = weak.lock()) { self->MoveCurve(1); } });

        auto const place = [&buttons](controls::Button const& button, int column, int row)
            {
                button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                controls::Grid::SetColumn(button, column);
                controls::Grid::SetRow(button, row);
                buttons.Children().Append(button);
            };

        place(m_addCurveButton, 0, 0);
        place(m_removeCurveButton, 1, 0);
        place(m_moveUpButton, 0, 1);
        place(m_moveDownButton, 1, 1);

        body.Children().Append(buttons);

        return parts::Card(body);
    }

    void ResponseCurveEditor::RebuildCurveList()
    {
        if (m_curveList == nullptr)
        {
            return;
        }

        m_curveList.Children().Clear();
        m_curveItems.clear();

        auto weak = weak_from_this();

        for (size_t i = 0; i < m_settings.Curves.size(); i++)
        {
            auto const& entry = m_settings.Curves[i];

            controls::Button item{};
            item.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            item.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
            item.Padding(xaml::ThicknessHelper::FromLengths(8, 6, 8, 6));

            controls::Grid layout{};
            layout.ColumnSpacing(10);

            controls::ColumnDefinition thumbnailColumn{};
            thumbnailColumn.Width(xaml::GridLengthHelper::Auto());
            layout.ColumnDefinitions().Append(thumbnailColumn);

            controls::ColumnDefinition textColumn{};
            textColumn.Width(Star());
            layout.ColumnDefinitions().Append(textColumn);

            auto const thumbnail = midiapp::MakeCurveThumbnail(
                entry.Points,
                ThumbnailSize,
                ThemeBrush(L"AccentFillColorDefaultBrush"),
                ThemeBrush(L"TextFillColorTertiaryBrush"),
                ThemeBrush(L"SolidBackgroundFillColorTertiaryBrush"),
                ThemeBrush(L"CardStrokeColorDefaultBrush"));
            thumbnail.VerticalAlignment(xaml::VerticalAlignment::Center);
            layout.Children().Append(thumbnail);

            auto text = Column(2);
            controls::Grid::SetColumn(text, 1);

            auto const title = resources::FormatString(L"ResponseCurveListTitleFormat",
                static_cast<int>(i) + 1, DescribeCurveName(entry, i));

            auto const detail = resources::FormatString(L"ResponseCurveListDetailFormat",
                DescribeCurveScope(m_settings.Reshape, entry.Applies),
                resources::FormatCount(L"ResponseCurvePointsOne", L"ResponseCurvePointsMany", static_cast<uint32_t>(entry.Points.size())));

            text.Children().Append(Words(title, 13, L"TextFillColorPrimaryBrush", true));
            text.Children().Append(Words(detail, 11, L"TextFillColorSecondaryBrush"));

            if (IsHidden(i))
            {
                text.Children().Append(Words(resources::GetString(L"ResponseCurveHidden"), 11, L"SystemFillColorCautionBrush"));
            }

            layout.Children().Append(text);
            item.Content(layout);

            xaml::Automation::AutomationProperties::SetName(item, title + L". " + detail);

            item.Click([weak, i](auto&&, auto&&)
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped)
                    {
                        self->SelectCurve(i);
                    }
                });

            m_curveList.Children().Append(item);
            m_curveItems.push_back(item);
        }

        RefreshCurveListSelection();
    }

    void ResponseCurveEditor::RefreshCurveListSelection()
    {
        for (size_t i = 0; i < m_curveItems.size(); i++)
        {
            auto const selected = i == m_curve;

            m_curveItems[i].Background(ThemeBrush(selected ? L"CardBackgroundFillColorDefaultBrush" : L"CardBackgroundFillColorSecondaryBrush"));
            m_curveItems[i].BorderBrush(ThemeBrush(selected ? L"AccentFillColorDefaultBrush" : L"CardStrokeColorDefaultBrush"));
            m_curveItems[i].BorderThickness(xaml::ThicknessHelper::FromUniformLength(selected ? 2.0 : 1.0));
        }

        if (m_curvePicker != nullptr && m_curvePicker.SelectedIndex() != static_cast<int32_t>(m_curve))
        {
            m_curvePicker.SelectedIndex(static_cast<int32_t>(m_curve));
        }
    }

    // The inspector has no list, only a box that says which curve the graph shows.
    void ResponseCurveEditor::RebuildCurvePicker()
    {
        if (m_curvePicker == nullptr)
        {
            return;
        }

        std::wstring signature{};

        for (size_t i = 0; i < m_settings.Curves.size(); i++)
        {
            signature += std::wstring{ DescribeCurveName(m_settings.Curves[i], i) } + L"\n";
        }

        if (signature != m_pickerSignature)
        {
            m_pickerSignature = signature;

            m_curvePicker.Items().Clear();

            for (size_t i = 0; i < m_settings.Curves.size(); i++)
            {
                ::midiapp::AppendChoice(m_curvePicker.Items(), std::wstring{ resources::FormatString(L"ResponseCurveListTitleFormat",
                    static_cast<int>(i) + 1, DescribeCurveName(m_settings.Curves[i], i)) });
            }
        }

        m_curvePicker.SelectedIndex(static_cast<int32_t>(m_curve));
    }

    // ------------------------------------------------------------------ which notes or controllers

    xaml::UIElement ResponseCurveEditor::BuildScopeCard()
    {
        auto weak = weak_from_this();

        auto body = Column(8);

        body.Children().Append(parts::Heading(resources::GetString(L"ResponseCurveScopeHeading")));

        m_scopeKind = controls::RadioButtons{};

        m_scopeKind.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
            {
                auto const self = weak.lock();
                auto const list = sender.try_as<controls::RadioButtons>();

                if (!self || !list || self->m_stopped || self->m_updating || list.SelectedIndex() < 0)
                {
                    return;
                }

                auto const index = list.SelectedIndex();
                auto const velocity = self->m_settings.Reshape == CurveReshape::Velocity;
                auto const& scope = self->CurrentEntry().Applies;

                // Last in the list is always "only some", which shows the choices under it.
                auto const pick = velocity ? 3 : 1;

                if (index == pick)
                {
                    if (scope.Mode != CurveScopeMode::Range && scope.Mode != CurveScopeMode::One && scope.Mode != CurveScopeMode::List)
                    {
                        self->SetScopeMode(self->m_pickMode);
                    }

                    return;
                }

                if (index == 0)
                {
                    self->SetScopeMode(CurveScopeMode::All);
                }
                else if (velocity)
                {
                    self->SetScopeMode(index == 1 ? CurveScopeMode::WhiteKeys : CurveScopeMode::BlackKeys);
                }
            });

        body.Children().Append(m_scopeKind);

        m_scopePickPanel = Column(8);
        m_scopePickPanel.Margin(xaml::ThicknessHelper::FromLengths(28, 0, 0, 0));

        m_scopePick = controls::RadioButtons{};
        m_scopePick.MaxColumns(3);

        m_scopePick.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
            {
                auto const self = weak.lock();
                auto const list = sender.try_as<controls::RadioButtons>();

                if (!self || !list || self->m_stopped || self->m_updating || list.SelectedIndex() < 0)
                {
                    return;
                }

                switch (list.SelectedIndex())
                {
                case 0: self->SetScopeMode(CurveScopeMode::Range); break;
                case 1: self->SetScopeMode(CurveScopeMode::One); break;
                default: self->SetScopeMode(CurveScopeMode::List); break;
                }
            });

        m_scopePickPanel.Children().Append(m_scopePick);

        // A range: from and to.
        {
            m_scopeRangePanel = Row(12);

            m_scopeLow = parts::NumberBox(resources::GetString(L"ResponseCurveScopeFrom"), 0, 127, 0, 12);
            m_scopeHigh = parts::NumberBox(resources::GetString(L"ResponseCurveScopeTo"), 0, 127, 127, 12);

            m_scopeLow.MinWidth(120);
            m_scopeHigh.MinWidth(120);

            m_scopeLow.ValueChanged([weak](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped && !self->m_updating && !std::isnan(args.NewValue()))
                    {
                        self->SetScopeNumbers(static_cast<uint8_t>(std::lround(args.NewValue())), std::nullopt, std::nullopt);
                    }
                });

            m_scopeHigh.ValueChanged([weak](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped && !self->m_updating && !std::isnan(args.NewValue()))
                    {
                        self->SetScopeNumbers(std::nullopt, static_cast<uint8_t>(std::lround(args.NewValue())), std::nullopt);
                    }
                });

            m_scopeRangePanel.Children().Append(m_scopeLow);
            m_scopeRangePanel.Children().Append(m_scopeHigh);
            m_scopePickPanel.Children().Append(m_scopeRangePanel);
        }

        // One note or controller.
        {
            m_scopeOnePanel = Column(0);

            m_scopeOne = parts::NumberBox(L"", 0, 127, 60, 12);
            m_scopeOne.MinWidth(140);
            m_scopeOne.HorizontalAlignment(xaml::HorizontalAlignment::Left);

            m_scopeOne.ValueChanged([weak](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped && !self->m_updating && !std::isnan(args.NewValue()))
                    {
                        self->SetScopeNumbers(std::nullopt, std::nullopt, static_cast<uint8_t>(std::lround(args.NewValue())));
                    }
                });

            m_scopeOnePanel.Children().Append(m_scopeOne);
            m_scopePickPanel.Children().Append(m_scopeOnePanel);
        }

        // A list, such as 36, 38, 42-46.
        {
            m_scopeListPanel = Column(4);

            m_scopeListBox = controls::TextBox{};
            m_scopeListBox.Header(winrt::box_value(resources::GetString(L"ResponseCurveScopeListHeader")));
            m_scopeListBox.PlaceholderText(resources::GetString(L"ResponseCurveScopeListPlaceholder"));

            auto const commit = [weak]()
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped && !self->m_updating)
                    {
                        self->SetScopeList(std::wstring{ self->m_scopeListBox.Text() });
                    }
                };

            m_scopeListBox.LostFocus([commit](auto&&, auto&&) { commit(); });

            m_scopeListBox.KeyDown([commit](auto&&, input::KeyRoutedEventArgs const& args)
                {
                    if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                    {
                        args.Handled(true);
                        commit();
                    }
                });

            m_scopeListPanel.Children().Append(m_scopeListBox);
            m_scopeListPanel.Children().Append(parts::Hint(resources::GetString(L"ResponseCurveScopeListHint")));
            m_scopePickPanel.Children().Append(m_scopeListPanel);
        }

        // Learn fills in the notes or controllers from what is played.
        {
            auto learn = Row(10);

            m_learnButton = primitives::ToggleButton{};
            m_learnButton.Content(winrt::box_value(resources::GetString(L"FilterLearn")));

            m_learnButton.Checked([weak](auto&&, auto&&)
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped && !self->m_updating)
                    {
                        self->SetListening(self->m_listen, true);
                    }
                });

            m_learnButton.Unchecked([weak](auto&&, auto&&)
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped && !self->m_updating)
                    {
                        self->SetListening(self->m_listen, false);
                    }
                });

            learn.Children().Append(m_learnButton);

            m_learnHint = parts::Hint(L"");
            m_learnHint.VerticalAlignment(xaml::VerticalAlignment::Center);
            learn.Children().Append(m_learnHint);

            m_scopePickPanel.Children().Append(learn);
        }

        body.Children().Append(m_scopePickPanel);

        m_scopeCaption = Words(L"", 12, L"TextFillColorSecondaryBrush");
        body.Children().Append(m_scopeCaption);

        return parts::Card(body);
    }

    void ResponseCurveEditor::RefreshScope()
    {
        if (m_scopeKind == nullptr)
        {
            return;
        }

        auto const reshape = m_settings.Reshape;

        // Pressure has no number to tell curves apart, so it has no choices.
        m_scopeCard.Visibility(reshape == CurveReshape::Pressure ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

        if (reshape == CurveReshape::Pressure)
        {
            return;
        }

        auto const velocity = reshape == CurveReshape::Velocity;
        auto const& scope = CurrentEntry().Applies;
        auto const picking = scope.Mode == CurveScopeMode::Range || scope.Mode == CurveScopeMode::One || scope.Mode == CurveScopeMode::List;

        if (picking)
        {
            m_pickMode = scope.Mode;
        }

        // The words depend on whether it is notes or controllers, so they are made again when that
        // changes.
        if (!m_scopeLabelsFor.has_value() || *m_scopeLabelsFor != reshape)
        {
            m_scopeLabelsFor = reshape;

            m_scopeKind.Items().Clear();
            ::midiapp::AppendChoice(m_scopeKind.Items(), resources::GetString(velocity ? L"ResponseCurveScopeEveryNote" : L"ResponseCurveScopeEveryController"));

            if (velocity)
            {
                ::midiapp::AppendChoice(m_scopeKind.Items(), resources::GetString(L"ResponseCurveScopeWhiteKeys"));
                ::midiapp::AppendChoice(m_scopeKind.Items(), resources::GetString(L"ResponseCurveScopeBlackKeys"));
            }

            ::midiapp::AppendChoice(m_scopeKind.Items(), resources::GetString(velocity ? L"ResponseCurveScopePickNotes" : L"ResponseCurveScopePickControllers"));

            m_scopePick.Items().Clear();
            ::midiapp::AppendChoice(m_scopePick.Items(), resources::GetString(L"ResponseCurveScopeRange"));
            ::midiapp::AppendChoice(m_scopePick.Items(), resources::GetString(velocity ? L"ResponseCurveScopeOneNote" : L"ResponseCurveScopeOneController"));
            ::midiapp::AppendChoice(m_scopePick.Items(), resources::GetString(L"ResponseCurveScopeList"));

            m_scopeOne.Header(winrt::box_value(resources::GetString(velocity ? L"ResponseCurveScopeNote" : L"ResponseCurveScopeController")));

            m_learnHint.Text(resources::GetString(velocity ? L"FilterLearnNotesHint" : L"FilterLearnControllersHint"));
        }

        int32_t kind{ 0 };

        if (picking)
        {
            kind = velocity ? 3 : 1;
        }
        else if (velocity && scope.Mode == CurveScopeMode::WhiteKeys)
        {
            kind = 1;
        }
        else if (velocity && scope.Mode == CurveScopeMode::BlackKeys)
        {
            kind = 2;
        }

        m_scopeKind.SelectedIndex(kind);

        m_scopePickPanel.Visibility(picking ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        if (picking)
        {
            m_scopePick.SelectedIndex(scope.Mode == CurveScopeMode::Range ? 0 : scope.Mode == CurveScopeMode::One ? 1 : 2);

            m_scopeRangePanel.Visibility(scope.Mode == CurveScopeMode::Range ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            m_scopeOnePanel.Visibility(scope.Mode == CurveScopeMode::One ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            m_scopeListPanel.Visibility(scope.Mode == CurveScopeMode::List ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            m_scopeLow.Header(winrt::box_value(resources::GetString(L"ResponseCurveScopeFrom")));

            SetBoxValue(m_scopeLow, scope.Lowest);
            SetBoxValue(m_scopeHigh, scope.Highest);
            SetBoxValue(m_scopeOne, scope.One);

            auto const list = FormatNumberList(scope.List);

            // Not while it is being typed in.
            if (std::wstring{ m_scopeListBox.Text() } != list &&
                m_scopeListBox.FocusState() == xaml::FocusState::Unfocused)
            {
                m_scopeListBox.Text(winrt::hstring{ list });
            }

            m_learnButton.IsChecked(m_learn);
        }

        m_scopeCaption.Text(DescribeCurveScope(reshape, scope));
    }

    // ------------------------------------------------------------------ the selected point

    xaml::UIElement ResponseCurveEditor::BuildPointCard()
    {
        auto weak = weak_from_this();

        auto body = Column(8);

        // The heading, and which point of how many.
        {
            controls::Grid header{};
            header.ColumnSpacing(12);

            controls::ColumnDefinition titleColumn{};
            titleColumn.Width(Star());
            header.ColumnDefinitions().Append(titleColumn);

            controls::ColumnDefinition placeColumn{};
            placeColumn.Width(xaml::GridLengthHelper::Auto());
            header.ColumnDefinitions().Append(placeColumn);

            header.Children().Append(parts::Heading(resources::GetString(L"ResponseCurvePointHeading")));

            m_pointPlace = Words(L"", 12, L"TextFillColorSecondaryBrush");
            controls::Grid::SetColumn(m_pointPlace, 1);
            header.Children().Append(m_pointPlace);

            body.Children().Append(header);
        }

        // In and out, in the unit the setting shows.
        {
            controls::Grid pair{};
            pair.ColumnSpacing(12);

            for (int i = 0; i < 2; i++)
            {
                controls::ColumnDefinition column{};
                column.Width(Star());
                pair.ColumnDefinitions().Append(column);
            }

            m_pointIn = ValueBox(resources::GetString(L"ResponseCurvePointIn"));
            m_pointOut = ValueBox(resources::GetString(L"ResponseCurvePointOut"));
            controls::Grid::SetColumn(m_pointOut, 1);

            auto const apply = [weak]()
                {
                    auto const self = weak.lock();

                    if (!self || self->m_stopped || self->m_updating ||
                        std::isnan(self->m_pointIn.Value()) || std::isnan(self->m_pointOut.Value()))
                    {
                        return;
                    }

                    self->SetPointValues(CurveFractionFromBox(self->m_pointIn.Value()), CurveFractionFromBox(self->m_pointOut.Value()));
                };

            m_pointIn.ValueChanged([apply](auto&&, auto&&) { apply(); });
            m_pointOut.ValueChanged([apply](auto&&, auto&&) { apply(); });

            pair.Children().Append(m_pointIn);
            pair.Children().Append(m_pointOut);

            body.Children().Append(pair);
        }

        // Corner, smooth or handles.
        {
            m_pointKind = controls::RadioButtons{};
            m_pointKind.Header(winrt::box_value(resources::GetString(L"ResponseCurvePointKind")));
            m_pointKind.MaxColumns(3);

            ::midiapp::AppendChoice(m_pointKind.Items(), resources::GetString(L"ResponseCurveMenuCorner"));
            ::midiapp::AppendChoice(m_pointKind.Items(), resources::GetString(L"ResponseCurveMenuSmooth"));
            ::midiapp::AppendChoice(m_pointKind.Items(), resources::GetString(L"ResponseCurveMenuHandles"));

            m_pointKind.SelectionChanged([weak](foundation::IInspectable const& sender, auto&&)
                {
                    auto const self = weak.lock();
                    auto const list = sender.try_as<controls::RadioButtons>();

                    if (self && list && !self->m_stopped && !self->m_updating && list.SelectedIndex() >= 0)
                    {
                        self->SetPointLine(static_cast<midiapp::CurveLine>(list.SelectedIndex()));
                    }
                });

            body.Children().Append(m_pointKind);
            body.Children().Append(parts::Hint(resources::GetString(L"ResponseCurvePointKindHint")));
        }

        m_pointEndsHint = parts::Hint(resources::GetString(L"ResponseCurvePointEndsHint"));
        body.Children().Append(m_pointEndsHint);

        // The two handles, as the same numbers the graph shows: where the handle is, not how far it is.
        {
            m_handlePanel = Column(8);

            auto const addHandle = [&](wchar_t const* titleKey, size_t first, midiapp::CurveHandleSide side)
                {
                    m_handlePanel.Children().Append(parts::Heading(resources::GetString(titleKey)));

                    controls::Grid pair{};
                    pair.ColumnSpacing(12);

                    for (int i = 0; i < 2; i++)
                    {
                        controls::ColumnDefinition column{};
                        column.Width(Star());
                        pair.ColumnDefinitions().Append(column);
                    }

                    m_handleBoxes[first] = ValueBox(resources::GetString(L"ResponseCurvePointIn"));
                    m_handleBoxes[first + 1] = ValueBox(resources::GetString(L"ResponseCurvePointOut"));
                    controls::Grid::SetColumn(m_handleBoxes[first + 1], 1);

                    auto const apply = [weak, first, side]()
                        {
                            auto const self = weak.lock();

                            if (!self || self->m_stopped || self->m_updating ||
                                std::isnan(self->m_handleBoxes[first].Value()) || std::isnan(self->m_handleBoxes[first + 1].Value()))
                            {
                                return;
                            }

                            self->SetHandle(side,
                                CurveFractionFromBox(self->m_handleBoxes[first].Value()),
                                CurveFractionFromBox(self->m_handleBoxes[first + 1].Value()));
                        };

                    m_handleBoxes[first].ValueChanged([apply](auto&&, auto&&) { apply(); });
                    m_handleBoxes[first + 1].ValueChanged([apply](auto&&, auto&&) { apply(); });

                    pair.Children().Append(m_handleBoxes[first]);
                    pair.Children().Append(m_handleBoxes[first + 1]);

                    m_handlePanel.Children().Append(pair);
                };

            addHandle(L"ResponseCurveHandleLeft", 0, midiapp::CurveHandleSide::Left);
            addHandle(L"ResponseCurveHandleRight", 2, midiapp::CurveHandleSide::Right);

            body.Children().Append(m_handlePanel);
        }

        auto buttons = Row(8);

        m_addPointButton = PlainButton(resources::GetString(L"ResponseCurvePointAdd"));
        m_removePointButton = PlainButton(resources::GetString(L"ResponseCurvePointRemove"));

        m_addPointButton.Click([weak](auto&&, auto&&) { if (auto const self = weak.lock()) { self->AddPointAfterSelected(); } });
        m_removePointButton.Click([weak](auto&&, auto&&) { if (auto const self = weak.lock()) { self->RemoveSelectedPoint(); } });

        buttons.Children().Append(m_addPointButton);
        buttons.Children().Append(m_removePointButton);
        body.Children().Append(buttons);

        return parts::Card(body);
    }

    void ResponseCurveEditor::RefreshPoint()
    {
        if (m_pointIn == nullptr)
        {
            return;
        }

        auto const& points = CurrentEntry().Points;
        auto const index = SelectedPoint();
        auto const& point = points[index];
        auto const last = points.size() - 1;
        auto const isEnd = index == 0 || index == last;

        m_pointPlace.Text(resources::FormatString(L"ResponseCurvePointPlaceFormat",
            static_cast<int>(index) + 1, static_cast<int>(points.size())));

        // The setting can change while the editor is open, so the boxes are set up again each time.
        ConfigureValueBox(m_pointIn);
        ConfigureValueBox(m_pointOut);

        SetBoxValue(m_pointIn, CurveBoxFromFraction(point.In));
        SetBoxValue(m_pointOut, CurveBoxFromFraction(point.Out));

        // The first and last points stay on the edges, so they only move up and down.
        m_pointIn.IsEnabled(!isEnd);
        m_pointEndsHint.Visibility(isEnd ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        m_pointKind.SelectedIndex(static_cast<int32_t>(point.Line));
        m_handlePanel.Visibility(point.Line == midiapp::CurveLine::Handles ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        if (point.Line == midiapp::CurveLine::Handles)
        {
            for (auto const& box : m_handleBoxes)
            {
                ConfigureValueBox(box);
            }

            SetBoxValue(m_handleBoxes[0], CurveBoxFromFraction(point.In + point.LeftIn));
            SetBoxValue(m_handleBoxes[1], CurveBoxFromFraction(point.Out + point.LeftOut));
            SetBoxValue(m_handleBoxes[2], CurveBoxFromFraction(point.In + point.RightIn));
            SetBoxValue(m_handleBoxes[3], CurveBoxFromFraction(point.Out + point.RightOut));

            // The first point has nothing to its left and the last has nothing to its right.
            m_handleBoxes[0].IsEnabled(index != 0);
            m_handleBoxes[1].IsEnabled(index != 0);
            m_handleBoxes[2].IsEnabled(index != last);
            m_handleBoxes[3].IsEnabled(index != last);
        }

        m_addPointButton.IsEnabled(index != last && points.size() < midiapp::MaximumCurvePoints);
        m_removePointButton.IsEnabled(!isEnd && points.size() > midiapp::MinimumCurvePoints);
    }

    // ------------------------------------------------------------------ all the points

    xaml::UIElement ResponseCurveEditor::BuildTableCard()
    {
        auto body = Column(6);

        body.Children().Append(parts::Heading(resources::GetString(L"ResponseCurveTableHeading")));

        // The column heads.
        {
            controls::Grid header{};
            header.Padding(xaml::ThicknessHelper::FromLengths(8, 0, 8, 0));

            controls::ColumnDefinition number{};
            number.Width(xaml::GridLengthHelper::FromPixels(36));
            header.ColumnDefinitions().Append(number);

            for (int i = 0; i < 3; i++)
            {
                controls::ColumnDefinition column{};
                column.Width(Star());
                header.ColumnDefinitions().Append(column);
            }

            wchar_t const* const keys[] = { L"ResponseCurveTableNumber", L"ResponseCurvePointIn", L"ResponseCurvePointOut", L"ResponseCurvePointKind" };

            for (int i = 0; i < 4; i++)
            {
                auto cell = Words(resources::GetString(keys[i]), 11, L"TextFillColorTertiaryBrush");
                controls::Grid::SetColumn(cell, i);
                header.Children().Append(cell);
            }

            body.Children().Append(header);
        }

        m_tableHost = Column(0);

        controls::ScrollViewer scroll{};
        scroll.MaxHeight(220);
        scroll.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        scroll.Content(m_tableHost);

        body.Children().Append(scroll);

        return parts::Card(body);
    }

    void ResponseCurveEditor::RebuildTable()
    {
        if (m_tableHost == nullptr)
        {
            return;
        }

        m_tableHost.Children().Clear();
        m_rows.clear();

        auto weak = weak_from_this();

        for (size_t i = 0; i < CurrentEntry().Points.size(); i++)
        {
            TableRow row{};

            controls::Grid grid{};

            controls::ColumnDefinition number{};
            number.Width(xaml::GridLengthHelper::FromPixels(36));
            grid.ColumnDefinitions().Append(number);

            for (int c = 0; c < 3; c++)
            {
                controls::ColumnDefinition column{};
                column.Width(Star());
                grid.ColumnDefinitions().Append(column);
            }

            auto place = Words(winrt::to_hstring(i + 1), 12, L"TextFillColorSecondaryBrush");
            grid.Children().Append(place);

            row.In = Words(L"", 12);
            row.Out = Words(L"", 12);
            row.Kind = Words(L"", 12, L"TextFillColorSecondaryBrush");

            controls::Grid::SetColumn(row.In, 1);
            controls::Grid::SetColumn(row.Out, 2);
            controls::Grid::SetColumn(row.Kind, 3);

            grid.Children().Append(row.In);
            grid.Children().Append(row.Out);
            grid.Children().Append(row.Kind);

            row.Button = controls::Button{};
            row.Button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            row.Button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
            row.Button.Padding(xaml::ThicknessHelper::FromLengths(8, 4, 8, 4));
            row.Button.BorderThickness(xaml::ThicknessHelper::FromUniformLength(0));
            row.Button.Content(grid);

            row.Button.Click([weak, i](auto&&, auto&&)
                {
                    if (auto const self = weak.lock(); self && !self->m_stopped)
                    {
                        self->SelectPoint(i);
                    }
                });

            m_tableHost.Children().Append(row.Button);
            m_rows.push_back(std::move(row));
        }
    }

    void ResponseCurveEditor::RefreshTable()
    {
        if (m_tableHost == nullptr)
        {
            return;
        }

        auto const& points = CurrentEntry().Points;

        if (m_rows.size() != points.size())
        {
            RebuildTable();
        }

        auto const selected = SelectedPoint();

        for (size_t i = 0; i < points.size() && i < m_rows.size(); i++)
        {
            auto const& point = points[i];
            auto& row = m_rows[i];

            row.In.Text(DescribeCurveValue(point.In));
            row.Out.Text(DescribeCurveValue(point.Out));

            row.Kind.Text(resources::GetString(point.Line == midiapp::CurveLine::Smooth
                ? L"ResponseCurveMenuSmooth"
                : point.Line == midiapp::CurveLine::Handles ? L"ResponseCurveMenuHandles" : L"ResponseCurveMenuCorner"));

            row.Button.Background(ThemeBrush(i == selected ? L"ControlAltFillColorSecondaryBrush" : L"CardBackgroundFillColorSecondaryBrush"));

            xaml::Automation::AutomationProperties::SetName(row.Button,
                DescribeCurvePoint(i, points.size(), point.In, point.Out));
        }
    }

    // ------------------------------------------------------------------ what it does

    xaml::UIElement ResponseCurveEditor::BuildSentenceCard()
    {
        auto body = Column(6);

        body.Children().Append(parts::Heading(resources::GetString(L"ResponseCurveWhatItDoes")));

        m_sentenceText = Words(L"", 13);
        m_sentenceText.IsTextSelectionEnabled(true);
        body.Children().Append(m_sentenceText);

        return parts::Card(body);
    }

    // ------------------------------------------------------------------ the parts that follow the state

    void ResponseCurveEditor::RefreshGraph()
    {
        if (m_graph == nullptr)
        {
            return;
        }

        m_graph->SetSnapToSevenBitSteps(m_snap);

        // The labels follow the High-resolution values setting, which can change while this is open.
        std::wstring axis{};

        for (size_t place = 0; place < 5; place++)
        {
            axis += std::wstring{ DescribeCurveAxisLabel(place) } + L"|";
        }

        if (axis != m_axisSignature)
        {
            m_axisSignature = axis;
            m_graph->SetText(GraphText());
        }

        m_graph->SetPoints(CurrentEntry().Points);

        std::vector<midiapp::CurveGraphOther> others{};

        if (m_showOthers)
        {
            for (size_t i = 0; i < m_settings.Curves.size(); i++)
            {
                if (i != m_curve)
                {
                    others.push_back({ m_settings.Curves[i].Points, OtherColors[i % std::size(OtherColors)] });
                }
            }
        }

        m_graph->SetOthers(std::move(others));
    }

    void ResponseCurveEditor::RefreshText()
    {
        auto const reshape = m_settings.Reshape;
        auto const& entry = CurrentEntry();

        // Which kind is chosen. A change from outside, such as a curve that was cut down, shows here.
        if (m_reshapeChoices != nullptr && m_reshapeChoices.SelectedIndex() != static_cast<int32_t>(reshape))
        {
            m_reshapeChoices.SelectedIndex(static_cast<int32_t>(reshape));
        }

        if (m_reshapeBox != nullptr && m_reshapeBox.SelectedIndex() != static_cast<int32_t>(reshape))
        {
            m_reshapeBox.SelectedIndex(static_cast<int32_t>(reshape));
        }

        if (m_reshapeHint != nullptr)
        {
            m_reshapeHint.Text(resources::GetString(reshape == CurveReshape::ControlChange
                ? L"ResponseCurveReshapeControllerHint"
                : reshape == CurveReshape::Pressure ? L"ResponseCurveReshapePressureHint" : L"ResponseCurveReshapeVelocityHint"));
        }

        if (m_valuesText != nullptr)
        {
            m_valuesText.Text(DescribeCurveValuesSetting());
        }

        if (m_graphHeading != nullptr)
        {
            m_graphHeading.Text(DescribeCurveName(entry, m_curve));
        }

        auto sentence = DescribeCurveSentence(reshape, entry);

        if (m_settings.Curves.size() > 1)
        {
            sentence = resources::FormatString(L"ResponseCurveSentenceNamedFormat", DescribeCurveName(entry, m_curve), sentence);
        }

        if (m_sentenceText != nullptr)
        {
            m_sentenceText.Text(sentence);
        }

        if (m_graph != nullptr)
        {
            m_graph->SetDescription(sentence);
        }

        // The curves card and the picker.
        auto const pressure = reshape == CurveReshape::Pressure;

        if (m_curvesCard != nullptr)
        {
            m_curvesCard.Visibility(pressure ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }

        if (m_curvePickerHost != nullptr)
        {
            m_curvePickerHost.Visibility(m_settings.Curves.size() > 1 ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }

        if (m_nameBox != nullptr)
        {
            if (std::wstring{ m_nameBox.Text() } != entry.Name && m_nameBox.FocusState() == xaml::FocusState::Unfocused)
            {
                m_nameBox.Text(winrt::hstring{ entry.Name });
            }

            m_nameBox.PlaceholderText(resources::FormatString(L"ResponseCurveDefaultNameFormat", static_cast<int>(m_curve) + 1));
        }

        auto const count = m_settings.Curves.size();

        if (m_addCurveButton != nullptr)
        {
            m_addCurveButton.IsEnabled(count < MaximumResponseCurves && !pressure);
            m_removeCurveButton.IsEnabled(count > 1);
            m_moveUpButton.IsEnabled(m_curve > 0);
            m_moveDownButton.IsEnabled(m_curve + 1 < count);
        }
    }
}
