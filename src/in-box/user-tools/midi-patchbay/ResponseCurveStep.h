// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The response curve step: one or more drawn curves that reshape a note's velocity, a controller or
// pressure. Pure: no XAML, no resources and no precompiled header, so the unit tests compile this
// exactly as it ships. The curve itself, and the math that runs it, is in midi-app-shared
// (ResponseCurve.h). Names and summaries for people are in ResponseCurveText.h.

#include "ResponseCurve.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace midipatchbay
{
    namespace json = ::winrt::Windows::Data::Json;

    // What the step reshapes.
    enum class CurveReshape : int32_t
    {
        // Note on velocity. A MIDI 1.0 note on with velocity 0 is a note off and is never touched.
        Velocity = 0,

        ControlChange = 1,

        // Channel pressure and key pressure. Pressure 0 stays 0.
        Pressure = 2,
    };

    constexpr size_t CurveReshapeCount = 3;

    std::wstring_view CurveReshapeKey(_In_ CurveReshape reshape) noexcept;
    std::optional<CurveReshape> CurveReshapeFromKey(_In_ std::wstring_view key) noexcept;

    // Which notes or controllers a curve is for.
    enum class CurveScopeMode : int32_t
    {
        All = 0,

        // Velocity only.
        WhiteKeys = 1,
        BlackKeys = 2,

        Range = 3,
        One = 4,
        List = 5,
    };

    constexpr size_t CurveScopeModeCount = 6;

    std::wstring_view CurveScopeModeKey(_In_ CurveScopeMode mode) noexcept;
    std::optional<CurveScopeMode> CurveScopeModeFromKey(_In_ std::wstring_view key) noexcept;

    // The black keys of a piano, by pitch class: C sharp, E flat, F sharp, A flat and B flat.
    bool IsBlackKeyNote(_In_ uint8_t note) noexcept;

    struct CurveScope
    {
        CurveScopeMode Mode{ CurveScopeMode::All };

        // Both ends included. A note number for velocity and a controller number for control change.
        uint8_t Lowest{ 0 };
        uint8_t Highest{ 127 };
        uint8_t One{ 60 };
        std::array<bool, 128> List{};

        bool Covers(_In_ uint8_t number) const noexcept;

        bool operator==(CurveScope const&) const noexcept = default;
    };

    constexpr size_t MaximumResponseCurves = 8;
    constexpr size_t MaximumCurveNameLength = 40;

    struct ResponseCurveEntry
    {
        // Empty shows as "Curve 1", "Curve 2" and so on.
        std::wstring Name{};
        CurveScope Applies{};
        std::vector<midiapp::CurvePoint> Points = midiapp::StraightCurve();
    };

    // Every curve ready to run. Made when a route is built, never on the way of a message.
    struct CompiledResponseCurves
    {
        size_t Count{ 0 };
        std::array<CurveScope, MaximumResponseCurves> Scopes{};
        std::array<midiapp::CompiledCurve, MaximumResponseCurves> Curves{};
    };

    struct ResponseCurveSettings
    {
        CurveReshape Reshape{ CurveReshape::Velocity };

        // The first curve that covers a message is the one used. A message none of them covers
        // goes on as it is. Always at least one.
        std::vector<ResponseCurveEntry> Curves{ ResponseCurveEntry{} };

        // Set when a route is built. It is a copy of what is above, kept out of the file, the
        // signature and every comparison: the step works without it, only more slowly.
        std::shared_ptr<CompiledResponseCurves const> Compiled{};
    };

    // A step that is just dropped on the canvas: one straight curve for everything, so nothing
    // changes until the person draws.
    ResponseCurveSettings DefaultResponseCurveSettings();

    // Makes any settings usable: at least one curve and no more than the most, points repaired,
    // names trimmed, scopes put in order, and a scope the reshape can't use made into "everything".
    // Pressure keeps one curve for everything, since key pressure and channel pressure have no
    // number to tell curves apart.
    void NormalizeResponseCurveSettings(_Inout_ ResponseCurveSettings& settings);

    // True when every curve gives back what it is given, so the step does nothing.
    bool ResponseCurveChangesNothing(_In_ ResponseCurveSettings const& settings) noexcept;

    std::shared_ptr<CompiledResponseCurves const> CompileResponseCurves(_In_ ResponseCurveSettings const& settings);

    // Runs one message. Always lets it go on: the step only rewrites a value. Called on the
    // service callback thread for every message: no allocation when compiled, no locks, nothing
    // that throws.
    void ApplyResponseCurves(
        _In_ ResponseCurveSettings const& settings,
        _Inout_updates_(wordCount) uint32_t* words,
        _In_ uint8_t wordCount) noexcept;

    // Percent values in the file have up to four decimal places, which is a millionth of full
    // scale: the finest a curve keeps. The file keeps where each point is and, for a handle, how far
    // it is from its point.
    void ResponseCurveToJson(_In_ ResponseCurveSettings const& settings, _In_ json::JsonObject const& object);

    // Anything missing or out of range takes the default, and the result is always usable.
    ResponseCurveSettings ResponseCurveFromJson(_In_ json::JsonObject const& object) noexcept;

    std::wstring ResponseCurveSignature(_In_ ResponseCurveSettings const& settings);
}
