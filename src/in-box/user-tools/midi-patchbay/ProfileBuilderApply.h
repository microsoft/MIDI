// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What Apply to patch does with a MIDI-CI Profile Builder plan: a MIDI-CI responder that answers
// for the instrument, and the steps that move each control to the number apps expect, on the
// instrument's own connections. Pure, so the unit tests compile it exactly as it ships.
//
// The steps the Builder looks after are the ones in a single line right next to the
// instrument: on the way in, a MIDI-CI responder, a control change filter, a control change map
// and an RPN and NRPN transform; on the way out, a control change map and an RPN and NRPN
// transform. Apply changes those, adds the ones it needs, and never removes a step.

#include "PatchDocument.h"
#include "MidiCiProfileBuilder.h"

#include <functional>
#include <string>
#include <vector>

namespace midipatchbay
{
    // By block id. Empty where there's none.
    struct BuilderSteps
    {
        // The connection into the instrument and the one out of it, for the group.
        std::wstring InConnectionId{};
        std::wstring OutConnectionId{};

        std::wstring Responder{};
        std::wstring ToFilter{};
        std::wstring ToMap{};
        std::wstring ToParameters{};
        std::wstring FromMap{};
        std::wstring FromParameters{};
    };

    // The node a line into (or out of) an instrument starts (or ends) at: the connection's far
    // end, followed back through each step that has only that one way in (or out). A step with
    // more than one is where it stops.
    std::wstring LineOrigin(
        _In_ PatchDocument const& patch,
        _In_ PatchConnection const& connection,
        _In_ bool into);

    // group is counted from 0. With an origin, only the lines that start at that node count,
    // which is how a MIDI-CI proxy's own steps are found. Without one, lines from a MIDI-CI proxy
    // are left out.
    BuilderSteps FindBuilderSteps(
        _In_ PatchDocument const& patch,
        _In_ std::wstring const& instrumentId,
        _In_ uint8_t group,
        _In_ std::wstring const& origin = {});

    // The MIDI-CI proxy that stands in for the instrument on the group, or null.
    PatchEndpoint const* FindCiProxy(
        _In_ PatchDocument const& patch,
        _In_ std::wstring const& instrumentId,
        _In_ uint8_t group) noexcept;

    struct CiProxyRouteCheck
    {
        // There's a line from the proxy to the instrument's group and one back.
        bool Found{ false };

        // Nothing on either line is muted or bypassed.
        bool Running{ false };

        // What the steps on both lines do. A change to any of them changes it.
        uint64_t Signature{ 0 };
    };

    CiProxyRouteCheck CheckCiProxyRoutes(_In_ PatchDocument const& patch, _In_ PatchEndpoint const& proxy) noexcept;

    // The routes those steps make now. Rows the Builder can't show, such as an RPN row that
    // matches any bank, are left out.
    void ReadBuilderRoutes(
        _In_ PatchDocument const& patch,
        _In_ BuilderSteps const& steps,
        _Out_ midiapp::ci::builder::DirectionPlan& fromInstrument,
        _Out_ midiapp::ci::builder::DirectionPlan& toInstrument);

    enum class BuilderStepChange : uint8_t
    {
        Added,
        Updated,

        // Set back to a step that changes nothing, because the plan doesn't need it now.
        Reset,
    };

    struct BuilderStepNote
    {
        BlockKind Kind{ BlockKind::CiResponder };
        midiapp::ci::builder::Direction Way{ midiapp::ci::builder::Direction::ToInstrument };
        BuilderStepChange Change{ BuilderStepChange::Added };
        std::wstring BlockId{};
    };

    enum class BuilderApplyStatus : uint8_t
    {
        Applied,
        NoInstrument,

        // Nothing goes into the instrument for the group, so there's nowhere for the responder.
        NotConnectedIn,

        // The plan changes what the instrument sends, and nothing comes out of it for the group.
        NotConnectedOut,

        StepLimit,
        ConnectionLimit,

        // The responder has no file and no name could be made for one.
        NoFileName,

        // The patch has as many MIDI-CI proxies, or endpoints, as it can hold.
        ProxyLimit,
    };

    struct BuilderApplyResult
    {
        BuilderApplyStatus Status{ BuilderApplyStatus::NotConnectedIn };
        std::wstring ResponderId{};

        // The responder's file, which the host writes the plan's document to.
        std::wstring FileName{};

        // Only what changes. Steps that already do what the plan needs aren't listed.
        std::vector<BuilderStepNote> Steps{};

        // With a MIDI-CI proxy: its node, and whether Apply added it.
        std::wstring ProxyId{};
        bool ProxyAdded{ false };
    };

    // A responder the Builder adds answers as the Patchbay MIDI-CI proxy, with Microsoft's
    // identity rather than the instrument maker's.
    CiResponderSettings BuilderResponderSettings(_In_ std::wstring const& fileName);

    // Changes the patch only when it returns Applied. newFileName names the responder's file
    // when the responder has none.
    BuilderApplyResult ApplyBuilderPlan(
        _Inout_ PatchDocument& patch,
        _In_ std::wstring const& instrumentId,
        _In_ midiapp::ci::builder::ApplyPlan const& plan,
        _In_ std::function<std::wstring()> const& newFileName);

    // The managed way: a MIDI-CI proxy that apps use in place of the instrument, with a line to
    // the instrument's group and one back, and the mapping steps on them. No responder step. The
    // proxy is added when the instrument has none for the group. proxyName is the name apps see
    // a new one by. Changes the patch only when it returns Applied.
    BuilderApplyResult ApplyBuilderProxyPlan(
        _Inout_ PatchDocument& patch,
        _In_ std::wstring const& instrumentId,
        _In_ midiapp::ci::builder::ApplyPlan const& plan,
        _In_ std::wstring const& proxyName,
        _In_ std::function<std::wstring()> const& newFileName);
}