// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The editor for a response curve step: the graph, the cards around it, and "Show what I play".
// The inspector and the step's dialog both use it. The inspector gets a compact layout with just
// the graph; the dialog gets the whole page, the same as the comps in
// prototypes\midi-patchbay\design.
//
// The editor keeps its own copy of the step's settings and tells the window when it changes. It
// knows nothing about patches, undo or the canvas. Every rule about what a curve may be is in
// ResponseCurve.h, and every word and number it shows comes from ResponseCurveText.cpp, so the
// numbers follow the High-resolution values setting.

#include "CurveGraph.h"
#include "CurveListener.h"
#include "ResponseCurveStep.h"

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace midipatchbay
{
    enum class CurveEditorLayout
    {
        // Just the graph and the few things a person changes most, narrow enough for the inspector.
        Inspector,

        // Everything, in two columns.
        Dialog,
    };

    struct CurveEditorHost
    {
        // Something changed. final is false while a point is being dragged, so the window can keep
        // the work of rebuilding the route for the end.
        std::function<void(ResponseCurveSettings const&, bool)> Changed{};

        // The endpoint device ids of what feeds the step, for "Show what I play".
        std::function<std::vector<std::wstring>()> Sources{};

        winrt::Microsoft::UI::Dispatching::DispatcherQueue Queue{ nullptr };
    };

    class ResponseCurveEditor : public std::enable_shared_from_this<ResponseCurveEditor>
    {
    public:
        static std::shared_ptr<ResponseCurveEditor> Create(
            _In_ CurveEditorLayout layout,
            _In_ ResponseCurveSettings settings,
            _In_ CurveEditorHost host);

        ~ResponseCurveEditor();

        winrt::Microsoft::UI::Xaml::UIElement Element() const { return m_root; }

        // Where the keyboard goes when the editor opens.
        winrt::Microsoft::UI::Xaml::Controls::Control FocusTarget() const;

        ResponseCurveSettings const& Settings() const noexcept { return m_settings; }

        // Stops listening and lets go of the window. Always call it before the editor goes away.
        void Stop() noexcept;

    private:
        ResponseCurveEditor() = default;

        void Build();
        winrt::Microsoft::UI::Xaml::UIElement BuildInspectorLayout();
        winrt::Microsoft::UI::Xaml::UIElement BuildDialogLayout();

        // The pieces. Each builds its own controls and keeps the ones it must update.
        winrt::Microsoft::UI::Xaml::UIElement BuildReshapeCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildValuesCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildGraphCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildCurvesCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildScopeCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildPointCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildTableCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildSentenceCard();
        winrt::Microsoft::UI::Xaml::UIElement BuildLegend();
        winrt::Microsoft::UI::Xaml::Controls::Button BuildStartFromButton();
        winrt::Microsoft::UI::Xaml::Controls::CheckBox BuildListenCheck();
        winrt::Microsoft::UI::Xaml::Controls::CheckBox BuildOthersCheck();
        winrt::Microsoft::UI::Xaml::Controls::CheckBox BuildSnapCheck();
        winrt::Microsoft::UI::Xaml::UIElement BuildReshapeChoices();

        // Everything is made once and then set in place, so a box that is being typed in keeps its
        // focus. The curve list and the points table are the exceptions: they are made again when
        // their number of rows changes.
        void RebuildCurveList();
        void RebuildCurvePicker();
        void RefreshCurveListSelection();
        void RebuildTable();
        void RefreshTable();
        void RefreshScope();
        void RefreshPoint();
        void RefreshText();
        void RefreshGraph();
        void RefreshAll();

        // Called by every edit. final is false while a point is dragged.
        void Commit(_In_ bool final);

        ResponseCurveEntry& CurrentEntry();
        ResponseCurveEntry const& CurrentEntry() const;
        std::vector<midiapp::CurvePoint>& CurrentPoints();
        size_t SelectedPoint() const noexcept;
        void SelectPoint(_In_ size_t index);
        void SelectCurve(_In_ size_t index);
        void SetReshape(_In_ CurveReshape reshape);
        void ApplyPreset(_In_ midiapp::CurvePreset preset);
        void AddCurve();
        void RemoveCurve();
        void MoveCurve(_In_ int32_t by);
        void SetScopeMode(_In_ CurveScopeMode mode);
        void SetScopeNumbers(_In_ std::optional<uint8_t> lowest, _In_ std::optional<uint8_t> highest, _In_ std::optional<uint8_t> one);
        void SetScopeList(_In_ std::wstring const& text);
        void SetPointValues(_In_ double input, _In_ double output);
        void SetPointLine(_In_ midiapp::CurveLine line);
        void SetHandle(_In_ midiapp::CurveHandleSide side, _In_ double input, _In_ double output);
        void AddPointAfterSelected();
        void RemoveSelectedPoint();

        // True when an earlier curve covers everything this curve could be given.
        bool IsHidden(_In_ size_t index) const;

        // ---- "Show what I play" and Learn ----
        void SetListening(_In_ bool listen, _In_ bool learn);
        void UpdateListening();
        void OnHeard(_In_ std::vector<CurveMessage> const& batch);
        void LearnNumber(_In_ uint8_t number);
        void ClearHeard();
        void ShowHeard();

        winrt::Microsoft::UI::Xaml::Media::Brush Themed(_In_ std::wstring_view key) const;
        midiapp::CurveGraphText GraphText() const;
        bool IsDialog() const noexcept { return m_layout == CurveEditorLayout::Dialog; }

        CurveEditorLayout m_layout{ CurveEditorLayout::Dialog };
        CurveEditorHost m_host{};
        ResponseCurveSettings m_settings{};
        size_t m_curve{ 0 };

        bool m_snap{ true };
        bool m_showOthers{ true };
        bool m_listen{ false };
        bool m_learn{ false };
        bool m_updating{ false };
        bool m_stopped{ false };

        std::shared_ptr<midiapp::CurveGraph> m_graph{};
        std::shared_ptr<CurveListener> m_listener{};
        bool m_listenerRunning{ false };
        uint64_t m_listenGeneration{ 0 };

        // The last values played that this curve covers, as MIDI 1.0 steps, for the bars.
        std::deque<uint8_t> m_heard{};
        std::optional<CurveMessage> m_lastHeard{};

        // What a learned number has done so far, so the second one widens a range.
        bool m_learnedFirst{ false };

        midiapp::CompiledCurve m_compiled{};

        // What Pick shows when it is first chosen.
        CurveScopeMode m_pickMode{ CurveScopeMode::Range };

        // What the scope labels were last made for, so they are set again only when it changes.
        std::optional<CurveReshape> m_scopeLabelsFor{};

        winrt::Microsoft::UI::Xaml::UIElement m_root{ nullptr };

        winrt::Microsoft::UI::Xaml::Controls::RadioButtons m_reshapeChoices{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox m_reshapeBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_reshapeHint{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_valuesText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_graphHeading{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_sentenceText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_listenStatus{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox m_curvePicker{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_curvePickerHost{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox m_listenCheck{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox m_snapCheck{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox m_othersCheck{ nullptr };
        std::wstring m_pickerSignature{};

        // The axis labels the graph was last given, so they are set again only when they change.
        std::wstring m_axisSignature{};

        winrt::Microsoft::UI::Xaml::UIElement m_curvesCard{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_curveList{ nullptr };
        std::vector<winrt::Microsoft::UI::Xaml::Controls::Button> m_curveItems{};
        winrt::Microsoft::UI::Xaml::Controls::TextBox m_nameBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_removeCurveButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_addCurveButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_moveUpButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_moveDownButton{ nullptr };

        winrt::Microsoft::UI::Xaml::UIElement m_scopeCard{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::RadioButtons m_scopeKind{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::RadioButtons m_scopePick{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_scopePickPanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_scopeRangePanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_scopeOnePanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_scopeListPanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox m_scopeLow{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox m_scopeHigh{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox m_scopeOne{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox m_scopeListBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton m_learnButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_learnHint{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_scopeCaption{ nullptr };

        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_pointPlace{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox m_pointIn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox m_pointOut{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::RadioButtons m_pointKind{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_pointEndsHint{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_handlePanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox m_handleBoxes[4]{ nullptr, nullptr, nullptr, nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_addPointButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_removePointButton{ nullptr };

        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_tableHost{ nullptr };

        struct TableRow
        {
            winrt::Microsoft::UI::Xaml::Controls::TextBlock In{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::TextBlock Out{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::TextBlock Kind{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::Button Button{ nullptr };
        };

        std::vector<TableRow> m_rows{};
    };
}
