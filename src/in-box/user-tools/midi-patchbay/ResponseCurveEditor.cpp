// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The response curve editor's behavior: what each edit does to the settings, and "Show what I play".
// The controls themselves are made in ResponseCurveEditorViews.cpp. Every rule about what a curve may
// be is in ResponseCurve.h.

#include "pch.h"
#include "ResponseCurveEditor.h"
#include "MessageText.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace midipatchbay
{
    namespace
    {
        // The most the bars behind the curve count. Older values drop off, so they follow what is
        // being played now.
        constexpr size_t MaximumHeard = 200;

        // "36, 38, 42-46". Anything that isn't a number from 0 to 127 is ignored, so a typo drops one
        // value and keeps the rest.
        std::array<bool, 128> ParseNumberList(_In_ std::wstring const& text)
        {
            std::array<bool, 128> list{};

            size_t position{ 0 };

            auto const readNumber = [&]() -> std::optional<int>
                {
                    while (position < text.size() && text[position] == L' ')
                    {
                        position++;
                    }

                    if (position >= text.size() || text[position] < L'0' || text[position] > L'9')
                    {
                        return std::nullopt;
                    }

                    int value{ 0 };

                    while (position < text.size() && text[position] >= L'0' && text[position] <= L'9')
                    {
                        value = (std::min)(value * 10 + (text[position] - L'0'), 1000);
                        position++;
                    }

                    return value;
                };

            while (position < text.size())
            {
                auto const first = readNumber();

                if (!first.has_value())
                {
                    position++;
                    continue;
                }

                auto last = *first;

                while (position < text.size() && text[position] == L' ')
                {
                    position++;
                }

                if (position < text.size() && (text[position] == L'-' || text[position] == 0x2013))
                {
                    position++;

                    if (auto const second = readNumber())
                    {
                        last = *second;
                    }
                }

                auto low = *first;
                auto high = last;

                if (high < low)
                {
                    std::swap(low, high);
                }

                for (auto n = low; n <= (std::min)(high, 127); n++)
                {
                    list[static_cast<size_t>(n)] = true;
                }
            }

            return list;
        }
    }

    _Use_decl_annotations_
    std::shared_ptr<ResponseCurveEditor> ResponseCurveEditor::Create(
        CurveEditorLayout layout,
        ResponseCurveSettings settings,
        CurveEditorHost host)
    {
        std::shared_ptr<ResponseCurveEditor> editor{ new ResponseCurveEditor() };

        editor->m_layout = layout;
        editor->m_host = std::move(host);
        editor->m_settings = std::move(settings);
        editor->m_settings.Compiled = nullptr;

        NormalizeResponseCurveSettings(editor->m_settings);

        editor->Build();

        return editor;
    }

    ResponseCurveEditor::~ResponseCurveEditor()
    {
        Stop();
    }

    void ResponseCurveEditor::Stop() noexcept
    {
        try
        {
            m_stopped = true;
            m_listenGeneration++;
            m_listenerRunning = false;

            if (m_listener != nullptr)
            {
                m_listener->Stop();
                m_listener = nullptr;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the response curve editor.")
    }

    controls::Control ResponseCurveEditor::FocusTarget() const
    {
        if (m_graph != nullptr)
        {
            return m_graph->Element().try_as<controls::Control>();
        }

        return nullptr;
    }

    media::Brush ResponseCurveEditor::Themed(std::wstring_view key) const
    {
        return ThemeBrushes::Current().Get(key);
    }

    midiapp::CurveGraphText ResponseCurveEditor::GraphText() const
    {
        midiapp::CurveGraphText text{};

        text.Brush = [](wchar_t const* key) { return ThemeBrushes::Current().Get(key); };
        text.AxisLabel = [](size_t place) { return DescribeCurveAxisLabel(place); };
        text.PairText = [](double input, double output) { return DescribeCurvePair(input, output); };

        text.PointName = [](size_t index, size_t count, double input, double output)
            {
                return DescribeCurvePoint(index, count, input, output);
            };

        text.GraphName = resources::GetString(L"ResponseCurveGraphName");
        text.InCaption = resources::GetString(L"ResponseCurveAxisIn");
        text.OutCaption = resources::GetString(L"ResponseCurveAxisOut");

        text.MenuCorner = resources::GetString(L"ResponseCurveMenuCorner");
        text.MenuSmooth = resources::GetString(L"ResponseCurveMenuSmooth");
        text.MenuHandles = resources::GetString(L"ResponseCurveMenuHandles");
        text.MenuAddAfter = resources::GetString(L"ResponseCurveMenuAddAfter");
        text.MenuAddHere = resources::GetString(L"ResponseCurveMenuAddHere");
        text.MenuRemove = resources::GetString(L"ResponseCurveMenuRemove");
        text.MenuInsertKey = resources::GetString(L"ResponseCurveMenuInsertKey");
        text.MenuDeleteKey = resources::GetString(L"ResponseCurveMenuDeleteKey");

        return text;
    }

    // ------------------------------------------------------------------ the state

    ResponseCurveEntry& ResponseCurveEditor::CurrentEntry()
    {
        m_curve = (std::min)(m_curve, m_settings.Curves.size() - 1);
        return m_settings.Curves[m_curve];
    }

    ResponseCurveEntry const& ResponseCurveEditor::CurrentEntry() const
    {
        return m_settings.Curves[(std::min)(m_curve, m_settings.Curves.size() - 1)];
    }

    std::vector<midiapp::CurvePoint>& ResponseCurveEditor::CurrentPoints()
    {
        return CurrentEntry().Points;
    }

    size_t ResponseCurveEditor::SelectedPoint() const noexcept
    {
        auto const count = CurrentEntry().Points.size();

        return m_graph == nullptr || count == 0 ? 0 : (std::min)(m_graph->Selected(), count - 1);
    }

    _Use_decl_annotations_
    bool ResponseCurveEditor::IsHidden(size_t index) const
    {
        // A curve is never reached when one above it takes everything it could be given.
        for (size_t i = 0; i < index && i < m_settings.Curves.size(); i++)
        {
            if (m_settings.Curves[i].Applies.Mode == CurveScopeMode::All)
            {
                return true;
            }
        }

        return false;
    }

    void ResponseCurveEditor::RefreshAll()
    {
        RefreshGraph();
        RebuildCurveList();
        RebuildCurvePicker();
        RefreshScope();
        RefreshPoint();
        RefreshTable();
        RefreshText();
    }

    void ResponseCurveEditor::Commit(bool final)
    {
        if (m_stopped)
        {
            return;
        }

        try
        {
            if (final)
            {
                NormalizeResponseCurveSettings(m_settings);
                m_curve = (std::min)(m_curve, m_settings.Curves.size() - 1);
            }

            m_compiled = midiapp::CompileCurve(CurrentPoints(), true);

            {
                // Setting a box or a choice must not count as someone choosing it.
                m_updating = true;
                auto const done = wil::scope_exit([this]() { m_updating = false; });

                if (final)
                {
                    RefreshAll();
                }
                else
                {
                    RefreshPoint();
                    RefreshTable();
                    RefreshText();
                }
            }

            if (m_listen)
            {
                ShowHeard();
            }

            if (m_host.Changed)
            {
                m_host.Changed(m_settings, final);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply a change to the response curve.")
    }

    // ------------------------------------------------------------------ edits

    _Use_decl_annotations_
    void ResponseCurveEditor::SelectPoint(size_t index)
    {
        if (m_graph == nullptr)
        {
            return;
        }

        m_graph->SetSelected(index);

        m_updating = true;
        auto const done = wil::scope_exit([this]() { m_updating = false; });

        RefreshPoint();
        RefreshTable();
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SelectCurve(size_t index)
    {
        if (index >= m_settings.Curves.size() || index == m_curve)
        {
            return;
        }

        m_curve = index;
        m_compiled = midiapp::CompileCurve(CurrentPoints(), true);

        // The bars count what one curve was given, so they start again.
        ClearHeard();
        m_learnedFirst = false;

        {
            m_updating = true;
            auto const done = wil::scope_exit([this]() { m_updating = false; });

            m_graph->SetSelected(0);

            RefreshGraph();
            RefreshCurveListSelection();
            RefreshScope();
            RefreshPoint();
            RefreshTable();
            RefreshText();
        }

        if (m_listen)
        {
            ShowHeard();
        }
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SetReshape(CurveReshape reshape)
    {
        if (reshape == m_settings.Reshape)
        {
            return;
        }

        m_settings.Reshape = reshape;

        ClearHeard();
        m_learnedFirst = false;

        // Learn listens for one kind of message, so a new kind starts it again.
        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::ApplyPreset(midiapp::CurvePreset preset)
    {
        CurrentPoints() = midiapp::CurvePresetPoints(preset);

        if (m_graph != nullptr)
        {
            m_graph->SetSelected(0);
        }

        Commit(true);
    }

    void ResponseCurveEditor::AddCurve()
    {
        if (m_settings.Curves.size() >= MaximumResponseCurves || m_settings.Reshape == CurveReshape::Pressure)
        {
            return;
        }

        ResponseCurveEntry entry{};

        // A new curve is for something narrower than everything, so it is reached. Velocity starts
        // with the black keys and a controller with one controller.
        if (m_settings.Reshape == CurveReshape::Velocity)
        {
            entry.Applies.Mode = CurveScopeMode::BlackKeys;
        }
        else
        {
            entry.Applies.Mode = CurveScopeMode::One;
            entry.Applies.One = 1;
        }

        // Before the first curve that takes everything, or it would never be given a message.
        auto position = m_settings.Curves.end();

        for (auto at = m_settings.Curves.begin(); at != m_settings.Curves.end(); ++at)
        {
            if (at->Applies.Mode == CurveScopeMode::All)
            {
                position = at;
                break;
            }
        }

        auto const index = static_cast<size_t>(std::distance(m_settings.Curves.begin(), position));

        m_settings.Curves.insert(position, std::move(entry));
        m_curve = index;

        ClearHeard();
        m_learnedFirst = false;

        if (m_graph != nullptr)
        {
            m_graph->SetSelected(0);
        }

        Commit(true);
    }

    void ResponseCurveEditor::RemoveCurve()
    {
        if (m_settings.Curves.size() <= 1)
        {
            return;
        }

        m_settings.Curves.erase(m_settings.Curves.begin() + static_cast<ptrdiff_t>(m_curve));
        m_curve = (std::min)(m_curve, m_settings.Curves.size() - 1);

        ClearHeard();
        m_learnedFirst = false;

        if (m_graph != nullptr)
        {
            m_graph->SetSelected(0);
        }

        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::MoveCurve(int32_t by)
    {
        auto const target = static_cast<int64_t>(m_curve) + by;

        if (target < 0 || target >= static_cast<int64_t>(m_settings.Curves.size()))
        {
            return;
        }

        std::swap(m_settings.Curves[m_curve], m_settings.Curves[static_cast<size_t>(target)]);
        m_curve = static_cast<size_t>(target);

        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SetScopeMode(CurveScopeMode mode)
    {
        auto& scope = CurrentEntry().Applies;

        if (scope.Mode == mode)
        {
            return;
        }

        scope.Mode = mode;

        if (mode == CurveScopeMode::Range || mode == CurveScopeMode::One || mode == CurveScopeMode::List)
        {
            m_pickMode = mode;
        }

        m_learnedFirst = false;

        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SetScopeNumbers(std::optional<uint8_t> lowest, std::optional<uint8_t> highest, std::optional<uint8_t> one)
    {
        auto& scope = CurrentEntry().Applies;

        if (lowest.has_value())
        {
            scope.Lowest = *lowest;
        }

        if (highest.has_value())
        {
            scope.Highest = *highest;
        }

        if (one.has_value())
        {
            scope.One = *one;
        }

        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SetScopeList(std::wstring const& text)
    {
        CurrentEntry().Applies.List = ParseNumberList(text);

        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SetPointValues(double input, double output)
    {
        auto& points = CurrentPoints();
        auto const index = SelectedPoint();

        // Typing a number is placing a point exactly, so it is never snapped to a MIDI 1.0 step.
        if (!midiapp::MoveCurvePoint(points, index, input, output, false))
        {
            // Nothing moved, but the boxes may hold what was typed, so they are put back.
            m_updating = true;
            auto const done = wil::scope_exit([this]() { m_updating = false; });
            RefreshPoint();
            return;
        }

        if (m_graph != nullptr)
        {
            m_graph->SetPoints(points);
        }

        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SetPointLine(midiapp::CurveLine line)
    {
        auto& points = CurrentPoints();
        auto const index = SelectedPoint();

        if (points[index].Line == line)
        {
            return;
        }

        midiapp::SetCurvePointLine(points, index, line);

        if (m_graph != nullptr)
        {
            m_graph->SetPoints(points);
        }

        Commit(true);
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::SetHandle(midiapp::CurveHandleSide side, double input, double output)
    {
        auto& points = CurrentPoints();

        if (!midiapp::MoveCurveHandle(points, SelectedPoint(), side, input, output))
        {
            m_updating = true;
            auto const done = wil::scope_exit([this]() { m_updating = false; });
            RefreshPoint();
            return;
        }

        if (m_graph != nullptr)
        {
            m_graph->SetPoints(points);
        }

        Commit(true);
    }

    void ResponseCurveEditor::AddPointAfterSelected()
    {
        auto& points = CurrentPoints();
        auto const index = SelectedPoint();

        if (index + 1 >= points.size() || points.size() >= midiapp::MaximumCurvePoints)
        {
            return;
        }

        // Halfway to the next point, on the line the curve already draws there, so nothing jumps.
        auto const middle = (points[index].In + points[index + 1].In) / 2.0;
        auto const added = midiapp::InsertCurvePointOnCurve(points, middle);

        if (added < 0)
        {
            return;
        }

        if (m_graph != nullptr)
        {
            m_graph->SetPoints(points);
            m_graph->SetSelected(static_cast<size_t>(added));
        }

        Commit(true);
    }

    void ResponseCurveEditor::RemoveSelectedPoint()
    {
        auto& points = CurrentPoints();
        auto const index = SelectedPoint();

        if (!midiapp::RemoveCurvePoint(points, index))
        {
            return;
        }

        if (m_graph != nullptr)
        {
            m_graph->SetPoints(points);
            m_graph->SetSelected((std::min)(index, points.size() - 1));
        }

        Commit(true);
    }

    // ------------------------------------------------------------------ what you play

    _Use_decl_annotations_
    void ResponseCurveEditor::SetListening(bool listen, bool learn)
    {
        m_listen = listen;
        m_learn = learn;
        m_learnedFirst = false;

        UpdateListening();
    }

    void ResponseCurveEditor::ClearHeard()
    {
        m_heard.clear();
        m_lastHeard.reset();

        if (m_graph != nullptr)
        {
            m_graph->ClearHistogram();
            m_graph->ClearLive();
        }
    }

    void ResponseCurveEditor::ShowHeard()
    {
        try
        {
            if (m_graph == nullptr)
            {
                return;
            }

            if (!m_listen)
            {
                m_graph->ClearHistogram();
                m_graph->ClearLive();
                return;
            }

            std::array<uint32_t, midiapp::CurveSevenBitSteps> counts{};

            for (auto const step : m_heard)
            {
                counts[(std::min)(static_cast<size_t>(step), counts.size() - 1)]++;
            }

            m_graph->SetHistogram(counts);

            if (!m_lastHeard.has_value())
            {
                m_graph->ClearLive();
                return;
            }

            auto const& heard = *m_lastHeard;

            // A MIDI 1.0 value is a whole step in and a whole step out, the same as the step does it.
            double input = heard.Fraction();
            double output{ 0.0 };

            if (heard.SevenBit())
            {
                auto out = static_cast<uint32_t>(m_compiled.MapSevenBit(static_cast<uint8_t>(heard.Raw)));

                if (heard.Kind == CurveReshape::Velocity)
                {
                    out = (std::max)(out, 1u);
                }

                input = static_cast<double>(heard.Raw) / 127.0;
                output = static_cast<double>(out) / 127.0;
            }
            else
            {
                output = m_compiled.Evaluate(input);
            }

            m_graph->SetLive(input, output, DescribeCurveLive(heard.Raw, heard.Maximum, output));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show what was played on the response curve.")
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::OnHeard(std::vector<CurveMessage> const& batch)
    {
        if (m_stopped || !m_listenerRunning)
        {
            return;
        }

        try
        {
            bool learned{ false };

            for (auto const& message : batch)
            {
                if (message.Kind != m_settings.Reshape)
                {
                    continue;
                }

                if (m_learn && message.Kind != CurveReshape::Pressure)
                {
                    auto const before = CurrentEntry().Applies;

                    LearnNumber(message.Number);

                    learned = learned || !(before == CurrentEntry().Applies);
                }

                // The first curve that covers a message is the one that changes it, so it is the only
                // one that draws it.
                size_t first{ m_settings.Curves.size() };

                for (size_t i = 0; i < m_settings.Curves.size(); i++)
                {
                    if (m_settings.Curves[i].Applies.Covers(message.Number))
                    {
                        first = i;
                        break;
                    }
                }

                if (first != m_curve)
                {
                    continue;
                }

                m_lastHeard = message;

                m_heard.push_back(static_cast<uint8_t>(
                    std::clamp(std::lround(message.Fraction() * 127.0), 0L, 127L)));

                while (m_heard.size() > MaximumHeard)
                {
                    m_heard.pop_front();
                }
            }

            if (learned)
            {
                Commit(true);
            }
            else
            {
                ShowHeard();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use what was played for the response curve.")
    }

    _Use_decl_annotations_
    void ResponseCurveEditor::LearnNumber(uint8_t number)
    {
        auto& scope = CurrentEntry().Applies;

        number &= 0x7F;

        switch (scope.Mode)
        {
        case CurveScopeMode::Range:
            // The first one plays is the range, and each one after widens it.
            if (!m_learnedFirst)
            {
                scope.Lowest = number;
                scope.Highest = number;
                m_learnedFirst = true;
            }
            else
            {
                scope.Lowest = (std::min)(scope.Lowest, number);
                scope.Highest = (std::max)(scope.Highest, number);
            }
            break;

        case CurveScopeMode::One:
            scope.One = number;
            break;

        case CurveScopeMode::List:
            scope.List[number] = true;
            break;

        default:
            break;
        }
    }

    void ResponseCurveEditor::UpdateListening()
    {
        try
        {
            auto const want = m_listen || m_learn;

            if (!want)
            {
                m_listenGeneration++;
                m_listenerRunning = false;

                if (m_listener != nullptr)
                {
                    m_listener->Stop();
                }

                if (m_listenStatus != nullptr)
                {
                    m_listenStatus.Text(L"");
                    m_listenStatus.Visibility(xaml::Visibility::Collapsed);
                }

                ShowHeard();
                return;
            }

            if (m_listenerRunning)
            {
                return;
            }

            auto const sources = m_host.Sources ? m_host.Sources() : std::vector<std::wstring>{};

            auto const fail = [this](wchar_t const* key)
                {
                    m_listen = false;
                    m_learn = false;
                    m_listenerRunning = false;

                    m_updating = true;
                    auto const done = wil::scope_exit([this]() { m_updating = false; });

                    if (m_listenCheck != nullptr)
                    {
                        m_listenCheck.IsChecked(false);
                    }

                    if (m_learnButton != nullptr)
                    {
                        m_learnButton.IsChecked(false);
                    }

                    if (m_listenStatus != nullptr)
                    {
                        m_listenStatus.Text(resources::GetString(key));
                        m_listenStatus.Visibility(xaml::Visibility::Visible);
                    }
                };

            if (sources.empty())
            {
                fail(L"FilterLearnNoSource");
                return;
            }

            auto weak = weak_from_this();

            if (m_listener == nullptr)
            {
                m_listener = CurveListener::Create(m_host.Queue, [weak](std::vector<CurveMessage> const& batch)
                    {
                        if (auto const self = weak.lock())
                        {
                            self->OnHeard(batch);
                        }
                    });
            }

            m_listenerRunning = true;

            if (m_listenStatus != nullptr)
            {
                m_listenStatus.Text(resources::GetString(L"ResponseCurveListening"));
                m_listenStatus.Visibility(xaml::Visibility::Visible);
            }

            auto const generation = ++m_listenGeneration;

            m_listener->StartAsync(sources, [weak, generation](uint32_t listening)
                {
                    auto const self = weak.lock();

                    // Stopped, or asked again, while the sources were opening.
                    if (!self || self->m_stopped || self->m_listenGeneration != generation || listening > 0)
                    {
                        return;
                    }

                    self->m_listenerRunning = false;
                    self->m_listen = false;
                    self->m_learn = false;

                    self->m_updating = true;
                    auto const done = wil::scope_exit([self]() { self->m_updating = false; });

                    if (self->m_listenCheck != nullptr)
                    {
                        self->m_listenCheck.IsChecked(false);
                    }

                    if (self->m_learnButton != nullptr)
                    {
                        self->m_learnButton.IsChecked(false);
                    }

                    if (self->m_listenStatus != nullptr)
                    {
                        self->m_listenStatus.Text(resources::GetString(L"FilterLearnCouldNotListen"));
                        self->m_listenStatus.Visibility(xaml::Visibility::Visible);
                    }
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start listening for the response curve.")
    }
}
