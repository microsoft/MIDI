// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The graph a response curve is drawn and edited on. It is built in code, so any tool can use it, and
// it is only the pointing: every rule about what a curve may be (the first and last points staying on
// the edges, handles staying inside their limits, snapping to MIDI 1.0 steps) lives in ResponseCurve.h.
// It shows no numbers of its own. The host supplies every word and every number through CurveGraphText,
// so the labels follow the High-resolution values setting and the tool's own strings.
//
// Mouse: drag a point or a handle. Double-click empty graph to add a point and double-click a point to
// remove it. Right-click a point for its kind. Keyboard: Tab moves between points, the arrow keys move
// the point one MIDI 1.0 step, with Shift ten steps, Delete removes it, Insert adds one after it.

#include "ResponseCurve.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace midiapp
{
    struct CurveGraphText
    {
        // A theme brush by key, such as L"AccentFillColorDefaultBrush".
        std::function<winrt::Microsoft::UI::Xaml::Media::Brush(wchar_t const*)> Brush{};

        // The labels along the bottom and the side, for the five places 0, 1/4, 1/2, 3/4 and 1.
        std::function<winrt::hstring(size_t)> AxisLabel{};

        // "In 50.39% · Out 72.44%", for the tip that follows a drag.
        std::function<winrt::hstring(double, double)> PairText{};

        // "Point 3 of 5, in 50.39%, out 72.44%", for a screen reader.
        std::function<winrt::hstring(size_t, size_t, double, double)> PointName{};

        winrt::hstring GraphName{};
        winrt::hstring InCaption{};
        winrt::hstring OutCaption{};

        winrt::hstring MenuCorner{};
        winrt::hstring MenuSmooth{};
        winrt::hstring MenuHandles{};
        winrt::hstring MenuAddAfter{};
        winrt::hstring MenuAddHere{};
        winrt::hstring MenuRemove{};
        winrt::hstring MenuInsertKey{};
        winrt::hstring MenuDeleteKey{};
    };

    // Another curve drawn faintly behind the one being edited.
    struct CurveGraphOther
    {
        std::vector<CurvePoint> Points{};
        winrt::Windows::UI::Color Color{};
    };

    // One place on a curve that is only shown: In and Out are fractions of full scale, from 0 to 1.
    struct CurveSample
    {
        double In{ 0.0 };
        double Out{ 0.0 };
    };

    // A small picture of a curve, for a card, a list or a menu. Nothing on it can be used.
    winrt::Microsoft::UI::Xaml::Controls::Grid MakeCurveThumbnail(
        _In_ std::vector<CurvePoint> const& points,
        _In_ double size,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& stroke,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& guide,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& background,
        _In_ winrt::Microsoft::UI::Xaml::Media::Brush const& border);

    class CurveGraph : public std::enable_shared_from_this<CurveGraph>
    {
    public:
        // plotSize is the width and height of the square the curve is drawn in, in pixels.
        static std::shared_ptr<CurveGraph> Create(_In_ CurveGraphText text, _In_ double plotSize);

        winrt::Microsoft::UI::Xaml::UIElement Element() const;

        // What the graph shows. These never raise the two callbacks below.
        void SetPoints(_In_ std::vector<CurvePoint> points);
        std::vector<CurvePoint> const& Points() const noexcept { return m_points; }

        void SetSelected(_In_ size_t index);
        size_t Selected() const noexcept { return m_selected; }

        void SetCurveColor(_In_ std::optional<winrt::Windows::UI::Color> color);
        void SetOthers(_In_ std::vector<CurveGraphOther> others);
        void SetSnapToSevenBitSteps(_In_ bool snap) noexcept { m_snap = snap; }

        // Shows a curve the graph doesn't edit: any number of points, joined by straight lines, from
        // a device's report, say. A short curve has a mark at each point. The graph then ignores the
        // mouse and keyboard and is not a tab stop, so it is only to look at. Giving it nothing goes
        // back to the curve it edits.
        void ShowSamples(_In_ std::vector<CurveSample> samples);

        // The sentence a screen reader reads for the whole graph.
        void SetDescription(_In_ winrt::hstring const& description);

        // The words and numbers changed, as they do when the value setting does.
        void SetText(_In_ CurveGraphText text);

        // A bar behind the curve for each of the 128 input steps. Heights are relative to the tallest.
        void SetHistogram(_In_ std::array<uint32_t, CurveSevenBitSteps> const& counts);
        void ClearHistogram();

        // The orange dot: where the last value came in and where it left, with a label beside it.
        void SetLive(_In_ double input, _In_ double output, _In_ winrt::hstring const& label);
        void ClearLive();

        void Focus() const;

        // A point or a handle moved, was added or was removed. final is false while a drag is under
        // way and true once it is done, so a host can keep the cheap work for the end.
        std::function<void(std::vector<CurvePoint> const&, bool)> Changed{};

        // The selected point changed, by a click or a key.
        std::function<void(size_t)> SelectionChanged{};

    private:
        CurveGraph() = default;

        struct Hit
        {
            enum class Kind { None, Point, Handle } What{ Kind::None };
            size_t Index{ 0 };
            CurveHandleSide Side{ CurveHandleSide::Left };
        };

        void Build(_In_ double plotSize);
        void BuildStatic();
        void BuildHistogram();
        void BuildCurve();
        void BuildSamples();
        void BuildLive();
        void ShowTip(_In_ double input, _In_ double output);
        void HideTip();

        double X(_In_ double input) const noexcept;
        double Y(_In_ double output) const noexcept;
        double InputAt(_In_ double x) const noexcept;
        double OutputAt(_In_ double y) const noexcept;

        Hit HitTest(_In_ winrt::Windows::Foundation::Point const& position) const;
        void Select(_In_ size_t index, _In_ bool announce);
        void Raise(_In_ bool final);
        void Announce();

        void OnPressed(_In_ winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnMoved(_In_ winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void EndDrag(_In_ bool raise);
        void OnDoubleTapped(_In_ winrt::Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const& args);
        void OnRightTapped(_In_ winrt::Microsoft::UI::Xaml::Input::RightTappedRoutedEventArgs const& args);
        void OnKey(_In_ winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);

        void AddPointAt(_In_ double input, _In_ double output);
        void AddPointAfter(_In_ size_t index);
        void RemovePoint(_In_ size_t index);
        void SetLine(_In_ size_t index, _In_ CurveLine line);
        bool NudgeSelected(_In_ double inputSteps, _In_ double outputSteps);

        winrt::Microsoft::UI::Xaml::Media::Brush BrushFor(_In_ wchar_t const* key) const;

        CurveGraphText m_text{};

        double m_plotSize{ 280.0 };
        double m_left{ 46.0 };
        double m_top{ 22.0 };
        double m_right{ 18.0 };
        double m_bottom{ 36.0 };

        std::vector<CurvePoint> m_points{ StraightCurve() };
        std::vector<CurveGraphOther> m_others{};
        std::vector<CurveSample> m_samples{};
        std::optional<winrt::Windows::UI::Color> m_color{};
        size_t m_selected{ 0 };
        bool m_snap{ true };

        std::array<uint32_t, CurveSevenBitSteps> m_histogram{};
        bool m_hasHistogram{ false };

        struct Live
        {
            double In{ 0.0 };
            double Out{ 0.0 };
            winrt::hstring Label{};
        };

        std::optional<Live> m_live{};

        Hit m_drag{};
        bool m_dragging{ false };
        bool m_dragMoved{ false };

        winrt::Microsoft::UI::Xaml::Controls::ContentControl m_control{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Canvas m_root{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Canvas m_staticLayer{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Canvas m_histogramLayer{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Canvas m_curveLayer{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Canvas m_liveLayer{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border m_tip{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tipText{ nullptr };
    };
}
