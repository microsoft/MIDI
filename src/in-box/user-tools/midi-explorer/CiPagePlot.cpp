// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiPageParts.h"
#include "CurveGraph.h"
#include "MidiCiFieldCodec.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midiexplorer::resources;

namespace midiexplorer
{
    namespace
    {
        // the width and height of the square the curve is drawn in, in pixels
        constexpr double PlotSize{ 240.0 };

        // The five places along an axis are 0, 1/4, 1/2, 3/4 and the top. "0x4000" for the second
        // place of a graph that tops out at 65,535, with as many digits as the top number has.
        winrt::hstring AxisLabelAt(uint32_t maximum, size_t place)
        {
            int digits{ 1 };

            for (uint32_t rest = maximum; rest > 0xF; rest >>= 4)
            {
                digits++;
            }

            auto const value = place >= 4 ? maximum : static_cast<uint32_t>((static_cast<uint64_t>(maximum) + 1) * place / 4);

            return winrt::hstring{ std::format(L"0x{:0{}X}", value, digits) };
        }
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MakeFieldPlot(::midiapp::ci::DecodedField const& field, winrt::hstring const& title)
    {
        try
        {
            auto const samples = ::midiapp::ci::PlotSamplesOf(field);

            if (samples.empty())
            {
                return nullptr;
            }

            auto const maximum = field.Definition->PlotMaximum;

            ::midiapp::CurveGraphText text{};

            text.Brush = [](wchar_t const* key) { return ::midiapp::ThemeBrushes::Current().Get(key); };
            text.AxisLabel = [maximum](size_t place) { return AxisLabelAt(maximum, place); };
            text.GraphName = res::FormatString(L"CiPlotNameFormat", title);
            text.InCaption = res::GetString(L"CiPlotAxisIn");
            text.OutCaption = res::GetString(L"CiPlotAxisOut");

            std::vector<::midiapp::CurveSample> shown{};
            shown.reserve(samples.size());

            for (auto const& sample : samples)
            {
                shown.push_back(::midiapp::CurveSample{ sample.In, sample.Out });
            }

            // Nothing to keep: the graph is only looked at, so the page has no use for the object after
            // the picture is built. Its handlers hold the object weakly.
            auto const graph = ::midiapp::CurveGraph::Create(std::move(text), PlotSize);

            graph->ShowSamples(std::move(shown));
            graph->SetDescription(res::FormatString(L"CiPlotDescriptionFormat", GroupedNumber(samples.size())));

            return graph->Element().try_as<xaml::FrameworkElement>();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to draw a graph of a list.")

        return nullptr;
    }
}
