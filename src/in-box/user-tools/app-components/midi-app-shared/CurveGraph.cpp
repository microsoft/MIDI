// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CurveGraph.h"
#include "LiveRegion.h"

#include <algorithm>
#include <cmath>

namespace midiapp
{
    namespace
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = xaml::Controls;
        namespace shapes = xaml::Shapes;
        namespace media = xaml::Media;
        namespace input = xaml::Input;
        namespace foundation = winrt::Windows::Foundation;

        constexpr size_t AxisLabelCount = 5;

        // How close a click has to be to a point or a handle to take it, in pixels.
        constexpr double HitRadius = 10.0;

        // 129 samples draw a curve smoothly at any size this graph is drawn.
        constexpr int32_t SampleCount = 129;

        // A curve that is only shown has a mark on each point when it has this many points or fewer.
        constexpr size_t MaximumMarkedSamples = 33;

        constexpr double OneStep = 1.0 / 127.0;

        winrt::Windows::UI::Color const LiveColor{ 255, 255, 122, 92 };

        void Place(_In_ xaml::UIElement const& element, _In_ double x, _In_ double y)
        {
            controls::Canvas::SetLeft(element, x);
            controls::Canvas::SetTop(element, y);
        }

        media::Brush Solid(_In_ winrt::Windows::UI::Color color)
        {
            return media::SolidColorBrush{ color };
        }

        shapes::Line MakeLine(
            _In_ double x1,
            _In_ double y1,
            _In_ double x2,
            _In_ double y2,
            _In_ media::Brush const& stroke,
            _In_ double thickness,
            _In_ bool dashed)
        {
            shapes::Line line{};

            line.X1(x1);
            line.Y1(y1);
            line.X2(x2);
            line.Y2(y2);
            line.Stroke(stroke);
            line.StrokeThickness(thickness);
            line.IsHitTestVisible(false);

            if (dashed)
            {
                media::DoubleCollection dashes{};
                dashes.Append(2.0);
                dashes.Append(3.0);
                line.StrokeDashArray(dashes);
            }

            return line;
        }

        // A curve as a line of short pieces. The same points give the same line everywhere.
        shapes::Polyline MakePolyline(
            _In_ std::vector<CurvePoint> const& points,
            _In_ double left,
            _In_ double top,
            _In_ double size,
            _In_ media::Brush const& stroke,
            _In_ double thickness)
        {
            auto const compiled = CompileCurve(points, false);

            media::PointCollection collection{};

            for (int32_t i = 0; i < SampleCount; i++)
            {
                auto const input = static_cast<double>(i) / (SampleCount - 1);

                collection.Append(foundation::Point{
                    static_cast<float>(left + input * size),
                    static_cast<float>(top + (1.0 - compiled.Evaluate(input)) * size) });
            }

            shapes::Polyline line{};

            line.Points(collection);
            line.Stroke(stroke);
            line.StrokeThickness(thickness);
            line.StrokeLineJoin(media::PenLineJoin::Round);
            line.IsHitTestVisible(false);

            return line;
        }

        // Corner is a square, smooth a circle, and handles a diamond, so a point's kind never
        // depends on its color.
        xaml::FrameworkElement MakePointShape(
            _In_ CurveLine line,
            _In_ double size,
            _In_ media::Brush const& fill,
            _In_ media::Brush const& stroke)
        {
            if (line == CurveLine::Smooth)
            {
                shapes::Ellipse circle{};

                circle.Width(size);
                circle.Height(size);
                circle.Fill(fill);
                circle.Stroke(stroke);
                circle.StrokeThickness(2.0);
                circle.IsHitTestVisible(false);

                return circle;
            }

            shapes::Rectangle square{};

            auto const side = line == CurveLine::Handles ? size * 0.85 : size;

            square.Width(side);
            square.Height(side);
            square.Fill(fill);
            square.Stroke(stroke);
            square.StrokeThickness(2.0);
            square.IsHitTestVisible(false);

            if (line == CurveLine::Handles)
            {
                media::RotateTransform turn{};
                turn.Angle(45.0);

                square.RenderTransformOrigin(foundation::Point{ 0.5f, 0.5f });
                square.RenderTransform(turn);
            }

            return square;
        }

        // Centered on the point it marks.
        void PlaceCentered(_In_ xaml::FrameworkElement const& element, _In_ double x, _In_ double y)
        {
            Place(element, x - element.Width() / 2, y - element.Height() / 2);
        }

        // Win32 and WinRT use the same numbers for virtual keys.
        bool Down(_In_ winrt::Windows::System::VirtualKey key)
        {
            return (::GetKeyState(static_cast<int>(key)) & 0x8000) != 0;
        }
    }

    _Use_decl_annotations_
    controls::Grid MakeCurveThumbnail(
        std::vector<CurvePoint> const& points,
        double size,
        media::Brush const& stroke,
        media::Brush const& guide,
        media::Brush const& background,
        media::Brush const& border)
    {
        controls::Grid frame{};

        frame.Width(size);
        frame.Height(size);
        frame.IsHitTestVisible(false);

        shapes::Rectangle back{};

        back.Fill(background);
        back.Stroke(border);
        back.StrokeThickness(1.0);
        back.RadiusX(3.0);
        back.RadiusY(3.0);

        frame.Children().Append(back);

        controls::Canvas canvas{};

        canvas.Width(size);
        canvas.Height(size);

        auto const inset = 4.0;
        auto const inner = size - 2 * inset;

        canvas.Children().Append(MakeLine(inset, inset + inner, inset + inner, inset, guide, 1.0, true));
        canvas.Children().Append(MakePolyline(points, inset, inset, inner, stroke, 1.5));

        frame.Children().Append(canvas);

        return frame;
    }

    _Use_decl_annotations_
    std::shared_ptr<CurveGraph> CurveGraph::Create(CurveGraphText text, double plotSize)
    {
        std::shared_ptr<CurveGraph> graph{ new CurveGraph() };

        graph->m_text = std::move(text);
        graph->Build(plotSize);

        return graph;
    }

    winrt::Microsoft::UI::Xaml::UIElement CurveGraph::Element() const
    {
        return m_control;
    }

    _Use_decl_annotations_
    media::Brush CurveGraph::BrushFor(wchar_t const* key) const
    {
        return m_text.Brush ? m_text.Brush(key) : nullptr;
    }

    double CurveGraph::X(double input) const noexcept
    {
        return m_left + input * m_plotSize;
    }

    double CurveGraph::Y(double output) const noexcept
    {
        return m_top + (1.0 - output) * m_plotSize;
    }

    double CurveGraph::InputAt(double x) const noexcept
    {
        return std::clamp((x - m_left) / m_plotSize, 0.0, 1.0);
    }

    double CurveGraph::OutputAt(double y) const noexcept
    {
        return std::clamp(1.0 - (y - m_top) / m_plotSize, 0.0, 1.0);
    }

    _Use_decl_annotations_
    void CurveGraph::Build(double plotSize)
    {
        m_plotSize = plotSize;

        m_root = controls::Canvas{};
        m_root.Width(m_left + m_plotSize + m_right);
        m_root.Height(m_top + m_plotSize + m_bottom);

        // Transparent rather than none, or a press on empty graph never reaches the canvas.
        m_root.Background(Solid(winrt::Windows::UI::Color{ 0, 0, 0, 0 }));
        m_root.ManipulationMode(input::ManipulationModes::None);

        m_staticLayer = controls::Canvas{};
        m_histogramLayer = controls::Canvas{};
        m_curveLayer = controls::Canvas{};
        m_liveLayer = controls::Canvas{};

        m_tipText = controls::TextBlock{};
        m_tipText.FontSize(11);

        m_tip = controls::Border{};
        m_tip.Child(m_tipText);
        m_tip.Padding(xaml::ThicknessHelper::FromLengths(6, 2, 6, 3));
        m_tip.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(4));
        m_tip.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
        m_tip.Visibility(xaml::Visibility::Collapsed);
        m_tip.IsHitTestVisible(false);

        for (auto const& layer : { m_staticLayer, m_histogramLayer, m_curveLayer, m_liveLayer })
        {
            layer.IsHitTestVisible(false);
            m_root.Children().Append(layer);
        }

        m_root.Children().Append(m_tip);

        m_control = controls::ContentControl{};
        m_control.Content(m_root);
        m_control.IsTabStop(true);
        m_control.UseSystemFocusVisuals(true);
        m_control.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        m_control.VerticalAlignment(xaml::VerticalAlignment::Top);

        xaml::Automation::AutomationProperties::SetName(m_control, m_text.GraphName);

        auto const weak = weak_from_this();

        m_root.PointerPressed([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->OnPressed(args);
                }
            });

        m_root.PointerMoved([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->OnMoved(args);
                }
            });

        m_root.PointerReleased([weak](auto&&, input::PointerRoutedEventArgs const&)
            {
                if (auto const self = weak.lock())
                {
                    self->EndDrag(true);
                }
            });

        m_root.PointerCaptureLost([weak](auto&&, input::PointerRoutedEventArgs const&)
            {
                if (auto const self = weak.lock())
                {
                    self->EndDrag(true);
                }
            });

        m_root.DoubleTapped([weak](auto&&, input::DoubleTappedRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->OnDoubleTapped(args);
                }
            });

        m_root.RightTapped([weak](auto&&, input::RightTappedRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->OnRightTapped(args);
                }
            });

        m_control.PreviewKeyDown([weak](auto&&, input::KeyRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->OnKey(args);
                }
            });

        BuildStatic();
        BuildHistogram();
        BuildCurve();
        BuildLive();
    }

    // ------------------------------------------------------------------ drawing

    void CurveGraph::BuildStatic()
    {
        m_staticLayer.Children().Clear();

        auto const size = m_plotSize;
        auto const secondary = BrushFor(L"TextFillColorSecondaryBrush");

        shapes::Rectangle plot{};

        plot.Width(size);
        plot.Height(size);
        plot.Fill(BrushFor(L"SolidBackgroundFillColorTertiaryBrush"));
        plot.Stroke(BrushFor(L"CardStrokeColorDefaultBrush"));
        plot.StrokeThickness(1.0);
        plot.IsHitTestVisible(false);

        Place(plot, m_left, m_top);
        m_staticLayer.Children().Append(plot);

        for (size_t i = 0; i < AxisLabelCount; i++)
        {
            auto const fraction = static_cast<double>(i) / (AxisLabelCount - 1);
            auto const label = m_text.AxisLabel ? m_text.AxisLabel(i) : winrt::hstring{};

            if (i != 0 && i + 1 != AxisLabelCount)
            {
                m_staticLayer.Children().Append(MakeLine(X(fraction), m_top, X(fraction), m_top + size,
                    BrushFor(L"DividerStrokeColorDefaultBrush"), 1.0, false));

                m_staticLayer.Children().Append(MakeLine(m_left, Y(fraction), m_left + size, Y(fraction),
                    BrushFor(L"DividerStrokeColorDefaultBrush"), 1.0, false));
            }

            controls::TextBlock across{};

            across.Text(label);
            across.FontSize(11);
            across.Width(52);
            across.TextAlignment(xaml::TextAlignment::Center);
            across.Foreground(secondary);
            across.IsHitTestVisible(false);

            Place(across, X(fraction) - 26, m_top + size + 5);
            m_staticLayer.Children().Append(across);

            controls::TextBlock up{};

            up.Text(label);
            up.FontSize(11);
            up.Width(m_left - 6);
            up.TextAlignment(xaml::TextAlignment::Right);
            up.Foreground(secondary);
            up.IsHitTestVisible(false);

            Place(up, 0, Y(fraction) - 8);
            m_staticLayer.Children().Append(up);
        }

        m_staticLayer.Children().Append(MakeLine(X(0.0), Y(0.0), X(1.0), Y(1.0),
            BrushFor(L"TextFillColorTertiaryBrush"), 1.0, true));

        controls::TextBlock outCaption{};

        outCaption.Text(m_text.OutCaption);
        outCaption.FontSize(11);
        outCaption.Foreground(secondary);
        outCaption.IsHitTestVisible(false);

        Place(outCaption, m_left + 4, 2);
        m_staticLayer.Children().Append(outCaption);

        controls::TextBlock inCaption{};

        inCaption.Text(m_text.InCaption);
        inCaption.FontSize(11);
        inCaption.Foreground(secondary);
        inCaption.Width(52);
        inCaption.TextAlignment(xaml::TextAlignment::Center);
        inCaption.IsHitTestVisible(false);

        Place(inCaption, X(1.0) - 26, m_top + size + 19);
        m_staticLayer.Children().Append(inCaption);

        m_tip.Background(BrushFor(L"SolidBackgroundFillColorSecondaryBrush"));
        m_tip.BorderBrush(BrushFor(L"AccentFillColorDefaultBrush"));
        m_tipText.Foreground(BrushFor(L"TextFillColorPrimaryBrush"));
    }

    void CurveGraph::BuildHistogram()
    {
        m_histogramLayer.Children().Clear();

        if (!m_hasHistogram)
        {
            return;
        }

        uint32_t tallest{ 0 };

        for (auto const count : m_histogram)
        {
            tallest = (std::max)(tallest, count);
        }

        if (tallest == 0)
        {
            return;
        }

        auto const width = (std::max)(1.0, m_plotSize / CurveSevenBitSteps);
        auto const brush = BrushFor(L"TextFillColorTertiaryBrush");

        for (size_t i = 0; i < CurveSevenBitSteps; i++)
        {
            if (m_histogram[i] == 0)
            {
                continue;
            }

            auto const height = (std::max)(2.0, m_histogram[i] * m_plotSize * 0.5 / tallest);

            shapes::Rectangle bar{};

            bar.Width(width);
            bar.Height(height);
            bar.Fill(brush);
            bar.Opacity(0.4);
            bar.IsHitTestVisible(false);

            auto const x = m_left + (static_cast<double>(i) / 127.0) * (m_plotSize - width);
            Place(bar, x, m_top + m_plotSize - height);

            m_histogramLayer.Children().Append(bar);
        }
    }

    void CurveGraph::BuildCurve()
    {
        m_curveLayer.Children().Clear();

        if (!m_samples.empty())
        {
            BuildSamples();
            return;
        }

        auto const accent = BrushFor(L"AccentFillColorDefaultBrush");
        auto const own = m_color ? Solid(*m_color) : accent;

        for (auto const& other : m_others)
        {
            auto line = MakePolyline(other.Points, m_left, m_top, m_plotSize, Solid(other.Color), 1.5);
            line.Opacity(0.65);

            m_curveLayer.Children().Append(line);
        }

        m_curveLayer.Children().Append(MakePolyline(m_points, m_left, m_top, m_plotSize, own, 2.5));

        if (m_selected >= m_points.size())
        {
            return;
        }

        auto const& selected = m_points[m_selected];
        auto const guide = own;

        // Guides to the edges, so the numbers on the axes can be read for the selected point.
        {
            auto vertical = MakeLine(X(selected.In), Y(selected.Out), X(selected.In), m_top + m_plotSize, guide, 1.0, true);
            auto horizontal = MakeLine(m_left, Y(selected.Out), X(selected.In), Y(selected.Out), guide, 1.0, true);

            vertical.Opacity(0.7);
            horizontal.Opacity(0.7);

            m_curveLayer.Children().Append(vertical);
            m_curveLayer.Children().Append(horizontal);
        }

        if (selected.Line == CurveLine::Handles)
        {
            auto const white = BrushFor(L"TextFillColorPrimaryBrush");

            auto const knob = [&](double in, double out)
                {
                    m_curveLayer.Children().Append(MakeLine(X(selected.In), Y(selected.Out), X(in), Y(out),
                        BrushFor(L"TextFillColorSecondaryBrush"), 1.0, false));

                    auto const diamond = MakePointShape(CurveLine::Handles, 9.0, white, white);
                    PlaceCentered(diamond, X(in), Y(out));

                    m_curveLayer.Children().Append(diamond);
                };

            if (m_selected > 0)
            {
                knob(selected.In + selected.LeftIn, selected.Out + selected.LeftOut);
            }

            if (m_selected + 1 < m_points.size())
            {
                knob(selected.In + selected.RightIn, selected.Out + selected.RightOut);
            }
        }

        auto const hollow = BrushFor(L"SolidBackgroundFillColorSecondaryBrush");

        for (size_t i = 0; i < m_points.size(); i++)
        {
            auto const& point = m_points[i];
            auto const chosen = i == m_selected;

            auto const shape = MakePointShape(point.Line, chosen ? 15.0 : 11.0, chosen ? own : hollow, own);
            PlaceCentered(shape, X(point.In), Y(point.Out));

            m_curveLayer.Children().Append(shape);
        }
    }

    void CurveGraph::BuildSamples()
    {
        auto const own = m_color ? Solid(*m_color) : BrushFor(L"AccentFillColorDefaultBrush");

        // Any number of points, joined by straight lines. The same sizes and look as the edited curve.
        media::PointCollection collection{};

        for (auto const& sample : m_samples)
        {
            collection.Append(foundation::Point{
                static_cast<float>(X(std::clamp(sample.In, 0.0, 1.0))),
                static_cast<float>(Y(std::clamp(sample.Out, 0.0, 1.0))) });
        }

        shapes::Polyline line{};

        line.Points(collection);
        line.Stroke(own);
        line.StrokeThickness(2.5);
        line.StrokeLineJoin(media::PenLineJoin::Round);
        line.IsHitTestVisible(false);

        m_curveLayer.Children().Append(line);

        // On a long curve the marks would run together into a thick line, so only a short one has them.
        if (m_samples.size() > MaximumMarkedSamples)
        {
            return;
        }

        auto const hollow = BrushFor(L"SolidBackgroundFillColorSecondaryBrush");

        for (auto const& sample : m_samples)
        {
            auto const mark = MakePointShape(CurveLine::Corner, 9.0, hollow, own);
            PlaceCentered(mark, X(std::clamp(sample.In, 0.0, 1.0)), Y(std::clamp(sample.Out, 0.0, 1.0)));

            m_curveLayer.Children().Append(mark);
        }
    }

    void CurveGraph::BuildLive()
    {
        m_liveLayer.Children().Clear();

        if (!m_live)
        {
            return;
        }

        auto const live = Solid(LiveColor);
        auto const x = X(m_live->In);
        auto const y = Y(m_live->Out);

        auto across = MakeLine(m_left, y, x, y, live, 1.0, true);
        auto down = MakeLine(x, y, x, m_top + m_plotSize, live, 1.0, true);

        across.Opacity(0.8);
        down.Opacity(0.8);

        m_liveLayer.Children().Append(across);
        m_liveLayer.Children().Append(down);

        shapes::Ellipse dot{};

        dot.Width(11);
        dot.Height(11);
        dot.Fill(live);
        dot.Stroke(BrushFor(L"SolidBackgroundFillColorSecondaryBrush"));
        dot.StrokeThickness(1.5);
        dot.IsHitTestVisible(false);

        PlaceCentered(dot, x, y);
        m_liveLayer.Children().Append(dot);

        if (!m_live->Label.empty())
        {
            controls::TextBlock text{};

            text.Text(m_live->Label);
            text.FontSize(11);
            text.Foreground(BrushFor(L"TextFillColorPrimaryBrush"));

            controls::Border label{};

            label.Child(text);
            label.Padding(xaml::ThicknessHelper::FromLengths(6, 2, 6, 3));
            label.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(4));
            label.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
            label.BorderBrush(live);
            label.Background(BrushFor(L"SolidBackgroundFillColorSecondaryBrush"));
            label.IsHitTestVisible(false);

            // The label's width isn't known before layout, so it is estimated from the text.
            auto const estimate = static_cast<double>(m_live->Label.size()) * 6.2 + 16;

            auto labelX = x + 10;
            auto labelY = y + 8;

            if (labelX + estimate > m_left + m_plotSize)
            {
                labelX = x - estimate - 10;
            }

            if (labelY + 24 > m_top + m_plotSize)
            {
                labelY = y - 32;
            }

            Place(label, (std::max)(m_left, labelX), (std::max)(m_top, labelY));
            m_liveLayer.Children().Append(label);
        }
    }

    _Use_decl_annotations_
    void CurveGraph::ShowTip(double input, double output)
    {
        if (!m_text.PairText)
        {
            return;
        }

        m_tipText.Text(m_text.PairText(input, output));

        auto const estimate = static_cast<double>(m_tipText.Text().size()) * 6.2 + 16;

        auto x = X(input) + 12;
        auto y = Y(output) - 30;

        if (x + estimate > m_left + m_plotSize)
        {
            x = X(input) - estimate - 12;
        }

        if (y < m_top)
        {
            y = Y(output) + 14;
        }

        Place(m_tip, (std::max)(m_left, x), y);
        m_tip.Visibility(xaml::Visibility::Visible);
    }

    void CurveGraph::HideTip()
    {
        m_tip.Visibility(xaml::Visibility::Collapsed);
    }

    // ------------------------------------------------------------------ what the host sets

    _Use_decl_annotations_
    void CurveGraph::SetPoints(std::vector<CurvePoint> points)
    {
        m_points = NormalizeCurve(std::move(points));
        m_selected = (std::min)(m_selected, m_points.size() - 1);

        BuildCurve();
    }

    _Use_decl_annotations_
    void CurveGraph::SetSelected(size_t index)
    {
        m_selected = (std::min)(index, m_points.size() - 1);

        BuildCurve();
    }

    _Use_decl_annotations_
    void CurveGraph::SetCurveColor(std::optional<winrt::Windows::UI::Color> color)
    {
        m_color = color;

        BuildCurve();
    }

    _Use_decl_annotations_
    void CurveGraph::SetOthers(std::vector<CurveGraphOther> others)
    {
        m_others = std::move(others);

        BuildCurve();
    }

    _Use_decl_annotations_
    void CurveGraph::ShowSamples(std::vector<CurveSample> samples)
    {
        m_samples = std::move(samples);

        // A curve that is only shown takes no part in what the person does with the keyboard or mouse.
        bool const editable = m_samples.empty();

        m_control.IsHitTestVisible(editable);
        m_control.IsTabStop(editable);
        m_control.UseSystemFocusVisuals(editable);

        BuildCurve();
    }

    _Use_decl_annotations_
    void CurveGraph::SetDescription(winrt::hstring const& description)
    {
        xaml::Automation::AutomationProperties::SetFullDescription(m_control, description);
    }

    _Use_decl_annotations_
    void CurveGraph::SetText(CurveGraphText text)
    {
        m_text = std::move(text);

        xaml::Automation::AutomationProperties::SetName(m_control, m_text.GraphName);

        BuildStatic();
        BuildCurve();
        BuildLive();
    }

    _Use_decl_annotations_
    void CurveGraph::SetHistogram(std::array<uint32_t, CurveSevenBitSteps> const& counts)
    {
        m_histogram = counts;
        m_hasHistogram = true;

        BuildHistogram();
    }

    void CurveGraph::ClearHistogram()
    {
        m_hasHistogram = false;

        BuildHistogram();
    }

    _Use_decl_annotations_
    void CurveGraph::SetLive(double input, double output, winrt::hstring const& label)
    {
        m_live = Live{ std::clamp(input, 0.0, 1.0), std::clamp(output, 0.0, 1.0), label };

        BuildLive();
    }

    void CurveGraph::ClearLive()
    {
        m_live.reset();

        BuildLive();
    }

    void CurveGraph::Focus() const
    {
        m_control.Focus(xaml::FocusState::Programmatic);
    }

    // ------------------------------------------------------------------ pointing

    _Use_decl_annotations_
    CurveGraph::Hit CurveGraph::HitTest(foundation::Point const& position) const
    {
        auto const closeTo = [&](double in, double out)
            {
                auto const dx = position.X - X(in);
                auto const dy = position.Y - Y(out);

                return dx * dx + dy * dy <= HitRadius * HitRadius;
            };

        Hit hit{};

        // A point first, since a handle can sit on top of its own point.
        for (size_t i = m_points.size(); i-- > 0;)
        {
            if (closeTo(m_points[i].In, m_points[i].Out))
            {
                hit.What = Hit::Kind::Point;
                hit.Index = i;

                return hit;
            }
        }

        if (m_selected < m_points.size() && m_points[m_selected].Line == CurveLine::Handles)
        {
            auto const& point = m_points[m_selected];

            if (m_selected > 0 && closeTo(point.In + point.LeftIn, point.Out + point.LeftOut))
            {
                hit.What = Hit::Kind::Handle;
                hit.Index = m_selected;
                hit.Side = CurveHandleSide::Left;

                return hit;
            }

            if (m_selected + 1 < m_points.size() && closeTo(point.In + point.RightIn, point.Out + point.RightOut))
            {
                hit.What = Hit::Kind::Handle;
                hit.Index = m_selected;
                hit.Side = CurveHandleSide::Right;

                return hit;
            }
        }

        return hit;
    }

    _Use_decl_annotations_
    void CurveGraph::Select(size_t index, bool announce)
    {
        index = (std::min)(index, m_points.size() - 1);

        if (index == m_selected)
        {
            return;
        }

        m_selected = index;
        BuildCurve();

        if (announce)
        {
            Announce();
        }

        if (SelectionChanged)
        {
            SelectionChanged(m_selected);
        }
    }

    _Use_decl_annotations_
    void CurveGraph::Raise(bool final)
    {
        if (Changed)
        {
            Changed(m_points, final);
        }
    }

    void CurveGraph::Announce()
    {
        if (!m_text.PointName || m_selected >= m_points.size())
        {
            return;
        }

        auto const& point = m_points[m_selected];

        AnnounceToScreenReader(m_control,
            m_text.PointName(m_selected, m_points.size(), point.In, point.Out),
            L"ResponseCurveGraphPoint");
    }

    _Use_decl_annotations_
    void CurveGraph::OnPressed(input::PointerRoutedEventArgs const& args)
    {
        auto const current = args.GetCurrentPoint(m_root);

        if (!current.Properties().IsLeftButtonPressed())
        {
            return;
        }

        m_control.Focus(xaml::FocusState::Pointer);

        auto const hit = HitTest(current.Position());

        if (hit.What == Hit::Kind::None)
        {
            return;
        }

        Select(hit.Index, true);

        m_drag = hit;
        m_dragging = true;
        m_dragMoved = false;

        m_root.CapturePointer(args.Pointer());
    }

    _Use_decl_annotations_
    void CurveGraph::OnMoved(input::PointerRoutedEventArgs const& args)
    {
        if (!m_dragging || m_drag.Index >= m_points.size())
        {
            return;
        }

        auto const position = args.GetCurrentPoint(m_root).Position();
        auto const input = InputAt(position.X);
        auto const output = OutputAt(position.Y);

        // Alt places a point anywhere, whatever snapping is set to.
        auto const snap = m_snap && !Down(winrt::Windows::System::VirtualKey::Menu);

        bool moved{ false };

        if (m_drag.What == Hit::Kind::Point)
        {
            moved = MoveCurvePoint(m_points, m_drag.Index, input, output, snap);
        }
        else
        {
            moved = MoveCurveHandle(m_points, m_drag.Index, m_drag.Side, input, output);
        }

        if (!moved)
        {
            return;
        }

        m_dragMoved = true;

        BuildCurve();

        auto const& point = m_points[m_drag.Index];
        ShowTip(point.In, point.Out);

        Raise(false);
    }

    _Use_decl_annotations_
    void CurveGraph::EndDrag(bool raise)
    {
        if (!m_dragging)
        {
            return;
        }

        m_dragging = false;
        HideTip();

        try
        {
            m_root.ReleasePointerCaptures();
        }
        catch (...)
        {
        }

        if (raise && m_dragMoved)
        {
            Raise(true);
        }

        m_dragMoved = false;
    }

    _Use_decl_annotations_
    void CurveGraph::OnDoubleTapped(input::DoubleTappedRoutedEventArgs const& args)
    {
        auto const position = args.GetPosition(m_root);
        auto const hit = HitTest(position);

        if (hit.What == Hit::Kind::Point)
        {
            RemovePoint(hit.Index);
            args.Handled(true);

            return;
        }

        if (hit.What == Hit::Kind::None &&
            position.X >= m_left && position.X <= m_left + m_plotSize &&
            position.Y >= m_top && position.Y <= m_top + m_plotSize)
        {
            AddPointAt(InputAt(position.X), OutputAt(position.Y));
            args.Handled(true);
        }
    }

    _Use_decl_annotations_
    void CurveGraph::OnRightTapped(input::RightTappedRoutedEventArgs const& args)
    {
        auto const position = args.GetPosition(m_root);
        auto const hit = HitTest(position);

        controls::MenuFlyout menu{};
        auto const weak = weak_from_this();

        if (hit.What == Hit::Kind::Point)
        {
            Select(hit.Index, true);

            auto const index = hit.Index;
            auto const line = m_points[index].Line;

            auto const kind = [&](winrt::hstring const& text, CurveLine value)
                {
                    controls::RadioMenuFlyoutItem item{};

                    item.Text(text);
                    item.GroupName(L"CurvePointLine");
                    item.IsChecked(line == value);

                    item.Click([weak, index, value](auto&&, auto&&)
                        {
                            if (auto const self = weak.lock())
                            {
                                self->SetLine(index, value);
                            }
                        });

                    menu.Items().Append(item);
                };

            kind(m_text.MenuCorner, CurveLine::Corner);
            kind(m_text.MenuSmooth, CurveLine::Smooth);
            kind(m_text.MenuHandles, CurveLine::Handles);

            menu.Items().Append(controls::MenuFlyoutSeparator{});

            controls::MenuFlyoutItem add{};

            add.Text(m_text.MenuAddAfter);

            if (index + 1 >= m_points.size())
            {
                add.IsEnabled(false);
            }

            add.KeyboardAcceleratorTextOverride(m_text.MenuInsertKey);
            add.Click([weak, index](auto&&, auto&&)
                {
                    if (auto const self = weak.lock())
                    {
                        self->AddPointAfter(index);
                    }
                });

            menu.Items().Append(add);

            // The first and last points stay, so there is nothing to remove on them.
            if (index != 0 && index + 1 < m_points.size())
            {
                controls::MenuFlyoutItem remove{};

                remove.Text(m_text.MenuRemove);
                remove.KeyboardAcceleratorTextOverride(m_text.MenuDeleteKey);
                remove.Click([weak, index](auto&&, auto&&)
                    {
                        if (auto const self = weak.lock())
                        {
                            self->RemovePoint(index);
                        }
                    });

                menu.Items().Append(remove);
            }
        }
        else if (hit.What == Hit::Kind::None &&
            position.X >= m_left && position.X <= m_left + m_plotSize &&
            position.Y >= m_top && position.Y <= m_top + m_plotSize)
        {
            controls::MenuFlyoutItem add{};

            add.Text(m_text.MenuAddHere);

            auto const input = InputAt(position.X);
            auto const output = OutputAt(position.Y);

            add.Click([weak, input, output](auto&&, auto&&)
                {
                    if (auto const self = weak.lock())
                    {
                        self->AddPointAt(input, output);
                    }
                });

            menu.Items().Append(add);
        }
        else
        {
            return;
        }

        controls::Primitives::FlyoutShowOptions options{};
        options.Position(position);

        menu.ShowAt(m_root, options);

        args.Handled(true);
    }

    // ------------------------------------------------------------------ editing

    _Use_decl_annotations_
    void CurveGraph::AddPointAt(double input, double output)
    {
        if (m_snap)
        {
            input = SnapToSevenBitStep(input);
            output = SnapToSevenBitStep(output);
        }

        auto const index = InsertCurvePoint(m_points, input, output);

        if (index < 0)
        {
            return;
        }

        m_selected = static_cast<size_t>(index);

        BuildCurve();
        Announce();

        if (SelectionChanged)
        {
            SelectionChanged(m_selected);
        }

        Raise(true);
    }

    _Use_decl_annotations_
    void CurveGraph::AddPointAfter(size_t index)
    {
        if (index + 1 >= m_points.size())
        {
            return;
        }

        auto const middle = (m_points[index].In + m_points[index + 1].In) / 2;
        auto const added = InsertCurvePointOnCurve(m_points, middle);

        if (added < 0)
        {
            return;
        }

        m_selected = static_cast<size_t>(added);

        BuildCurve();
        Announce();

        if (SelectionChanged)
        {
            SelectionChanged(m_selected);
        }

        Raise(true);
    }

    _Use_decl_annotations_
    void CurveGraph::RemovePoint(size_t index)
    {
        if (!RemoveCurvePoint(m_points, index))
        {
            return;
        }

        m_selected = (std::min)(index == 0 ? 0 : index - 1, m_points.size() - 1);

        BuildCurve();
        Announce();

        if (SelectionChanged)
        {
            SelectionChanged(m_selected);
        }

        Raise(true);
    }

    _Use_decl_annotations_
    void CurveGraph::SetLine(size_t index, CurveLine line)
    {
        if (index >= m_points.size() || m_points[index].Line == line)
        {
            return;
        }

        SetCurvePointLine(m_points, index, line);

        BuildCurve();
        Raise(true);
    }

    _Use_decl_annotations_
    bool CurveGraph::NudgeSelected(double inputSteps, double outputSteps)
    {
        if (m_selected >= m_points.size())
        {
            return false;
        }

        auto const& point = m_points[m_selected];

        auto input = point.In;
        auto output = point.Out;

        // From the step it is on, so one key press is one step even when a point sits between two.
        if (m_snap)
        {
            input = SnapToSevenBitStep(input);
            output = SnapToSevenBitStep(output);
        }

        input += inputSteps * OneStep;
        output += outputSteps * OneStep;

        if (!MoveCurvePoint(m_points, m_selected, input, output, m_snap))
        {
            return false;
        }

        BuildCurve();

        auto const& moved = m_points[m_selected];
        AnnounceToScreenReader(m_control,
            m_text.PairText ? m_text.PairText(moved.In, moved.Out) : winrt::hstring{},
            L"ResponseCurveGraphMove");

        Raise(true);

        return true;
    }

    _Use_decl_annotations_
    void CurveGraph::OnKey(input::KeyRoutedEventArgs const& args)
    {
        using Key = winrt::Windows::System::VirtualKey;

        auto const shift = Down(Key::Shift);
        auto const step = shift ? 10.0 : 1.0;

        switch (args.Key())
        {
        case Key::Tab:
            // Stay in the graph while there is another point to go to, and leave it at either end.
            if (!shift && m_selected + 1 < m_points.size())
            {
                Select(m_selected + 1, true);
                args.Handled(true);
            }
            else if (shift && m_selected > 0)
            {
                Select(m_selected - 1, true);
                args.Handled(true);
            }
            break;

        case Key::Home:
            Select(0, true);
            args.Handled(true);
            break;

        case Key::End:
            Select(m_points.size() - 1, true);
            args.Handled(true);
            break;

        case Key::Left:
            NudgeSelected(-step, 0);
            args.Handled(true);
            break;

        case Key::Right:
            NudgeSelected(step, 0);
            args.Handled(true);
            break;

        case Key::Up:
            NudgeSelected(0, step);
            args.Handled(true);
            break;

        case Key::Down:
            NudgeSelected(0, -step);
            args.Handled(true);
            break;

        case Key::Insert:
            AddPointAfter(m_selected);
            args.Handled(true);
            break;

        case Key::Delete:
            RemovePoint(m_selected);
            args.Handled(true);
            break;

        default:
            break;
        }
    }
}
