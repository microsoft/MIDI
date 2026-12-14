// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include "ResponseCurveStep.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace midipatchbay
{
    namespace
    {
        constexpr uint32_t TypeMidi1 = 0x2;
        constexpr uint32_t TypeMidi2 = 0x4;

        constexpr uint8_t StatusNoteOn = 0x9;
        constexpr uint8_t StatusPolyPressure = 0xA;
        constexpr uint8_t StatusControlChange = 0xB;
        constexpr uint8_t StatusChannelPressure = 0xD;

        constexpr double FullScale16 = 65535.0;
        constexpr double FullScale32 = 4294967295.0;

        constexpr wchar_t const* ReshapeKeys[CurveReshapeCount] = { L"velocity", L"controlChange", L"pressure" };

        constexpr wchar_t const* ScopeKeys[CurveScopeModeCount] =
        {
            L"all", L"whiteKeys", L"blackKeys", L"range", L"one", L"list",
        };

        constexpr wchar_t const* LineKeys[] = { L"corner", L"smooth", L"handles" };

        constexpr wchar_t KeyReshape[] = L"reshape";
        constexpr wchar_t KeyCurves[] = L"curves";
        constexpr wchar_t KeyName[] = L"name";
        constexpr wchar_t KeyApplies[] = L"applies";
        constexpr wchar_t KeyMode[] = L"mode";
        constexpr wchar_t KeyLowest[] = L"lowest";
        constexpr wchar_t KeyHighest[] = L"highest";
        constexpr wchar_t KeyOne[] = L"one";
        constexpr wchar_t KeyList[] = L"list";
        constexpr wchar_t KeyPoints[] = L"points";
        constexpr wchar_t KeyInPercent[] = L"inPercent";
        constexpr wchar_t KeyOutPercent[] = L"outPercent";
        constexpr wchar_t KeyLine[] = L"line";
        constexpr wchar_t KeyLeftInPercent[] = L"leftInPercent";
        constexpr wchar_t KeyLeftOutPercent[] = L"leftOutPercent";
        constexpr wchar_t KeyRightInPercent[] = L"rightInPercent";
        constexpr wchar_t KeyRightOutPercent[] = L"rightOutPercent";

        // ----------------------------------------------------------------------- the file

        json::JsonValue GetValue(_In_ json::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            try
            {
                if (object != nullptr && object.HasKey(key))
                {
                    return object.GetNamedValue(key);
                }
            }
            catch (...)
            {
            }

            return nullptr;
        }

        std::optional<double> ReadNumber(
            _In_ json::JsonObject const& object,
            _In_ std::wstring_view key,
            _In_ double lowest,
            _In_ double highest) noexcept
        {
            try
            {
                auto const value = GetValue(object, key);

                if (value != nullptr && value.ValueType() == json::JsonValueType::Number)
                {
                    auto const number = value.GetNumber();

                    if (std::isfinite(number) && number >= lowest && number <= highest)
                    {
                        return number;
                    }
                }
            }
            catch (...)
            {
            }

            return std::nullopt;
        }

        std::optional<uint8_t> ReadSevenBit(_In_ json::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            auto const number = ReadNumber(object, key, 0.0, 127.0);

            if (number && std::floor(*number) == *number)
            {
                return static_cast<uint8_t>(*number);
            }

            return std::nullopt;
        }

        std::wstring ReadString(_In_ json::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            try
            {
                auto const value = GetValue(object, key);

                if (value != nullptr && value.ValueType() == json::JsonValueType::String)
                {
                    return std::wstring{ value.GetString() };
                }
            }
            catch (...)
            {
            }

            return {};
        }

        json::JsonObject ReadObject(_In_ json::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            try
            {
                auto const value = GetValue(object, key);

                if (value != nullptr && value.ValueType() == json::JsonValueType::Object)
                {
                    return value.GetObject();
                }
            }
            catch (...)
            {
            }

            return nullptr;
        }

        json::JsonArray ReadArray(_In_ json::JsonObject const& object, _In_ std::wstring_view key) noexcept
        {
            try
            {
                auto const value = GetValue(object, key);

                if (value != nullptr && value.ValueType() == json::JsonValueType::Array)
                {
                    return value.GetArray();
                }
            }
            catch (...)
            {
            }

            return nullptr;
        }

        void SetNumber(_In_ json::JsonObject const& object, _In_ std::wstring_view key, _In_ double value)
        {
            object.SetNamedValue(key, json::JsonValue::CreateNumberValue(value));
        }

        void SetString(_In_ json::JsonObject const& object, _In_ std::wstring_view key, _In_ std::wstring_view value)
        {
            object.SetNamedValue(key, json::JsonValue::CreateStringValue(value));
        }

        // A fraction as a percent with four decimal places, which is a millionth of full scale.
        double PercentOf(_In_ double fraction) noexcept
        {
            auto const percent = std::round(fraction * 100.0 * 10000.0) / 10000.0;

            return percent == 0.0 ? 0.0 : percent;
        }

        json::JsonObject ScopeToJson(_In_ CurveScope const& scope)
        {
            json::JsonObject object{};

            SetString(object, KeyMode, CurveScopeModeKey(scope.Mode));

            switch (scope.Mode)
            {
            case CurveScopeMode::Range:
                SetNumber(object, KeyLowest, (std::min)(scope.Lowest, scope.Highest));
                SetNumber(object, KeyHighest, (std::max)(scope.Lowest, scope.Highest));
                break;

            case CurveScopeMode::One:
                SetNumber(object, KeyOne, scope.One);
                break;

            case CurveScopeMode::List:
            {
                json::JsonArray list{};

                for (size_t i = 0; i < scope.List.size(); i++)
                {
                    if (scope.List[i])
                    {
                        list.Append(json::JsonValue::CreateNumberValue(static_cast<double>(i)));
                    }
                }

                object.SetNamedValue(KeyList, list);
                break;
            }

            default:
                break;
            }

            return object;
        }

        CurveScope ScopeFromJson(_In_ json::JsonObject const& object) noexcept
        {
            CurveScope scope{};

            try
            {
                auto const mode = CurveScopeModeFromKey(ReadString(object, KeyMode));

                scope.Mode = mode.value_or(CurveScopeMode::All);

                scope.Lowest = ReadSevenBit(object, KeyLowest).value_or(0);
                scope.Highest = ReadSevenBit(object, KeyHighest).value_or(127);
                scope.One = ReadSevenBit(object, KeyOne).value_or(60);

                auto const list = ReadArray(object, KeyList);

                if (list != nullptr)
                {
                    for (auto const& item : list)
                    {
                        if (item != nullptr && item.ValueType() == json::JsonValueType::Number)
                        {
                            auto const number = item.GetNumber();

                            if (std::isfinite(number) && number >= 0 && number <= 127 && std::floor(number) == number)
                            {
                                scope.List[static_cast<size_t>(number)] = true;
                            }
                        }
                    }
                }
            }
            catch (...)
            {
            }

            return scope;
        }

        json::JsonObject PointToJson(_In_ midiapp::CurvePoint const& point)
        {
            json::JsonObject object{};

            SetNumber(object, KeyInPercent, PercentOf(point.In));
            SetNumber(object, KeyOutPercent, PercentOf(point.Out));

            auto const line = (std::min)(static_cast<size_t>(point.Line), std::size(LineKeys) - 1);
            SetString(object, KeyLine, LineKeys[line]);

            if (point.Line == midiapp::CurveLine::Handles)
            {
                SetNumber(object, KeyLeftInPercent, PercentOf(point.LeftIn));
                SetNumber(object, KeyLeftOutPercent, PercentOf(point.LeftOut));
                SetNumber(object, KeyRightInPercent, PercentOf(point.RightIn));
                SetNumber(object, KeyRightOutPercent, PercentOf(point.RightOut));
            }

            return object;
        }

        // A point with a missing or out-of-range position is left out, rather than guessed at.
        std::optional<midiapp::CurvePoint> PointFromJson(_In_ json::JsonObject const& object) noexcept
        {
            auto const in = ReadNumber(object, KeyInPercent, 0.0, 100.0);
            auto const out = ReadNumber(object, KeyOutPercent, 0.0, 100.0);

            if (!in || !out)
            {
                return std::nullopt;
            }

            midiapp::CurvePoint point{};
            point.In = *in / 100.0;
            point.Out = *out / 100.0;

            auto const line = ReadString(object, KeyLine);

            if (line == LineKeys[1])
            {
                point.Line = midiapp::CurveLine::Smooth;
            }
            else if (line == LineKeys[2])
            {
                point.Line = midiapp::CurveLine::Handles;

                point.LeftIn = ReadNumber(object, KeyLeftInPercent, -100.0, 100.0).value_or(0.0) / 100.0;
                point.LeftOut = ReadNumber(object, KeyLeftOutPercent, -100.0, 100.0).value_or(0.0) / 100.0;
                point.RightIn = ReadNumber(object, KeyRightInPercent, -100.0, 100.0).value_or(0.0) / 100.0;
                point.RightOut = ReadNumber(object, KeyRightOutPercent, -100.0, 100.0).value_or(0.0) / 100.0;
            }

            return point;
        }

        std::wstring CleanName(_In_ std::wstring_view name)
        {
            std::wstring cleaned{};

            for (auto const letter : name)
            {
                if (letter >= L' ' && letter != 0x7F)
                {
                    cleaned.push_back(letter);
                }
            }

            auto const first = cleaned.find_first_not_of(L' ');

            if (first == std::wstring::npos)
            {
                return {};
            }

            cleaned.erase(0, first);
            cleaned.erase(cleaned.find_last_not_of(L' ') + 1);

            if (cleaned.size() > MaximumCurveNameLength)
            {
                cleaned.resize(MaximumCurveNameLength);

                // Not in the middle of a surrogate pair.
                if (!cleaned.empty() && cleaned.back() >= 0xD800 && cleaned.back() <= 0xDBFF)
                {
                    cleaned.pop_back();
                }
            }

            return cleaned;
        }

        // ----------------------------------------------------------------------- running a message

        uint32_t Scale16(_In_ midiapp::CompiledCurve const& curve, _In_ uint32_t value) noexcept
        {
            auto const out = std::llround(curve.Evaluate(value / FullScale16) * FullScale16);

            return static_cast<uint32_t>(std::clamp<long long>(out, 0, 0xFFFF));
        }

        uint32_t Scale32(_In_ midiapp::CompiledCurve const& curve, _In_ uint32_t value) noexcept
        {
            auto const out = std::llround(curve.Evaluate(value / FullScale32) * FullScale32);

            return static_cast<uint32_t>(std::clamp<long long>(out, 0, 0xFFFFFFFFLL));
        }

        void ApplyCurve(
            _In_ CurveReshape reshape,
            _In_ midiapp::CompiledCurve const& curve,
            _In_ uint8_t status,
            _In_ bool isMidi1,
            _Inout_updates_(wordCount) uint32_t* words,
            _In_ uint8_t wordCount) noexcept
        {
            switch (reshape)
            {
            case CurveReshape::Velocity:
                if (isMidi1)
                {
                    auto const velocity = static_cast<uint8_t>(words[0] & 0x7F);

                    // A MIDI 1.0 note on with velocity 0 is a note off. Shaping it into anything else would
                    // leave the note sounding, and the floor of 1 keeps a quiet note from becoming one.
                    if (velocity != 0)
                    {
                        auto const shaped = (std::max)(curve.MapSevenBit(velocity), static_cast<uint8_t>(1));

                        words[0] = (words[0] & ~0x7Fu) | shaped;
                    }
                }
                else if (wordCount >= 2)
                {
                    words[1] = (words[1] & 0x0000FFFFu) | (Scale16(curve, words[1] >> 16) << 16);
                }
                break;

            case CurveReshape::ControlChange:
                if (isMidi1)
                {
                    words[0] = (words[0] & ~0x7Fu) | curve.MapSevenBit(static_cast<uint8_t>(words[0] & 0x7F));
                }
                else if (wordCount >= 2)
                {
                    words[1] = Scale32(curve, words[1]);
                }
                break;

            case CurveReshape::Pressure:
                if (isMidi1)
                {
                    // Channel pressure carries its value in the first data byte, key pressure in the second.
                    auto const shift = status == StatusChannelPressure ? 8u : 0u;
                    auto const pressure = static_cast<uint8_t>((words[0] >> shift) & 0x7F);

                    // Zero pressure means the key was let go, so it stays zero or the sound is left bent.
                    if (pressure != 0)
                    {
                        words[0] = (words[0] & ~(0x7Fu << shift)) |
                            (static_cast<uint32_t>(curve.MapSevenBit(pressure)) << shift);
                    }
                }
                else if (wordCount >= 2 && words[1] != 0)
                {
                    words[1] = Scale32(curve, words[1]);
                }
                break;
            }
        }
    }

    // ----------------------------------------------------------------------- names and scopes

    _Use_decl_annotations_
    std::wstring_view CurveReshapeKey(CurveReshape reshape) noexcept
    {
        auto const index = static_cast<size_t>(reshape);

        return ReshapeKeys[index < CurveReshapeCount ? index : 0];
    }

    _Use_decl_annotations_
    std::optional<CurveReshape> CurveReshapeFromKey(std::wstring_view key) noexcept
    {
        for (size_t i = 0; i < CurveReshapeCount; i++)
        {
            if (key == ReshapeKeys[i])
            {
                return static_cast<CurveReshape>(i);
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::wstring_view CurveScopeModeKey(CurveScopeMode mode) noexcept
    {
        auto const index = static_cast<size_t>(mode);

        return ScopeKeys[index < CurveScopeModeCount ? index : 0];
    }

    _Use_decl_annotations_
    std::optional<CurveScopeMode> CurveScopeModeFromKey(std::wstring_view key) noexcept
    {
        for (size_t i = 0; i < CurveScopeModeCount; i++)
        {
            if (key == ScopeKeys[i])
            {
                return static_cast<CurveScopeMode>(i);
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    bool IsBlackKeyNote(uint8_t note) noexcept
    {
        switch (note % 12)
        {
        case 1:
        case 3:
        case 6:
        case 8:
        case 10:
            return true;

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    bool CurveScope::Covers(uint8_t number) const noexcept
    {
        number &= 0x7F;

        switch (Mode)
        {
        case CurveScopeMode::WhiteKeys:
            return !IsBlackKeyNote(number);

        case CurveScopeMode::BlackKeys:
            return IsBlackKeyNote(number);

        case CurveScopeMode::Range:
            return number >= (std::min)(Lowest, Highest) && number <= (std::max)(Lowest, Highest);

        case CurveScopeMode::One:
            return number == One;

        case CurveScopeMode::List:
            return List[number];

        case CurveScopeMode::All:
        default:
            return true;
        }
    }

    // ----------------------------------------------------------------------- the settings

    ResponseCurveSettings DefaultResponseCurveSettings()
    {
        return ResponseCurveSettings{};
    }

    _Use_decl_annotations_
    void NormalizeResponseCurveSettings(ResponseCurveSettings& settings)
    {
        if (static_cast<size_t>(settings.Reshape) >= CurveReshapeCount)
        {
            settings.Reshape = CurveReshape::Velocity;
        }

        if (settings.Curves.empty())
        {
            settings.Curves.emplace_back();
        }

        // Pressure has no number to tell curves apart, so it has the one.
        auto const limit = settings.Reshape == CurveReshape::Pressure ? static_cast<size_t>(1) : MaximumResponseCurves;

        if (settings.Curves.size() > limit)
        {
            settings.Curves.resize(limit);
        }

        for (auto& curve : settings.Curves)
        {
            curve.Name = CleanName(curve.Name);
            curve.Points = midiapp::NormalizeCurve(std::move(curve.Points));

            auto& scope = curve.Applies;

            if (static_cast<size_t>(scope.Mode) >= CurveScopeModeCount)
            {
                scope.Mode = CurveScopeMode::All;
            }

            scope.Lowest &= 0x7F;
            scope.Highest &= 0x7F;
            scope.One &= 0x7F;

            if (scope.Lowest > scope.Highest)
            {
                std::swap(scope.Lowest, scope.Highest);
            }

            auto const keysOnly = scope.Mode == CurveScopeMode::WhiteKeys || scope.Mode == CurveScopeMode::BlackKeys;

            if (settings.Reshape == CurveReshape::Pressure ||
                (settings.Reshape == CurveReshape::ControlChange && keysOnly))
            {
                scope = CurveScope{};
            }
        }
    }

    _Use_decl_annotations_
    bool ResponseCurveChangesNothing(ResponseCurveSettings const& settings) noexcept
    {
        return std::all_of(settings.Curves.begin(), settings.Curves.end(),
            [](ResponseCurveEntry const& curve) { return midiapp::IsStraightCurve(curve.Points); });
    }

    _Use_decl_annotations_
    std::shared_ptr<CompiledResponseCurves const> CompileResponseCurves(ResponseCurveSettings const& settings)
    {
        auto compiled = std::make_shared<CompiledResponseCurves>();

        for (auto const& curve : settings.Curves)
        {
            if (compiled->Count >= MaximumResponseCurves)
            {
                break;
            }

            compiled->Scopes[compiled->Count] = curve.Applies;
            compiled->Curves[compiled->Count] = midiapp::CompileCurve(curve.Points, true);
            compiled->Count++;
        }

        return compiled;
    }

    _Use_decl_annotations_
    void ApplyResponseCurves(ResponseCurveSettings const& settings, uint32_t* words, uint8_t wordCount) noexcept
    {
        if (words == nullptr || wordCount == 0)
        {
            return;
        }

        auto const type = words[0] >> 28;

        if (type != TypeMidi1 && type != TypeMidi2)
        {
            return;
        }

        auto const isMidi1 = type == TypeMidi1;
        auto const status = static_cast<uint8_t>((words[0] >> 20) & 0x0F);

        switch (settings.Reshape)
        {
        case CurveReshape::Velocity:
            if (status != StatusNoteOn)
            {
                return;
            }
            break;

        case CurveReshape::ControlChange:
            if (status != StatusControlChange)
            {
                return;
            }
            break;

        case CurveReshape::Pressure:
            if (status != StatusChannelPressure && status != StatusPolyPressure)
            {
                return;
            }
            break;
        }

        // The note, or the controller. Pressure has no number to tell curves apart.
        auto const number = settings.Reshape == CurveReshape::Pressure
            ? static_cast<uint8_t>(0)
            : static_cast<uint8_t>((words[0] >> 8) & 0x7F);

        if (settings.Compiled != nullptr)
        {
            auto const& compiled = *settings.Compiled;

            for (size_t i = 0; i < compiled.Count; i++)
            {
                if (compiled.Scopes[i].Covers(number))
                {
                    ApplyCurve(settings.Reshape, compiled.Curves[i], status, isMidi1, words, wordCount);
                    return;
                }
            }

            return;
        }

        // Not compiled, which is only a test or a step that hasn't been through a route yet.
        for (auto const& entry : settings.Curves)
        {
            if (entry.Applies.Covers(number))
            {
                auto const curve = midiapp::CompileCurve(entry.Points, false);

                ApplyCurve(settings.Reshape, curve, status, isMidi1, words, wordCount);
                return;
            }
        }
    }

    // ----------------------------------------------------------------------- the file

    _Use_decl_annotations_
    void ResponseCurveToJson(ResponseCurveSettings const& settings, json::JsonObject const& object)
    {
        SetString(object, KeyReshape, CurveReshapeKey(settings.Reshape));

        json::JsonArray curves{};

        for (auto const& curve : settings.Curves)
        {
            json::JsonObject entry{};

            if (!curve.Name.empty())
            {
                SetString(entry, KeyName, curve.Name);
            }

            if (curve.Applies.Mode != CurveScopeMode::All)
            {
                entry.SetNamedValue(KeyApplies, ScopeToJson(curve.Applies));
            }

            json::JsonArray points{};

            for (auto const& point : curve.Points)
            {
                points.Append(PointToJson(point));
            }

            entry.SetNamedValue(KeyPoints, points);
            curves.Append(entry);
        }

        object.SetNamedValue(KeyCurves, curves);
    }

    _Use_decl_annotations_
    ResponseCurveSettings ResponseCurveFromJson(json::JsonObject const& object) noexcept
    {
        ResponseCurveSettings settings{};
        settings.Curves.clear();

        try
        {
            settings.Reshape = CurveReshapeFromKey(ReadString(object, KeyReshape)).value_or(CurveReshape::Velocity);

            auto const curves = ReadArray(object, KeyCurves);

            if (curves != nullptr)
            {
                for (auto const& item : curves)
                {
                    if (settings.Curves.size() >= MaximumResponseCurves)
                    {
                        break;
                    }

                    if (item == nullptr || item.ValueType() != json::JsonValueType::Object)
                    {
                        continue;
                    }

                    auto const entryObject = item.GetObject();

                    ResponseCurveEntry entry{};
                    entry.Name = ReadString(entryObject, KeyName);

                    auto const applies = ReadObject(entryObject, KeyApplies);

                    if (applies != nullptr)
                    {
                        entry.Applies = ScopeFromJson(applies);
                    }

                    std::vector<midiapp::CurvePoint> points{};
                    auto const list = ReadArray(entryObject, KeyPoints);

                    if (list != nullptr)
                    {
                        for (auto const& pointItem : list)
                        {
                            if (points.size() >= midiapp::MaximumCurvePoints)
                            {
                                break;
                            }

                            if (pointItem != nullptr && pointItem.ValueType() == json::JsonValueType::Object)
                            {
                                auto const point = PointFromJson(pointItem.GetObject());

                                if (point)
                                {
                                    points.push_back(*point);
                                }
                            }
                        }
                    }

                    // Too few points to draw anything is a straight curve, which does nothing.
                    entry.Points = points.size() >= midiapp::MinimumCurvePoints ? std::move(points) : midiapp::StraightCurve();
                    settings.Curves.push_back(std::move(entry));
                }
            }
        }
        catch (...)
        {
            settings.Curves.clear();
        }

        try
        {
            NormalizeResponseCurveSettings(settings);
        }
        catch (...)
        {
        }

        return settings;
    }

    _Use_decl_annotations_
    std::wstring ResponseCurveSignature(ResponseCurveSettings const& settings)
    {
        // The file keeps exactly what the step does.
        json::JsonObject object{};
        ResponseCurveToJson(settings, object);

        return std::wstring{ object.Stringify() };
    }
}
