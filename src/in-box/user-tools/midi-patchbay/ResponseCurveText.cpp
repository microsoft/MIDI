// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What a customer reads about the response curve step.

#include "pch.h"
#include "MessageText.h"
#include "StringResources.h"

#include <cmath>

namespace midipatchbay
{
    namespace
    {
        // How far from the diagonal the middle has to be before the card says it raises or lowers
        // it, as a fraction of full scale.
        constexpr double MiddleTolerance = 0.02;

        winrt::hstring ShapeSentence(_In_ ResponseCurveSettings const& settings)
        {
            auto const& points = settings.Curves.front().Points;

            auto const start = points.front().Out;
            auto const end = points.back().Out;

            if (std::abs(end - start) < midiapp::MinimumCurveGap)
            {
                return resources::GetString(L"ResponseCurveShapeOneValue");
            }

            if (end < start)
            {
                return resources::GetString(L"ResponseCurveShapeBackwards");
            }

            auto const middle = midiapp::EvaluateCurve(points, 0.5);
            auto const velocity = settings.Reshape == CurveReshape::Velocity;

            if (middle > 0.5 + MiddleTolerance)
            {
                return resources::GetString(velocity ? L"ResponseCurveShapeRaisedVelocity" : L"ResponseCurveShapeRaisedMiddle");
            }

            if (middle < 0.5 - MiddleTolerance)
            {
                return resources::GetString(velocity ? L"ResponseCurveShapeLoweredVelocity" : L"ResponseCurveShapeLoweredMiddle");
            }

            return {};
        }
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurveReshape(CurveReshape reshape) noexcept
    {
        switch (reshape)
        {
        case CurveReshape::ControlChange:   return resources::GetString(L"ResponseCurveReshapeController");
        case CurveReshape::Pressure:        return resources::GetString(L"ResponseCurveReshapePressure");
        default:                            return resources::GetString(L"ResponseCurveReshapeVelocity");
        }
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurveName(ResponseCurveEntry const& entry, size_t index) noexcept
    {
        try
        {
            if (!entry.Name.empty())
            {
                return winrt::hstring{ entry.Name };
            }

            return resources::FormatString(L"ResponseCurveDefaultNameFormat", static_cast<int>(index) + 1);
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    winrt::hstring DescribeResponseCurveStep(ResponseCurveSettings const& settings) noexcept
    {
        try
        {
            if (settings.Curves.empty() || ResponseCurveChangesNothing(settings))
            {
                return {};
            }

            auto const reshape = DescribeCurveReshape(settings.Reshape);

            if (settings.Curves.size() > 1)
            {
                return resources::FormatString(L"ResponseCurveDescCurvesFormat", reshape, static_cast<int>(settings.Curves.size()));
            }

            auto text = resources::FormatString(L"ResponseCurveDescPointsFormat", reshape,
                static_cast<int>(settings.Curves.front().Points.size()));

            auto const shape = ShapeSentence(settings);

            if (!shape.empty())
            {
                text = text + L" " + shape;
            }

            return text;
        }
        catch (...)
        {
        }

        return {};
    }
}
