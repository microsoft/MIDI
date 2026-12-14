// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// What a customer reads about the response curve step.

#include "pch.h"
#include "AppSettings.h"
#include "HighResolutionValue.h"
#include "MessageText.h"
#include "StringResources.h"

#include <cmath>

namespace midipatchbay
{
    namespace
    {
        // The two example inputs in the worked-out sentence, as MIDI 1.0 steps: one in the lower
        // half and one in the upper.
        constexpr uint8_t SentenceFirstStep = 40;
        constexpr uint8_t SentenceSecondStep = 100;

        struct PresetText
        {
            midiapp::CurvePreset Preset;
            wchar_t const* Name;
            wchar_t const* Note;
        };

        constexpr PresetText PresetTexts[] =
        {
            { midiapp::CurvePreset::Straight, L"ResponseCurvePresetStraight", L"ResponseCurvePresetStraightNote" },
            { midiapp::CurvePreset::HeavierTouch, L"ResponseCurvePresetHeavierTouch", L"ResponseCurvePresetHeavierTouchNote" },
            { midiapp::CurvePreset::LighterTouch, L"ResponseCurvePresetLighterTouch", L"ResponseCurvePresetLighterTouchNote" },
            { midiapp::CurvePreset::SCurve, L"ResponseCurvePresetSCurve", L"ResponseCurvePresetSCurveNote" },
            { midiapp::CurvePreset::Invert, L"ResponseCurvePresetInvert", L"ResponseCurvePresetInvertNote" },
            { midiapp::CurvePreset::NarrowRange, L"ResponseCurvePresetNarrowRange", L"ResponseCurvePresetNarrowRangeNote" },
            { midiapp::CurvePreset::WiderRange, L"ResponseCurvePresetWiderRange", L"ResponseCurvePresetWiderRangeNote" },
            { midiapp::CurvePreset::Fixed, L"ResponseCurvePresetFixed", L"ResponseCurvePresetFixedNote" },
            { midiapp::CurvePreset::TrimTheEnds, L"ResponseCurvePresetTrimTheEnds", L"ResponseCurvePresetTrimTheEndsNote" },
            { midiapp::CurvePreset::SwitchAtHalfway, L"ResponseCurvePresetSwitchAtHalfway", L"ResponseCurvePresetSwitchAtHalfwayNote" },
        };

        PresetText const& TextFor(_In_ midiapp::CurvePreset preset) noexcept
        {
            for (auto const& entry : PresetTexts)
            {
                if (entry.Preset == preset)
                {
                    return entry;
                }
            }

            return PresetTexts[0];
        }

        // A MIDI 1.0 step as a whole number, with no unit.
        std::wstring Whole(_In_ uint32_t value)
        {
            return midiapp::FormatWholeNumber(value);
        }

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

    bool CurveShowsPercent() noexcept
    {
        return AppSettings::Current().HighResolutionValueFormat().Scale == midiapp::ValueDisplayScale::Percent;
    }

    int32_t CurveDecimals() noexcept
    {
        auto const format = AppSettings::Current().HighResolutionValueFormat();

        // Raw is whole numbers, and here it reads as 0-127.
        return format.Scale == midiapp::ValueDisplayScale::Raw
            ? 0
            : std::clamp(format.Decimals, 0, midiapp::MaximumDecimalPlaces);
    }

    _Use_decl_annotations_
    double CurveBoxFromFraction(double fraction) noexcept
    {
        return std::clamp(fraction, 0.0, 1.0) * (CurveShowsPercent() ? 100.0 : 127.0);
    }

    _Use_decl_annotations_
    double CurveFractionFromBox(double value) noexcept
    {
        return std::clamp(value / (CurveShowsPercent() ? 100.0 : 127.0), 0.0, 1.0);
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurveValue(double fraction) noexcept
    {
        try
        {
            auto const percent = CurveShowsPercent();

            auto const text = midiapp::FormatValueFraction(std::clamp(fraction, 0.0, 1.0),
                percent ? midiapp::ValueDisplayScale::Percent : midiapp::ValueDisplayScale::SevenBit,
                CurveDecimals());

            return percent
                ? resources::FormatString(L"HighResolutionPercentFormat", text)
                : winrt::hstring{ text };
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurveAxisLabel(size_t place) noexcept
    {
        try
        {
            return resources::GetString(std::format(L"ResponseCurveAxis{}{}",
                CurveShowsPercent() ? L"Percent" : L"SevenBit", (std::min)(place, static_cast<size_t>(4))));
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurvePair(double input, double output) noexcept
    {
        return resources::FormatString(L"ResponseCurvePairFormat", DescribeCurveValue(input), DescribeCurveValue(output));
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurvePoint(size_t index, size_t count, double input, double output) noexcept
    {
        return resources::FormatString(L"ResponseCurvePointNameFormat",
            static_cast<int>(index) + 1, static_cast<int>(count), DescribeCurveValue(input), DescribeCurveValue(output));
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurveLive(uint32_t raw, uint32_t maximum, double outputFraction) noexcept
    {
        try
        {
            if (maximum == 0 || raw > maximum)
            {
                return {};
            }

            auto const out = static_cast<uint32_t>(std::lround(std::clamp(outputFraction, 0.0, 1.0) * maximum));

            return resources::FormatString(L"ResponseCurveLiveFormat",
                DescribeHighResolutionValue(raw, maximum), DescribeHighResolutionValue(out, maximum));
        }
        catch (...)
        {
        }

        return {};
    }

    winrt::hstring DescribeCurveValuesSetting() noexcept
    {
        try
        {
            auto const format = AppSettings::Current().HighResolutionValueFormat();

            winrt::hstring range{};

            switch (format.Scale)
            {
            case midiapp::ValueDisplayScale::Raw:       range = resources::GetString(L"ResponseCurveSettingRaw"); break;
            case midiapp::ValueDisplayScale::SevenBit:  range = resources::GetString(L"ResponseCurveSettingSevenBit"); break;
            default:                                    range = resources::GetString(L"ResponseCurveSettingPercent"); break;
            }

            auto const decimals = CurveDecimals();

            auto const places = decimals == 0
                ? resources::GetString(L"ResponseCurveDecimalsWhole")
                : decimals == 1
                    ? resources::GetString(L"ResponseCurveDecimalsOne")
                    : resources::FormatString(L"ResponseCurveDecimalsFormat", decimals);

            return resources::FormatString(L"ResponseCurveSettingFormat", range, places);
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurveSentence(CurveReshape reshape, ResponseCurveEntry const& entry) noexcept
    {
        try
        {
            auto const compiled = midiapp::CompileCurve(entry.Points, true);

            auto const first = static_cast<double>(SentenceFirstStep) / 127.0;
            auto const second = static_cast<double>(SentenceSecondStep) / 127.0;

            wchar_t const* key = L"ResponseCurveSentenceVelocityFormat";

            if (reshape == CurveReshape::ControlChange)
            {
                key = L"ResponseCurveSentenceControllerFormat";
            }
            else if (reshape == CurveReshape::Pressure)
            {
                key = L"ResponseCurveSentencePressureFormat";
            }

            return resources::FormatString(key,
                DescribeCurveValue(first), DescribeCurveValue(compiled.Evaluate(first)),
                DescribeCurveValue(second), DescribeCurveValue(compiled.Evaluate(second)),
                Whole(SentenceFirstStep), Whole(compiled.MapSevenBit(SentenceFirstStep)));
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurveScope(CurveReshape reshape, CurveScope const& scope) noexcept
    {
        try
        {
            auto const notes = reshape == CurveReshape::Velocity;

            auto const one = [&](uint8_t number)
                {
                    return notes
                        ? resources::FormatString(L"ResponseCurveScopeOneNoteFormat", DescribeNote(number))
                        : resources::FormatString(L"ResponseCurveScopeOneControllerFormat", static_cast<int>(number));
                };

            switch (scope.Mode)
            {
            case CurveScopeMode::WhiteKeys:
                return resources::GetString(L"ResponseCurveScopeWhiteKeys");

            case CurveScopeMode::BlackKeys:
                return resources::GetString(L"ResponseCurveScopeBlackKeys");

            case CurveScopeMode::Range:
                if (scope.Lowest == scope.Highest)
                {
                    return one(scope.Lowest);
                }

                return notes
                    ? resources::FormatString(L"ResponseCurveScopeNoteRangeFormat", DescribeNote(scope.Lowest), DescribeNote(scope.Highest))
                    : resources::FormatString(L"ResponseCurveScopeControllerRangeFormat", static_cast<int>(scope.Lowest), static_cast<int>(scope.Highest));

            case CurveScopeMode::One:
                return one(scope.One);

            case CurveScopeMode::List:
            {
                auto const count = static_cast<int>(std::count(scope.List.begin(), scope.List.end(), true));

                if (count == 0)
                {
                    return resources::GetString(L"ResponseCurveScopeNothing");
                }

                if (count == 1)
                {
                    auto const found = std::find(scope.List.begin(), scope.List.end(), true);
                    return one(static_cast<uint8_t>(found - scope.List.begin()));
                }

                return resources::FormatString(notes ? L"ResponseCurveScopeNoteCountFormat" : L"ResponseCurveScopeControllerCountFormat", count);
            }

            default:
                break;
            }

            if (reshape == CurveReshape::Pressure)
            {
                return resources::GetString(L"ResponseCurveScopeEverything");
            }

            return resources::GetString(notes ? L"ResponseCurveScopeEveryNote" : L"ResponseCurveScopeEveryController");
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurvePreset(midiapp::CurvePreset preset) noexcept
    {
        return resources::GetString(TextFor(preset).Name);
    }

    _Use_decl_annotations_
    winrt::hstring DescribeCurvePresetNote(midiapp::CurvePreset preset) noexcept
    {
        return resources::GetString(TextFor(preset).Note);
    }
}
