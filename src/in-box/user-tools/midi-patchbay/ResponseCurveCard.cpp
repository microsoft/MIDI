// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ResponseCurveCard.h"

#include "CurveGraph.h"

namespace midipatchbay
{
    _Use_decl_annotations_
    controls::Grid MakeResponseCurveCardPicture(
        ResponseCurveSettings const& settings,
        media::Brush const& stroke,
        media::Brush const& guide,
        media::Brush const& background,
        media::Brush const& border)
    {
        // The curve for everything if there is one, else the first.
        ResponseCurveEntry const* shown = nullptr;

        for (auto const& entry : settings.Curves)
        {
            if (entry.Applies.Mode == CurveScopeMode::All)
            {
                shown = &entry;
                break;
            }

            if (shown == nullptr)
            {
                shown = &entry;
            }
        }

        auto const points = shown != nullptr ? shown->Points : midiapp::StraightCurve();

        return midiapp::MakeCurveThumbnail(points, ResponseCurveCardPictureSize, stroke, guide, background, border);
    }
}
