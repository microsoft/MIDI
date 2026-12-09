// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "TabletPosture.h"
#include "Appearance.h"

namespace docking
{
    namespace
    {
        bool SameWord(_In_ std::wstring_view a, _In_ wchar_t const* b)
        {
            return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b, -1, TRUE) == CSTR_EQUAL;
        }
    }

    _Use_decl_annotations_
    bool InTabletPosture(PostureSignals const& signals)
    {
        if (!signals.touchScreen || signals.docked)
        {
            return false;
        }

        return signals.touchInteraction || (signals.portable && signals.slateMode);
    }

    _Use_decl_annotations_
    std::optional<bool> ForcedTabletPosture(std::wstring_view value)
    {
        for (auto word : { L"1", L"yes", L"on", L"true" })
        {
            if (SameWord(value, word))
            {
                return true;
            }
        }

        for (auto word : { L"0", L"no", L"off", L"false" })
        {
            if (SameWord(value, word))
            {
                return false;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool IsPostureSetting(std::wstring_view area)
    {
        return SameWord(area, L"ConvertibleSlateMode") || SameWord(area, L"UserInteractionMode");
    }

    _Use_decl_annotations_
    Density Appearance::EffectiveDensity(bool tabletPosture) const
    {
        return touchInTabletPosture && tabletPosture ? Density::Touch : density;
    }

    _Use_decl_annotations_
    Appearance Appearance::ForPosture(bool tabletPosture) const
    {
        Appearance shown = *this;
        shown.density = EffectiveDensity(tabletPosture);

        // Fingers need Touch everywhere, so a pane's own density gives way too while it lasts.
        if (touchInTabletPosture && tabletPosture)
        {
            for (auto& [id, look] : shown.panes)
            {
                if (look.density)
                {
                    look.density = Density::Touch;
                }
            }
        }

        return shown;
    }
}
