// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include "ProfileBuilderTests.h"
#include "TestMessages.h"

#include "MidiAppJson.h"
#include "MidiCiDocument.h"
#include "MidiCiProfileBuilder.h"
#include "ProfileBuilderApply.h"

#include <MidiDefs.h>

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace midipatchbay;
using namespace patchbaytests;
using namespace midiapp::ci::builder;

namespace
{
    namespace files = ::midiapp::ci;
    namespace json = ::winrt::Windows::Data::Json;

    TextSource const NoText{};

    Controller Rpn(uint8_t bank, uint8_t index) { return Controller{ ControllerKind::Registered, bank, index }; }
    Controller Nrpn(uint8_t bank, uint8_t index) { return Controller{ ControllerKind::Assignable, bank, index }; }

    ControlRow& StandardRow(Draft& draft, uint8_t number)
    {
        auto found = std::find_if(draft.Rows.begin(), draft.Rows.end(), [number](ControlRow const& row)
        {
            return row.Standard && row.Inner == ControlChange(number);
        });

        VERIFY_IS_TRUE(found != draft.Rows.end());
        return *found;
    }

    ControlRow const* FindRowFor(Draft const& draft, Direction way, Controller const& inner)
    {
        for (auto const& row : draft.Rows)
        {
            if (row.Way == way && row.Inner == inner)
            {
                return &row;
            }
        }

        return nullptr;
    }

    // Every standard function checked and found.
    Draft CheckedDraft()
    {
        auto draft = NewDraft(L"Synth", 0, 0);

        for (auto& row : draft.Rows)
        {
            row.Answer = Response::Confirmed;
        }

        return draft;
    }

    ControlRow& Add(Draft& draft, Direction way, Controller const& outer, Controller const& inner)
    {
        auto* row = AddRow(draft, way, outer);
        VERIFY_IS_NOT_NULL(row);
        row->Inner = inner;
        return *row;
    }

    bool HasProblem(CheckResult const& check, ProblemKind kind)
    {
        return std::any_of(check.Problems.begin(), check.Problems.end(), [kind](Problem const& problem)
        {
            return problem.Kind == kind;
        });
    }

    LearnResult Feed(LearnMatcher& matcher, Message const& message)
    {
        return matcher.Feed(std::span<uint32_t const>{ message.Words.data(), message.Count });
    }

    bool HeldBack(CheckResult const& check, uint8_t number)
    {
        return std::find(check.HeldBack.begin(), check.HeldBack.end(), number) != check.HeldBack.end();
    }

    // The controller list the document carries, as JSON objects.
    std::vector<json::JsonObject> ListEntries(files::CiDocument const& document)
    {
        std::vector<json::JsonObject> entries{};

        for (auto const& resource : document.Resources)
        {
            if (resource.Name != ControllerListResource)
            {
                continue;
            }

            json::JsonValue value{ nullptr };
            VERIFY_IS_TRUE(midiapp::TryParseJsonValue(winrt::to_hstring(resource.Json), value));
            VERIFY_IS_TRUE(value.ValueType() == json::JsonValueType::Array);

            for (auto const& item : value.GetArray())
            {
                entries.push_back(item.GetObject());
            }
        }

        return entries;
    }

    std::optional<json::JsonObject> EntryTitled(std::vector<json::JsonObject> const& entries, std::wstring_view title)
    {
        for (auto const& entry : entries)
        {
            if (entry.GetNamedString(L"title", L"") == title)
            {
                return entry;
            }
        }

        return std::nullopt;
    }

    files::CiDocument RoundTrip(files::CiDocument const& document)
    {
        std::string bytes{};
        std::vector<files::CiFileProblem> problems{};
        VERIFY_IS_TRUE(files::WriteCiDocument(document, bytes, problems));

        auto read = files::ReadCiDocument(bytes, problems);
        VERIFY_IS_TRUE(read.has_value());
        VERIFY_IS_TRUE(problems.empty());
        return *read;
    }

    // ---- Patches --------------------------------------------------------------------------

    void AddEndpoint(PatchDocument& patch, std::wstring const& id, double x)
    {
        PatchEndpoint endpoint{};
        endpoint.Id = id;
        endpoint.DisplayName = id;
        endpoint.CanvasX = x;
        endpoint.CanvasY = 0;
        patch.Endpoints.push_back(endpoint);
    }

    void Link(PatchDocument& patch, std::wstring const& id, std::wstring const& from, std::wstring const& to, int32_t toGroup = AllGroups)
    {
        PatchConnection link{};
        link.Id = id;
        link.SourceId = from;
        link.DestinationId = to;
        link.DestinationGroupIndex = toGroup;
        patch.Connections.push_back(link);
    }

    // An app endpoint wired to a synth and back.
    PatchDocument SynthPatch(bool in = true, bool out = true)
    {
        PatchDocument patch{};
        AddEndpoint(patch, L"app", 0);
        AddEndpoint(patch, L"synth", 600);

        if (in) Link(patch, L"in", L"app", L"synth");
        if (out) Link(patch, L"out", L"synth", L"app");

        return patch;
    }

    // The steps between two nodes, following the only way out of each.
    std::vector<PatchBlock const*> Chain(PatchDocument const& patch, std::wstring const& from, std::wstring const& to)
    {
        std::vector<PatchBlock const*> blocks{};
        auto at = from;

        for (size_t guard = 0; guard < 16; guard++)
        {
            PatchConnection const* next{ nullptr };
            for (auto const& connection : patch.Connections)
            {
                if (connection.SourceId == at)
                {
                    VERIFY_IS_NULL(next);
                    next = &connection;
                }
            }

            VERIFY_IS_NOT_NULL(next);
            if (next->DestinationId == to)
            {
                return blocks;
            }

            auto const* block = patch.FindBlock(next->DestinationId);
            VERIFY_IS_NOT_NULL(block);
            blocks.push_back(block);
            at = block->Id;
        }

        VERIFY_FAIL(L"The chain doesn't reach its end.");
        return blocks;
    }

    // A plan that moves modulation to CC 3, can't do portamento control, and changes RPNs and
    // NRPNs both ways, plus a knob on CC 20 that apps should see as CC 74.
    ApplyPlan BusyPlan()
    {
        auto draft = CheckedDraft();
        StandardRow(draft, 1).Outer = ControlChange(3);
        StandardRow(draft, 84).Answer = Response::NotAvailable;
        Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(74));
        Add(draft, Direction::FromInstrument, Nrpn(0, 71), Rpn(0, 7));
        Add(draft, Direction::ToInstrument, Nrpn(1, 2), Rpn(0, 2));

        auto plan = MakeApplyPlan(draft, files::CiDocument{}, false, L"Synth", NoText);
        VERIFY_IS_TRUE(plan.has_value());
        return *plan;
    }

    std::wstring SynthFile() { return L"Synth.midici"; }

    bool SamePlan(DirectionPlan const& first, DirectionPlan const& second)
    {
        if (first.ControlMap != second.ControlMap || first.KeepOut != second.KeepOut ||
            first.Parameters.size() != second.Parameters.size())
        {
            return false;
        }

        for (size_t i = 0; i < first.Parameters.size(); i++)
        {
            if (!(first.Parameters[i].From == second.Parameters[i].From) || !(first.Parameters[i].To == second.Parameters[i].To))
            {
                return false;
            }
        }

        return true;
    }
}

void ProfileBuilderTests::TheCatalogFollowsAppendixA()
{
    VERIFY_ARE_EQUAL(static_cast<size_t>(31), StandardCcs().size());

    // A function with a reset value.
    VERIFY_IS_TRUE(CcCatalog(1).Role == CcRole::Standard);
    VERIFY_IS_TRUE(CcCatalog(1).Reset == CcReset::Value);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, CcCatalog(1).ResetValue);

    VERIFY_IS_TRUE(CcCatalog(8).Reset == CcReset::Value);
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, CcCatalog(8).ResetValue);
    VERIFY_IS_TRUE(CcCatalog(11).Reset == CcReset::Value);
    VERIFY_ARE_EQUAL(uint8_t{ 127 }, CcCatalog(11).ResetValue);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, CcCatalog(64).ResetValue);

    // Volume, pan, the sound controllers and the effect depths aren't reset.
    for (uint8_t const number : std::initializer_list<uint8_t>{ 7, 10, 70, 74, 78, 91, 95 })
    {
        VERIFY_IS_TRUE(CcCatalog(number).Role == CcRole::Standard);
        VERIFY_IS_TRUE(CcCatalog(number).Reset == CcReset::DoNotSet);
    }

    // The low halves follow their function, including its reset.
    VERIFY_IS_TRUE(CcCatalog(33).Role == CcRole::Fine);
    VERIFY_IS_TRUE(CcCatalog(39).Role == CcRole::Fine);
    VERIFY_IS_TRUE(CcCatalog(39).Reset == CcReset::DoNotSet);
    VERIFY_ARE_EQUAL(uint8_t{ 127 }, CcCatalog(43).ResetValue);
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, CcCatalog(40).ResetValue);

    for (uint8_t const number : std::initializer_list<uint8_t>{ 0, 6, 32, 38, 88, 96, 97, 98, 99, 100, 101, 120, 121, 127 })
    {
        VERIFY_IS_TRUE(CcCatalog(number).Role == CcRole::Protocol);
    }

    VERIFY_ARE_EQUAL(uint8_t{ 127 }, CcCatalog(101).ResetValue);

    // Numbers the profile doesn't give a function, and the low half of one of them.
    for (uint8_t const number : std::initializer_list<uint8_t>{ 3, 9, 14, 16, 20, 35, 79, 85, 102, 119 })
    {
        VERIFY_IS_TRUE(CcCatalog(number).Role == CcRole::Free);
    }

    VERIFY_IS_TRUE(CcCatalog(3).Reset == CcReset::DeviceSpecific);
}

void ProfileBuilderTests::WideValuesKeepTheTopAndTheCenter()
{
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, WidenValue(127, 7, 32));
    VERIFY_ARE_EQUAL(0x80000000u, WidenValue(64, 7, 32));
    VERIFY_ARE_EQUAL(0u, WidenValue(0, 7, 32));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, WidenValue(16383, 14, 32));
    VERIFY_ARE_EQUAL(0x80000000u, WidenValue(8192, 14, 32));

    // Below the center, it's a plain shift.
    VERIFY_ARE_EQUAL(0x40000000u, WidenValue(32, 7, 32));

    // Never narrowed.
    VERIFY_ARE_EQUAL(100u, WidenValue(100, 32, 7));
}

void ProfileBuilderTests::AnUncheckedFunctionMeansNoClaim()
{
    auto draft = NewDraft(L"Synth", 0, 0);
    VERIFY_ARE_EQUAL(StandardCcs().size(), draft.Rows.size());

    auto check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_ARE_EQUAL(static_cast<size_t>(31), check.StandardNotChecked);
    VERIFY_IS_TRUE(check.Allowed == Claim::None);
    VERIFY_IS_TRUE(check.Effective == Claim::None);

    draft = CheckedDraft();
    StandardRow(draft, 95).Answer = Response::NotChecked;

    check = Check(draft, false);
    VERIFY_ARE_EQUAL(static_cast<size_t>(1), check.StandardNotChecked);
    VERIFY_IS_TRUE(check.Allowed == Claim::None);

    // A standard row can't be removed, so it can't be left out that way.
    VERIFY_IS_FALSE(RemoveRow(draft, StandardRow(draft, 95).Id));
}

void ProfileBuilderTests::EveryFunctionPresentIsAFullClaim()
{
    auto draft = CheckedDraft();

    auto check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_ARE_EQUAL(static_cast<size_t>(31), check.StandardConfirmed);
    VERIFY_IS_TRUE(check.Allowed == Claim::Full);
    VERIFY_IS_TRUE(check.Effective == Claim::Full);
    VERIFY_IS_TRUE(check.HeldBack.empty());

    // The player can ask for less than the checks allow, never more.
    draft.Wanted = Claim::Partial;
    VERIFY_IS_TRUE(Check(draft, false).Effective == Claim::Partial);

    draft.Wanted = Claim::None;
    VERIFY_IS_TRUE(Check(draft, false).Effective == Claim::None);
}

void ProfileBuilderTests::AnAbsentFunctionIsAPartialClaim()
{
    auto draft = CheckedDraft();
    StandardRow(draft, 1).Answer = Response::NotAvailable;

    auto const check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_ARE_EQUAL(static_cast<size_t>(1), check.StandardNotAvailable);
    VERIFY_IS_TRUE(check.Allowed == Claim::Partial);

    // Wanted is Full, but the checks cap it.
    VERIFY_IS_TRUE(check.Effective == Claim::Partial);

    // What the synth can't do is held back, with its low half.
    VERIFY_IS_TRUE(HeldBack(check, 1));
    VERIFY_IS_TRUE(HeldBack(check, 33));

    auto const to = PlanDirection(draft, Direction::ToInstrument);
    VERIFY_IS_TRUE(to.KeepOut[1]);
    VERIFY_IS_TRUE(to.KeepOut[33]);
    VERIFY_IS_FALSE(to.KeepOut[2]);
    VERIFY_IS_FALSE(to.HasControlMap());
}

void ProfileBuilderTests::AClashMeansNoClaim()
{
    // Apps send brightness and the synth hears it as resonance, which apps also send.
    auto draft = CheckedDraft();
    StandardRow(draft, 74).Outer = ControlChange(71);

    auto check = Check(draft, false);
    VERIFY_IS_TRUE(HasProblem(check, ProblemKind::SharedInput));
    VERIFY_IS_TRUE(check.Problems[0].Number == ControlChange(71));
    VERIFY_IS_TRUE(check.Problems[0].RowId == StandardRow(draft, 74).Id);
    VERIFY_IS_TRUE(check.Allowed == Claim::None);
    VERIFY_IS_FALSE(check.CanApply());
    VERIFY_IS_FALSE(MakeApplyPlan(draft, files::CiDocument{}, false, L"Synth", NoText).has_value());

    // Two knobs that apps would receive as the same control.
    draft = CheckedDraft();
    Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(21));
    Add(draft, Direction::FromInstrument, ControlChange(21), ControlChange(21));

    check = Check(draft, false);
    VERIFY_IS_TRUE(HasProblem(check, ProblemKind::SharedInput));
    VERIFY_IS_TRUE(check.Allowed == Claim::None);
}

void ProfileBuilderTests::AStandardFunctionHasToArriveAsAControlChange()
{
    auto draft = CheckedDraft();
    StandardRow(draft, 74).Outer = Nrpn(0, 74);

    auto check = Check(draft, false);
    VERIFY_IS_TRUE(HasProblem(check, ProblemKind::StandardNotControlChange));
    VERIFY_IS_TRUE(check.Allowed == Claim::None);

    // A per-note controller isn't a control change either, even with the same number.
    draft = CheckedDraft();
    StandardRow(draft, 74).Outer = Controller{ ControllerKind::PerNoteAssignable, 0, 74 };

    check = Check(draft, false);
    VERIFY_IS_TRUE(HasProblem(check, ProblemKind::StandardNotControlChange));
    VERIFY_IS_TRUE(check.Allowed == Claim::None);

    // Once it's marked as missing, where it would have gone doesn't matter.
    StandardRow(draft, 74).Answer = Response::NotAvailable;
    check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_IS_TRUE(check.Allowed == Claim::Partial);
}

void ProfileBuilderTests::TheRowsThatCantWorkAreReported()
{
    struct Case
    {
        ProblemKind Expected;
        Direction Way;
        Controller Outer;
        Controller Inner;
    };

    Case const cases[]
    {
        { ProblemKind::ProtocolNumber, Direction::FromInstrument, ControlChange(6), ControlChange(6) },
        { ProblemKind::ProtocolNumber, Direction::FromInstrument, ControlChange(20), ControlChange(120) },
        { ProblemKind::FineNumber, Direction::FromInstrument, ControlChange(33), ControlChange(33) },
        { ProblemKind::MixedKinds, Direction::FromInstrument, ControlChange(20), Rpn(0, 1) },
        { ProblemKind::MixedKinds, Direction::FromInstrument, Controller{ ControllerKind::PerNoteAssignable, 0, 74 }, ControlChange(74) },
        { ProblemKind::PerNoteChanged, Direction::FromInstrument, Controller{ ControllerKind::PerNoteAssignable, 0, 5 }, Controller{ ControllerKind::PerNoteAssignable, 0, 6 } },
        { ProblemKind::StandardNumberTaken, Direction::ToInstrument, ControlChange(20), ControlChange(74) },
    };

    for (auto const& item : cases)
    {
        auto draft = CheckedDraft();
        Add(draft, item.Way, item.Outer, item.Inner);

        auto const check = Check(draft, false);
        VERIFY_IS_TRUE(HasProblem(check, item.Expected));
        VERIFY_IS_TRUE(check.Allowed == Claim::None);
    }

    // The same knob listed twice.
    auto draft = CheckedDraft();
    Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(21));
    Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(22));
    VERIFY_IS_TRUE(HasProblem(Check(draft, false), ProblemKind::DuplicateInput));

    // More RPN and NRPN changes than one step holds.
    draft = CheckedDraft();
    for (uint8_t index = 0; index <= MaximumParameterSteps; index++)
    {
        Add(draft, Direction::FromInstrument, Nrpn(1, index), Rpn(1, index));
    }

    VERIFY_IS_TRUE(HasProblem(Check(draft, false), ProblemKind::TooManyParameters));

    // A knob on a free number, an RPN that becomes an NRPN and an unchanged per-note controller
    // are all fine.
    draft = CheckedDraft();
    Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(21));
    Add(draft, Direction::FromInstrument, Rpn(0, 7), Nrpn(0, 7));
    Add(draft, Direction::FromInstrument, Controller{ ControllerKind::PerNoteRegistered, 0, 3 }, Controller{ ControllerKind::PerNoteRegistered, 0, 3 });

    auto const check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_IS_TRUE(check.Allowed == Claim::Full);
}

void ProfileBuilderTests::CapturedRowsWaitToBeAccepted()
{
    auto draft = CheckedDraft();
    auto& captured = Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(6));
    captured.Source = RowSource::Captured;
    captured.Title = L"Captured knob";

    auto const check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_ARE_EQUAL(static_cast<size_t>(1), check.Captured);
    VERIFY_IS_TRUE(check.Allowed == Claim::Full);

    VERIFY_IS_TRUE(PlanDirection(draft, Direction::FromInstrument).IsEmpty());

    auto const document = ToCiDocument(draft, check, files::CiDocument{}, L"Synth", NoText);
    VERIFY_IS_FALSE(EntryTitled(ListEntries(document), L"Captured knob").has_value());
}

void ProfileBuilderTests::OtherProgramsBlockTheClaimUnlessItCanPause()
{
    auto draft = CheckedDraft();
    draft.CheckedProgram = uint8_t{ 5 };
    draft.OtherProgramsDiffer = true;

    auto check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_IS_TRUE(check.ProgramBlocksClaim);
    VERIFY_IS_TRUE(check.Allowed == Claim::None);

    // Still applied, without the claim.
    auto plan = MakeApplyPlan(draft, files::CiDocument{}, false, L"Synth", NoText);
    VERIFY_IS_TRUE(plan.has_value());
    VERIFY_IS_TRUE(plan->Effective == Claim::None);
    VERIFY_IS_FALSE(plan->PauseOnOtherPrograms);
    VERIFY_IS_TRUE(plan->Document.Profiles.empty());

    check = Check(draft, true);
    VERIFY_IS_FALSE(check.ProgramBlocksClaim);
    VERIFY_IS_TRUE(check.Allowed == Claim::Full);

    plan = MakeApplyPlan(draft, files::CiDocument{}, true, L"Synth", NoText);
    VERIFY_IS_TRUE(plan.has_value());
    VERIFY_IS_TRUE(plan->Effective == Claim::Full);
    VERIFY_ARE_EQUAL(LevelFull, plan->Level);
    VERIFY_IS_TRUE(plan->PauseOnOtherPrograms);
    VERIFY_IS_TRUE(plan->CheckedProgram == std::optional<uint8_t>{ static_cast<uint8_t>(5) });
}

void ProfileBuilderTests::AMovedFunctionTakesItsLowHalfAndHoldsBackTheNumber()
{
    // The synth has modulation on CC 3.
    auto draft = CheckedDraft();
    StandardRow(draft, 1).Outer = ControlChange(3);
    Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(1));
    Add(draft, Direction::FromInstrument, Nrpn(0, 71), Rpn(0, 7));
    Add(draft, Direction::ToInstrument, Nrpn(1, 2), Rpn(0, 2));

    auto const check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_ARE_EQUAL(static_cast<size_t>(1), check.StandardMoved);
    VERIFY_IS_TRUE(check.Allowed == Claim::Full);

    auto const to = PlanDirection(draft, Direction::ToInstrument);
    VERIFY_ARE_EQUAL(3, static_cast<int>(to.ControlMap[1]));
    VERIFY_ARE_EQUAL(35, static_cast<int>(to.ControlMap[33]));
    VERIFY_ARE_EQUAL(-1, static_cast<int>(to.ControlMap[2]));

    // Only modulation reaches CC 3 now, so what apps send on CC 3 is held back.
    VERIFY_IS_TRUE(to.KeepOut[3]);
    VERIFY_IS_TRUE(to.KeepOut[35]);
    VERIFY_IS_FALSE(to.KeepOut[1]);
    VERIFY_IS_TRUE(HeldBack(check, 3));

    VERIFY_ARE_EQUAL(static_cast<size_t>(1), to.Parameters.size());
    VERIFY_IS_TRUE(to.Parameters[0].From == Rpn(0, 2));
    VERIFY_IS_TRUE(to.Parameters[0].To == Nrpn(1, 2));

    auto const from = PlanDirection(draft, Direction::FromInstrument);
    VERIFY_ARE_EQUAL(1, static_cast<int>(from.ControlMap[20]));
    VERIFY_IS_FALSE(from.HasKeepOut());
    VERIFY_ARE_EQUAL(static_cast<size_t>(1), from.Parameters.size());
    VERIFY_IS_TRUE(from.Parameters[0].From == Nrpn(0, 71));
    VERIFY_IS_TRUE(from.Parameters[0].To == Rpn(0, 7));
}

void ProfileBuilderTests::LearnKeepsMidi2Resolution()
{
    LearnMatcher matcher{};
    matcher.Arm(0, 0);

    auto result = Feed(matcher, Midi2(0, 0xB, 0, 74, 0, 0x12345678));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::Control);
    VERIFY_IS_TRUE(result.Number == ControlChange(74));
    VERIFY_ARE_EQUAL(0x12345678u, result.Value);
    VERIFY_ARE_EQUAL(uint8_t{ 32 }, result.Bits);

    result = Feed(matcher, Midi1(0, 0xB, 0, 74, 100));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::Control);
    VERIFY_IS_TRUE(result.Number == ControlChange(74));
    VERIFY_ARE_EQUAL(100u, result.Value);
    VERIFY_ARE_EQUAL(uint8_t{ 7 }, result.Bits);

    // MIDI 2.0 RPNs and NRPNs, absolute and relative.
    result = Feed(matcher, Midi2(0, 0x2, 0, 0, 7, 0x80000001));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::Control);
    VERIFY_IS_TRUE(result.Number == Rpn(0, 7));
    VERIFY_ARE_EQUAL(0x80000001u, result.Value);
    VERIFY_ARE_EQUAL(uint8_t{ 32 }, result.Bits);
    VERIFY_IS_FALSE(result.Relative);

    result = Feed(matcher, Midi2(0, 0x3, 0, 1, 2, 0xFFFFFFFF));
    VERIFY_IS_TRUE(result.Number == Nrpn(1, 2));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, result.Value);
    VERIFY_IS_FALSE(result.Relative);

    result = Feed(matcher, Midi2(0, 0x4, 0, 0, 7, 0xFFFFFFFF));
    VERIFY_IS_TRUE(result.Number == Rpn(0, 7));
    VERIFY_IS_TRUE(result.Relative);

    result = Feed(matcher, Midi2(0, 0x5, 0, 1, 2, 1));
    VERIFY_IS_TRUE(result.Number == Nrpn(1, 2));
    VERIFY_IS_TRUE(result.Relative);

    // Bank select and data entry aren't controls.
    VERIFY_IS_TRUE(Feed(matcher, Midi2(0, 0xB, 0, 0, 0, 5)).Outcome == LearnOutcome::None);
    VERIFY_IS_TRUE(Feed(matcher, Midi2(0, 0xB, 0, 6, 0, 5)).Outcome == LearnOutcome::None);
    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0xB, 0, 0, 5)).Outcome == LearnOutcome::None);
    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0xB, 0, 121, 0)).Outcome == LearnOutcome::None);

    // Nor are notes.
    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0x9, 0, 60, 100)).Outcome == LearnOutcome::None);
    VERIFY_IS_TRUE(Feed(matcher, Midi2(0, 0x9, 0, 60, 0, 0xFFFF0000)).Outcome == LearnOutcome::None);
}

void ProfileBuilderTests::LearnPutsMidi1ParametersBackTogether()
{
    LearnMatcher matcher{};
    matcher.Arm(0, 0);

    // Data entry with nothing selected isn't a control.
    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0xB, 0, 6, 64)).Outcome == LearnOutcome::None);

    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0xB, 0, 101, 0)).Outcome == LearnOutcome::None);
    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0xB, 0, 100, 7)).Outcome == LearnOutcome::None);

    auto result = Feed(matcher, Midi1(0, 0xB, 0, 6, 64));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::Control);
    VERIFY_IS_TRUE(result.Number == Rpn(0, 7));
    VERIFY_ARE_EQUAL(8192u, result.Value);
    VERIFY_ARE_EQUAL(uint8_t{ 14 }, result.Bits);

    result = Feed(matcher, Midi1(0, 0xB, 0, 38, 1));
    VERIFY_IS_TRUE(result.Number == Rpn(0, 7));
    VERIFY_ARE_EQUAL(8193u, result.Value);
    VERIFY_ARE_EQUAL(uint8_t{ 14 }, result.Bits);

    Feed(matcher, Midi1(0, 0xB, 0, 99, 1));
    Feed(matcher, Midi1(0, 0xB, 0, 98, 2));
    Feed(matcher, Midi1(0, 0xB, 0, 6, 127));
    result = Feed(matcher, Midi1(0, 0xB, 0, 38, 127));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::Control);
    VERIFY_IS_TRUE(result.Number == Nrpn(1, 2));
    VERIFY_ARE_EQUAL(16383u, result.Value);

    // The null parameter selects nothing.
    Feed(matcher, Midi1(0, 0xB, 0, 101, 127));
    Feed(matcher, Midi1(0, 0xB, 0, 100, 127));
    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0xB, 0, 6, 10)).Outcome == LearnOutcome::None);

    // A selection on one channel isn't used on another.
    matcher.Arm(0, 2);
    Feed(matcher, Midi1(0, 0xB, 3, 101, 0));
    Feed(matcher, Midi1(0, 0xB, 3, 100, 7));
    VERIFY_IS_TRUE(Feed(matcher, Midi1(0, 0xB, 2, 6, 10)).Outcome == LearnOutcome::None);
}

void ProfileBuilderTests::LearnNeverTakesAPerNoteControllerForAControlChange()
{
    LearnMatcher matcher{};
    matcher.Arm(0, 0);

    // Per-note controller 74 on middle C.
    auto result = Feed(matcher, Midi2(0, 0x1, 0, 60, 74, 0x40000000));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::Control);
    VERIFY_IS_TRUE(result.Number.Kind == ControllerKind::PerNoteAssignable);
    VERIFY_ARE_EQUAL(uint8_t{ 74 }, result.Number.Index);
    VERIFY_IS_FALSE(result.Number == ControlChange(74));
    VERIFY_ARE_EQUAL(0x40000000u, result.Value);

    // Per-note controllers use the whole byte.
    result = Feed(matcher, Midi2(0, 0x0, 0, 60, 200, 1));
    VERIFY_IS_TRUE(result.Number.Kind == ControllerKind::PerNoteRegistered);
    VERIFY_ARE_EQUAL(uint8_t{ 200 }, result.Number.Index);

    // Learned onto a standard function, it can't stand in for the control change.
    auto draft = CheckedDraft();
    StandardRow(draft, 74).Outer = Controller{ ControllerKind::PerNoteAssignable, 0, 74 };
    VERIFY_IS_TRUE(Check(draft, false).Allowed == Claim::None);

    // And Try a value has nothing to send without a note.
    VERIFY_IS_TRUE(TestMessage(Controller{ ControllerKind::PerNoteAssignable, 0, 74 }, 0, 0, 1, true).empty());
}

void ProfileBuilderTests::LearnSaysWhenItHearsAnotherChannelOrAProgram()
{
    LearnMatcher matcher{};
    matcher.Arm(1, 2);

    auto result = Feed(matcher, Midi1(1, 0xB, 3, 74, 1));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::OtherChannel);
    VERIFY_ARE_EQUAL(uint8_t{ 3 }, result.Channel);

    result = Feed(matcher, Midi2(0, 0xB, 2, 74, 0, 1));
    VERIFY_IS_TRUE(result.Outcome == LearnOutcome::OtherChannel);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, result.Group);

    VERIFY_IS_TRUE(Feed(matcher, Midi1(1, 0xB, 2, 74, 1)).Outcome == LearnOutcome::Control);

    VERIFY_IS_TRUE(Feed(matcher, Midi1(1, 0xC, 2, 5, 0)).Outcome == LearnOutcome::ProgramChange);
    VERIFY_IS_TRUE(Feed(matcher, Midi2(1, 0xC, 2, 0, 0, 0x05000000)).Outcome == LearnOutcome::ProgramChange);

    // A program change for someone else is nothing to mention.
    VERIFY_IS_TRUE(Feed(matcher, Midi1(1, 0xC, 4, 5, 0)).Outcome == LearnOutcome::None);
}

void ProfileBuilderTests::TryAValueSendsWhatTheControllerNeeds()
{
    auto words = TestMessage(ControlChange(74), 0, 0, 0xFFFFFFFF, true);
    VERIFY_ARE_EQUAL(static_cast<size_t>(2), words.size());
    VERIFY_ARE_EQUAL(0x40B04A00u, words[0]);
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, words[1]);

    words = TestMessage(Rpn(0, 7), 1, 2, 0x80000000, true);
    VERIFY_ARE_EQUAL(static_cast<size_t>(2), words.size());
    VERIFY_ARE_EQUAL(0x41220007u, words[0]);

    words = TestMessage(Nrpn(1, 2), 0, 0, 5, true);
    VERIFY_ARE_EQUAL(0x40300102u, words[0]);

    // MIDI 1.0 control changes are clipped to seven bits.
    words = TestMessage(ControlChange(74), 0, 0, 300, false);
    VERIFY_ARE_EQUAL(static_cast<size_t>(1), words.size());
    VERIFY_ARE_EQUAL(0x20B04A7Fu, words[0]);

    // A MIDI 1.0 NRPN selects, sets both halves, then selects the null parameter.
    words = TestMessage(Nrpn(1, 2), 0, 0, 8193, false);
    std::vector<uint32_t> const expected{ 0x20B06301, 0x20B06202, 0x20B00640, 0x20B02601, 0x20B0657F, 0x20B0647F };
    VERIFY_IS_TRUE(words == expected);

    // Learn reads what Try a value sends.
    LearnMatcher matcher{};
    matcher.Arm(0, 0);
    LearnResult last{};
    for (auto const word : TestMessage(Rpn(0, 7), 0, 0, 8193, false))
    {
        auto const result = matcher.Feed(std::span<uint32_t const>{ &word, 1 });
        if (result.Outcome == LearnOutcome::Control)
        {
            last = result;
        }
    }

    VERIFY_IS_TRUE(last.Number == Rpn(0, 7));
    VERIFY_ARE_EQUAL(8193u, last.Value);

    VERIFY_ARE_EQUAL(127u, TestValueMaximum(ControlChange(1), false));
    VERIFY_ARE_EQUAL(16383u, TestValueMaximum(Rpn(0, 7), false));
    VERIFY_ARE_EQUAL(0xFFFFFFFFu, TestValueMaximum(ControlChange(1), true));
    VERIFY_ARE_EQUAL(0u, TestValueMaximum(Controller{ ControllerKind::PerNoteRegistered, 0, 1 }, true));
}

void ProfileBuilderTests::TheMidiCiFileRoundTrips()
{
    auto draft = CheckedDraft();
    StandardRow(draft, 84).Answer = Response::NotAvailable;
    StandardRow(draft, 1).Outer = ControlChange(3);
    Add(draft, Direction::FromInstrument, ControlChange(20), ControlChange(74)).Title = L"Cutoff knob";
    Add(draft, Direction::FromInstrument, Nrpn(0, 71), Nrpn(0, 71));
    Add(draft, Direction::ToInstrument, ControlChange(22), ControlChange(21)).Title = L"Drive";

    auto const check = Check(draft, false);
    VERIFY_IS_TRUE(check.Problems.empty());
    VERIFY_IS_TRUE(check.Effective == Claim::Partial);

    auto const document = RoundTrip(ToCiDocument(draft, check, files::CiDocument{}, L"Synth", NoText));

    VERIFY_ARE_EQUAL(static_cast<size_t>(1), document.Profiles.size());
    auto const& profile = document.Profiles[0];
    VERIFY_IS_TRUE((profile.Id == std::array<uint8_t, 5>{ 0x7E, 0x21, 0x00, 0x01, LevelPartial }));
    VERIFY_IS_TRUE(profile.Target == files::CiProfileTarget::Channel);
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, profile.Channel);
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, profile.ChannelCount);
    VERIFY_IS_TRUE(profile.Name == std::optional<std::wstring>{ L"Synth" });

    // M2-117 counts channels from 1, and a control's reset value is widened to 32 bits.
    auto const entries = ListEntries(document);
    auto const knob = EntryTitled(entries, L"Cutoff knob");
    VERIFY_IS_TRUE(knob.has_value());
    VERIFY_ARE_EQUAL(1.0, knob->GetNamedNumber(L"channel"));
    VERIFY_IS_TRUE(knob->GetNamedString(L"ctrlType") == L"cc");
    VERIFY_IS_TRUE(knob->GetNamedString(L"transmit") == L"absolute");
    VERIFY_IS_TRUE(knob->GetNamedString(L"recognize") == L"none");

    auto const expression = EntryTitled(entries, L"CiBuilderCcName11");
    VERIFY_IS_TRUE(expression.has_value());
    VERIFY_ARE_EQUAL(4294967295.0, expression->GetNamedNumber(L"default"));
    VERIFY_IS_TRUE(expression->GetNamedString(L"recognize") == L"absolute");

    auto const balance = EntryTitled(entries, L"CiBuilderCcName8");
    VERIFY_ARE_EQUAL(2147483648.0, balance->GetNamedNumber(L"default"));

    // No reset value, no default.
    VERIFY_IS_FALSE(EntryTitled(entries, L"CiBuilderCcName7")->HasKey(L"default"));

    // What the synth can't do isn't listed.
    VERIFY_IS_FALSE(EntryTitled(entries, L"CiBuilderCcName84").has_value());

    auto const nrpn = std::find_if(entries.begin(), entries.end(), [](json::JsonObject const& entry)
    {
        return entry.GetNamedString(L"ctrlType", L"") == L"nrpn";
    });
    VERIFY_IS_TRUE(nrpn != entries.end());
    VERIFY_ARE_EQUAL(2u, nrpn->GetNamedArray(L"ctrlIndex").Size());
    VERIFY_ARE_EQUAL(71.0, nrpn->GetNamedArray(L"ctrlIndex").GetNumberAt(1));

    // The file only has the numbers apps see.
    auto read = FromCiDocument(document, L"Synth", 0, 0, nullptr, nullptr);
    VERIFY_IS_TRUE(read.Wanted == Claim::Partial);
    VERIFY_IS_TRUE(StandardRow(read, 1).Answer == Response::Confirmed);
    VERIFY_IS_TRUE(StandardRow(read, 84).Answer == Response::NotAvailable);

    auto const* readKnob = FindRowFor(read, Direction::FromInstrument, ControlChange(74));
    VERIFY_IS_NOT_NULL(readKnob);
    VERIFY_IS_TRUE(readKnob->Title == L"Cutoff knob");
    VERIFY_IS_TRUE(readKnob->Outer == ControlChange(74));
    VERIFY_IS_NOT_NULL(FindRowFor(read, Direction::FromInstrument, Nrpn(0, 71)));
    VERIFY_IS_NOT_NULL(FindRowFor(read, Direction::ToInstrument, ControlChange(21)));

    // With the routes in place, the instrument's numbers come back too.
    auto const from = PlanDirection(draft, Direction::FromInstrument);
    auto const to = PlanDirection(draft, Direction::ToInstrument);
    read = FromCiDocument(document, L"Synth", 0, 0, &from, &to);

    VERIFY_IS_TRUE(FindRowFor(read, Direction::FromInstrument, ControlChange(74))->Outer == ControlChange(20));
    VERIFY_IS_TRUE(FindRowFor(read, Direction::ToInstrument, ControlChange(21))->Outer == ControlChange(22));
    VERIFY_IS_TRUE(StandardRow(read, 1).Outer == ControlChange(3));
    VERIFY_IS_TRUE(StandardRow(read, 84).Answer == Response::NotAvailable);

    auto const again = Check(read, false);
    VERIFY_IS_TRUE(again.Problems.empty());
    VERIFY_IS_TRUE(again.Effective == Claim::Partial);
    VERIFY_IS_TRUE(SamePlan(to, PlanDirection(read, Direction::ToInstrument)));
    VERIFY_IS_TRUE(SamePlan(from, PlanDirection(read, Direction::FromInstrument)));

    // A level 01 claim reads back as every function present.
    draft = CheckedDraft();
    auto const full = RoundTrip(ToCiDocument(draft, Check(draft, false), files::CiDocument{}, L"Synth", NoText));
    VERIFY_ARE_EQUAL(LevelFull, full.Profiles[0].Id[4]);

    read = FromCiDocument(full, L"Synth", 0, 0, nullptr, nullptr);
    VERIFY_IS_TRUE(read.Wanted == Claim::Full);
    VERIFY_IS_TRUE(Check(read, false).Effective == Claim::Full);
}

void ProfileBuilderTests::TheMidiCiFileKeepsWhatTheDraftDoesntOwn()
{
    files::CiDocument existing{};

    // The same profile on another channel, and another profile on this one.
    files::CiProfile elsewhere{};
    elsewhere.Id = { 0x7E, 0x21, 0x00, 0x01, LevelFull };
    elsewhere.Target = files::CiProfileTarget::Channel;
    elsewhere.Channel = 5;
    existing.Profiles.push_back(elsewhere);

    files::CiProfile other{};
    other.Id = { 0x7E, 0x40, 0x00, 0x01, 0x01 };
    other.Target = files::CiProfileTarget::Channel;
    other.Channel = 0;
    existing.Profiles.push_back(other);

    // This channel's old profile is replaced.
    files::CiProfile old{};
    old.Id = { 0x7E, 0x21, 0x00, 0x01, LevelPartial };
    old.Target = files::CiProfileTarget::Channel;
    old.Channel = 0;
    existing.Profiles.push_back(old);

    existing.DeviceInfo = files::CiDeviceInfo{ "Maker", "Family", "Model", "1.0" };

    files::CiResource extra{};
    extra.Name = "X-Patches";
    extra.Json = "[1,2,3]";
    existing.Resources.push_back(extra);

    files::CiResource list{};
    list.Name = ControllerListResource;
    list.Json = R"([{"title":"Other channel","ctrlType":"cc","channel":6,"ctrlIndex":[20]},)"
        R"({"title":"Old entry","ctrlType":"cc","channel":1,"ctrlIndex":[21]}])";
    existing.Resources.push_back(list);

    auto const draft = CheckedDraft();
    auto const document = RoundTrip(ToCiDocument(draft, Check(draft, false), existing, L"Synth", NoText));

    VERIFY_ARE_EQUAL(static_cast<size_t>(3), document.Profiles.size());
    auto const count = [&document](std::array<uint8_t, 5> const& id, uint8_t channel)
    {
        return std::count_if(document.Profiles.begin(), document.Profiles.end(), [&](files::CiProfile const& profile)
        {
            return profile.Id == id && profile.Channel == channel;
        });
    };

    VERIFY_ARE_EQUAL(static_cast<ptrdiff_t>(1), count(elsewhere.Id, 5));
    VERIFY_ARE_EQUAL(static_cast<ptrdiff_t>(1), count(other.Id, 0));
    VERIFY_ARE_EQUAL(static_cast<ptrdiff_t>(0), count(old.Id, 0));
    VERIFY_ARE_EQUAL(static_cast<ptrdiff_t>(1), count({ 0x7E, 0x21, 0x00, 0x01, LevelFull }, 0));

    VERIFY_IS_TRUE(document.DeviceInfo.has_value());
    VERIFY_IS_TRUE(document.DeviceInfo->Manufacturer == "Maker");
    VERIFY_IS_TRUE(std::any_of(document.Resources.begin(), document.Resources.end(), [](files::CiResource const& resource)
    {
        return resource.Name == "X-Patches" && resource.Json == "[1,2,3]";
    }));

    auto const entries = ListEntries(document);
    VERIFY_IS_TRUE(EntryTitled(entries, L"Other channel").has_value());
    VERIFY_IS_FALSE(EntryTitled(entries, L"Old entry").has_value());

    // A long instrument name is clipped to what the file allows.
    std::wstring const longName(100, L'a');
    auto const clipped = ToCiDocument(draft, Check(draft, false), files::CiDocument{}, longName, NoText);
    VERIFY_ARE_EQUAL(MaximumTitleLength, clipped.Profiles[0].Name->size());
}

void ProfileBuilderTests::TheProxyPublishesOnlyItsChannelsControls()
{
    files::CiDocument document{};
    document.Resources.push_back({ ControllerListResource, "other", R"([{"channel":16}])" });
    document.Resources.push_back({ ControllerListResource, "", R"([
        {"channel":1,"title":"Another synth","ctrlType":"cc","ctrlIndex":[74]},
        {"channel":16,"title":"Knob","ctrlType":"cc","ctrlIndex":[74],"recognize":"none"},
        {"channel":16,"title":"Cutoff","ctrlType":"cc","ctrlIndex":[74],"transmit":"none","default":4294967295},
        null,{"channel":"16"}])" });

    auto const list = json::JsonArray::Parse(winrt::hstring{ ControllerListForChannel(document, 15) });
    VERIFY_ARE_EQUAL(2u, list.Size());
    VERIFY_IS_TRUE(list.GetObjectAt(0).GetNamedString(L"title") == L"Knob");
    VERIFY_IS_TRUE(list.GetObjectAt(0).GetNamedString(L"recognize") == L"none");
    VERIFY_IS_TRUE(list.GetObjectAt(1).GetNamedString(L"title") == L"Cutoff");
    VERIFY_ARE_EQUAL(4294967295.0, list.GetObjectAt(1).GetNamedNumber(L"default"));
    VERIFY_IS_TRUE(ControllerListForChannel(document, 1).empty());
    document.Resources.clear();
    VERIFY_IS_TRUE(ControllerListForChannel(document, 15).empty());
}

void ProfileBuilderTests::NoClaimTakesTheProfileOffTheChannel()
{
    auto draft = CheckedDraft();
    auto const claimed = ToCiDocument(draft, Check(draft, false), files::CiDocument{}, L"Synth", NoText);
    VERIFY_ARE_EQUAL(static_cast<size_t>(1), claimed.Profiles.size());

    // Don't claim: the controls stay listed, but apps aren't told the profile is there.
    draft.Wanted = Claim::None;
    auto const unclaimed = RoundTrip(ToCiDocument(draft, Check(draft, false), claimed, L"Synth", NoText));
    VERIFY_IS_TRUE(unclaimed.Profiles.empty());
    VERIFY_IS_FALSE(ListEntries(unclaimed).empty());

    VERIFY_IS_TRUE(FromCiDocument(unclaimed, L"Synth", 0, 0, nullptr, nullptr).Wanted == Claim::None);

    // Nothing checked yet: nothing to write.
    auto const fresh = NewDraft(L"Synth", 0, 0);
    auto const empty = ToCiDocument(fresh, Check(fresh, false), files::CiDocument{}, L"Synth", NoText);
    VERIFY_IS_TRUE(empty.Profiles.empty());
    VERIFY_IS_TRUE(empty.Resources.empty());

    // And an empty file opens as a fresh draft that wants the full claim.
    auto const opened = FromCiDocument(files::CiDocument{}, L"Synth", 0, 0, nullptr, nullptr);
    VERIFY_IS_TRUE(opened.Wanted == Claim::Full);
    VERIFY_ARE_EQUAL(static_cast<size_t>(31), Check(opened, false).StandardNotChecked);
}

void ProfileBuilderTests::ApplyAddsTheStepsInOrder()
{
    auto patch = SynthPatch();
    auto const plan = BusyPlan();
    VERIFY_IS_TRUE(plan.Effective == Claim::Partial);
    VERIFY_ARE_EQUAL(LevelPartial, plan.Level);

    auto const result = ApplyBuilderPlan(patch, L"synth", plan, SynthFile);
    VERIFY_IS_TRUE(result.Status == BuilderApplyStatus::Applied);
    VERIFY_IS_TRUE(result.FileName == L"Synth.midici");
    VERIFY_ARE_EQUAL(static_cast<size_t>(6), result.Steps.size());
    VERIFY_IS_TRUE(std::all_of(result.Steps.begin(), result.Steps.end(), [](BuilderStepNote const& note)
    {
        return note.Change == BuilderStepChange::Added;
    }));

    auto const in = Chain(patch, L"app", L"synth");
    VERIFY_ARE_EQUAL(static_cast<size_t>(4), in.size());
    VERIFY_IS_TRUE(in[0]->Kind == BlockKind::CiResponder);
    VERIFY_IS_TRUE(in[1]->Kind == BlockKind::ControlChangeFilter);
    VERIFY_IS_TRUE(in[2]->Kind == BlockKind::ControlChangeMap);
    VERIFY_IS_TRUE(in[3]->Kind == BlockKind::ParameterTransform);

    auto const out = Chain(patch, L"synth", L"app");
    VERIFY_ARE_EQUAL(static_cast<size_t>(2), out.size());
    VERIFY_IS_TRUE(out[0]->Kind == BlockKind::ControlChangeMap);
    VERIFY_IS_TRUE(out[1]->Kind == BlockKind::ParameterTransform);

    // The responder answers as the Patchbay MIDI-CI proxy.
    auto const& responder = in[0]->Settings.CiResponder;
    VERIFY_IS_TRUE(in[0]->Id == result.ResponderId);
    VERIFY_IS_TRUE((responder.Manufacturer == std::array<uint8_t, 3>{ 0x00, 0x00, 0x41 }));
    VERIFY_ARE_EQUAL(uint16_t{ MIDI_DEVICE_FAMILY_WINDOWS_11 }, responder.Family);
    VERIFY_ARE_EQUAL(uint16_t{ 11 }, responder.Family);
    VERIFY_ARE_EQUAL(uint16_t{ 7 }, responder.Model);
    VERIFY_ARE_EQUAL(uint16_t{ MIDI_DEVICE_FAMILY_MODEL_NUMBER_PATCHBAY_MIDI_CI_PROXY }, responder.Model);
    VERIFY_IS_TRUE(responder.FileName == L"Synth.midici");

    auto const steps = FindBuilderSteps(patch, L"synth", 0);
    VERIFY_IS_TRUE(steps.Responder == result.ResponderId);
    VERIFY_IS_TRUE(steps.InConnectionId == L"in" || !steps.InConnectionId.empty());
    VERIFY_IS_FALSE(steps.ToFilter.empty());
    VERIFY_IS_FALSE(steps.ToMap.empty());
    VERIFY_IS_FALSE(steps.ToParameters.empty());
    VERIFY_IS_FALSE(steps.FromMap.empty());
    VERIFY_IS_FALSE(steps.FromParameters.empty());

    // What's in the patch reads back as the plan.
    DirectionPlan from{};
    DirectionPlan to{};
    ReadBuilderRoutes(patch, steps, from, to);
    VERIFY_IS_TRUE(SamePlan(plan.FromInstrument, from));
    VERIFY_IS_TRUE(SamePlan(plan.ToInstrument, to));
}

void ProfileBuilderTests::ApplyingTwiceChangesNothing()
{
    auto patch = SynthPatch();
    auto const plan = BusyPlan();
    VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", plan, SynthFile).Status == BuilderApplyStatus::Applied);

    auto const blocks = patch.Blocks.size();
    auto const connections = patch.Connections.size();

    auto const again = ApplyBuilderPlan(patch, L"synth", plan, SynthFile);
    VERIFY_IS_TRUE(again.Status == BuilderApplyStatus::Applied);
    VERIFY_IS_TRUE(again.Steps.empty());
    VERIFY_ARE_EQUAL(blocks, patch.Blocks.size());
    VERIFY_ARE_EQUAL(connections, patch.Connections.size());
}

void ProfileBuilderTests::ApplyResetsStepsItNoLongerNeeds()
{
    auto patch = SynthPatch();
    VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", BusyPlan(), SynthFile).Status == BuilderApplyStatus::Applied);
    auto const blocks = patch.Blocks.size();

    // Everything where it belongs: none of the steps has anything to do, but none is removed.
    auto const plain = MakeApplyPlan(CheckedDraft(), files::CiDocument{}, false, L"Synth", NoText);
    VERIFY_IS_TRUE(plain.has_value());
    VERIFY_IS_TRUE(plain->ToInstrument.IsEmpty());
    VERIFY_IS_TRUE(plain->FromInstrument.IsEmpty());

    auto result = ApplyBuilderPlan(patch, L"synth", *plain, SynthFile);
    VERIFY_IS_TRUE(result.Status == BuilderApplyStatus::Applied);
    VERIFY_ARE_EQUAL(static_cast<size_t>(5), result.Steps.size());
    VERIFY_IS_TRUE(std::all_of(result.Steps.begin(), result.Steps.end(), [](BuilderStepNote const& note)
    {
        return note.Change == BuilderStepChange::Reset;
    }));
    VERIFY_ARE_EQUAL(blocks, patch.Blocks.size());

    DirectionPlan from{};
    DirectionPlan to{};
    ReadBuilderRoutes(patch, FindBuilderSteps(patch, L"synth", 0), from, to);
    VERIFY_IS_TRUE(from.IsEmpty());
    VERIFY_IS_TRUE(to.IsEmpty());

    // A step someone bypassed is turned back on when the plan needs it again.
    auto const steps = FindBuilderSteps(patch, L"synth", 0);
    patch.FindBlock(steps.ToMap)->Bypassed = true;

    result = ApplyBuilderPlan(patch, L"synth", BusyPlan(), SynthFile);
    VERIFY_IS_TRUE(result.Status == BuilderApplyStatus::Applied);
    VERIFY_IS_FALSE(patch.FindBlock(steps.ToMap)->Bypassed);
    VERIFY_ARE_EQUAL(blocks, patch.Blocks.size());
}

void ProfileBuilderTests::ApplyKeepsAnExistingResponder()
{
    auto patch = SynthPatch();

    // A responder someone already set up, between the app and the synth.
    PatchBlock responder{};
    responder.Id = L"mine";
    responder.Kind = BlockKind::CiResponder;
    responder.Settings = DefaultBlockSettings(BlockKind::CiResponder);
    responder.Settings.CiResponder.FileName = L"Mine.midici";
    responder.Bypassed = true;
    patch.Blocks.push_back(responder);
    patch.FindConnection(L"in")->DestinationId = L"mine";
    Link(patch, L"in2", L"mine", L"synth");

    bool asked{ false };
    auto const name = [&asked]() { asked = true; return std::wstring{ L"Synth.midici" }; };

    auto const result = ApplyBuilderPlan(patch, L"synth", BusyPlan(), name);
    VERIFY_IS_TRUE(result.Status == BuilderApplyStatus::Applied);
    VERIFY_IS_FALSE(asked);
    VERIFY_IS_TRUE(result.ResponderId == L"mine");
    VERIFY_IS_TRUE(result.FileName == L"Mine.midici");

    // Its identity is the person's choice, so it's kept. Bypassed, it couldn't answer.
    auto const* kept = patch.FindBlock(L"mine");
    VERIFY_IS_TRUE((kept->Settings.CiResponder.Manufacturer == std::array<uint8_t, 3>{ 0x7D, 0x00, 0x00 }));
    VERIFY_IS_FALSE(kept->Bypassed);
    VERIFY_ARE_EQUAL(static_cast<ptrdiff_t>(1), std::count_if(patch.Blocks.begin(), patch.Blocks.end(), [](PatchBlock const& block)
    {
        return block.Kind == BlockKind::CiResponder;
    }));

    auto const in = Chain(patch, L"app", L"synth");
    VERIFY_IS_TRUE(in[0]->Id == L"mine");
}

void ProfileBuilderTests::ApplyLeavesThePatchAloneWhenItCant()
{
    auto const plan = BusyPlan();

    auto const unchanged = [](PatchDocument const& before, PatchDocument const& after)
    {
        return before.Blocks.size() == after.Blocks.size() && before.Connections.size() == after.Connections.size();
    };

    {
        auto patch = SynthPatch();
        auto const before = patch;
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"missing", plan, SynthFile).Status == BuilderApplyStatus::NoInstrument);
        VERIFY_IS_TRUE(unchanged(before, patch));
    }

    {
        auto patch = SynthPatch();
        patch.FindEndpoint(L"synth")->Osc.emplace();
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", plan, SynthFile).Status == BuilderApplyStatus::NoInstrument);
    }

    {
        // Nothing goes in, or only on another group.
        auto patch = SynthPatch(false, true);
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", plan, SynthFile).Status == BuilderApplyStatus::NotConnectedIn);

        Link(patch, L"in", L"app", L"synth", 1);
        auto const before = patch;
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", plan, SynthFile).Status == BuilderApplyStatus::NotConnectedIn);
        VERIFY_IS_TRUE(unchanged(before, patch));
    }

    {
        // The plan changes what the synth sends, and nothing comes out of it.
        auto patch = SynthPatch(true, false);
        auto const before = patch;
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", plan, SynthFile).Status == BuilderApplyStatus::NotConnectedOut);
        VERIFY_IS_TRUE(unchanged(before, patch));

        // A plan for the way in only doesn't need a way out.
        auto draft = CheckedDraft();
        StandardRow(draft, 1).Outer = ControlChange(3);
        auto const inOnly = MakeApplyPlan(draft, files::CiDocument{}, false, L"Synth", NoText);
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", *inOnly, SynthFile).Status == BuilderApplyStatus::Applied);
    }

    {
        auto patch = SynthPatch();
        auto const before = patch;
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", plan, []() { return std::wstring{ L"bad/name.midici" }; }).Status == BuilderApplyStatus::NoFileName);
        VERIFY_IS_TRUE(ApplyBuilderPlan(patch, L"synth", plan, nullptr).Status == BuilderApplyStatus::NoFileName);
        VERIFY_IS_TRUE(unchanged(before, patch));
    }
}

namespace
{
    PatchEndpoint const& OnlyProxy(PatchDocument const& patch)
    {
        PatchEndpoint const* found{ nullptr };

        for (auto const& endpoint : patch.Endpoints)
        {
            if (endpoint.IsCiProxy())
            {
                VERIFY_IS_NULL(found);
                found = &endpoint;
            }
        }

        VERIFY_IS_NOT_NULL(found);
        return *found;
    }
}

void ProfileBuilderTests::ProxyApplyPutsTheStepsBetweenTheProxyAndTheInstrument()
{
    auto patch = SynthPatch();
    auto const plan = BusyPlan();

    auto const result = ApplyBuilderProxyPlan(patch, L"synth", plan, L"synth (MIDI-CI)", SynthFile);
    VERIFY_IS_TRUE(result.Status == BuilderApplyStatus::Applied);
    VERIFY_IS_TRUE(result.ProxyAdded);
    VERIFY_IS_TRUE(result.FileName == L"Synth.midici");
    VERIFY_IS_TRUE(result.ResponderId.empty());

    auto const& proxy = OnlyProxy(patch);
    VERIFY_IS_TRUE(proxy.Id == result.ProxyId);
    VERIFY_IS_TRUE(proxy.DisplayName == L"synth (MIDI-CI)");
    VERIFY_IS_TRUE(proxy.IsHosted());
    VERIFY_IS_TRUE(proxy.CiProxy->InstrumentId == L"synth");
    VERIFY_ARE_EQUAL(uint8_t{ 0 }, proxy.CiProxy->Group);
    VERIFY_ARE_EQUAL(plan.Channel, proxy.CiProxy->Channel);
    VERIFY_ARE_EQUAL(plan.Level, proxy.CiProxy->Level);
    VERIFY_IS_TRUE(proxy.CiProxy->FileName == L"Synth.midici");
    VERIFY_IS_TRUE(proxy.CiProxy->Wanted);
    VERIFY_IS_TRUE(FindCiProxy(patch, L"synth", 0) == &proxy);

    // No responder step: the proxy answers for itself.
    VERIFY_IS_TRUE(std::none_of(patch.Blocks.begin(), patch.Blocks.end(), [](PatchBlock const& block)
    {
        return block.Kind == BlockKind::CiResponder;
    }));

    // The app's own line to the instrument is left as it was.
    VERIFY_ARE_EQUAL(static_cast<size_t>(0), Chain(patch, L"app", L"synth").size());
    VERIFY_IS_TRUE(FindBuilderSteps(patch, L"synth", 0).ToFilter.empty());

    auto const steps = FindBuilderSteps(patch, L"synth", 0, proxy.Id);
    VERIFY_IS_TRUE(steps.Responder.empty());
    VERIFY_IS_FALSE(steps.ToFilter.empty());
    VERIFY_IS_FALSE(steps.ToMap.empty());
    VERIFY_IS_FALSE(steps.ToParameters.empty());
    VERIFY_IS_FALSE(steps.FromMap.empty());
    VERIFY_IS_FALSE(steps.FromParameters.empty());

    DirectionPlan from{};
    DirectionPlan to{};
    ReadBuilderRoutes(patch, steps, from, to);
    VERIFY_IS_TRUE(SamePlan(plan.FromInstrument, from));
    VERIFY_IS_TRUE(SamePlan(plan.ToInstrument, to));

    auto const check = CheckCiProxyRoutes(patch, proxy);
    VERIFY_IS_TRUE(check.Found);
    VERIFY_IS_TRUE(check.Running);
    VERIFY_ARE_EQUAL(proxy.CiProxy->MappingSignature, check.Signature);
}

void ProfileBuilderTests::ProxyApplyingTwiceChangesNothing()
{
    auto patch = SynthPatch();
    auto const plan = BusyPlan();
    VERIFY_IS_TRUE(ApplyBuilderProxyPlan(patch, L"synth", plan, L"proxy", SynthFile).Status == BuilderApplyStatus::Applied);

    auto const endpoints = patch.Endpoints.size();
    auto const blocks = patch.Blocks.size();
    auto const connections = patch.Connections.size();
    auto const signature = OnlyProxy(patch).CiProxy->MappingSignature;

    auto const again = ApplyBuilderProxyPlan(patch, L"synth", plan, L"proxy", SynthFile);
    VERIFY_IS_TRUE(again.Status == BuilderApplyStatus::Applied);
    VERIFY_IS_FALSE(again.ProxyAdded);
    VERIFY_IS_TRUE(again.Steps.empty());
    VERIFY_ARE_EQUAL(endpoints, patch.Endpoints.size());
    VERIFY_ARE_EQUAL(blocks, patch.Blocks.size());
    VERIFY_ARE_EQUAL(connections, patch.Connections.size());
    VERIFY_ARE_EQUAL(signature, OnlyProxy(patch).CiProxy->MappingSignature);
}

void ProfileBuilderTests::AProxyIsReadyOnlyWhileItsStepsRunUnchanged()
{
    auto patch = SynthPatch();
    VERIFY_IS_TRUE(ApplyBuilderProxyPlan(patch, L"synth", BusyPlan(), L"proxy", SynthFile).Status == BuilderApplyStatus::Applied);

    auto const proxyId = OnlyProxy(patch).Id;
    auto const applied = OnlyProxy(patch).CiProxy->MappingSignature;
    auto const steps = FindBuilderSteps(patch, L"synth", 0, proxyId);

    // A bypassed step.
    {
        auto copy = patch;
        copy.FindBlock(steps.ToMap)->Bypassed = true;
        auto const check = CheckCiProxyRoutes(copy, OnlyProxy(copy));
        VERIFY_IS_TRUE(check.Found);
        VERIFY_IS_FALSE(check.Running);
    }

    // A muted line.
    {
        auto copy = patch;
        for (auto& connection : copy.Connections)
        {
            if (connection.SourceId == proxyId)
            {
                connection.Muted = true;
            }
        }

        VERIFY_IS_FALSE(CheckCiProxyRoutes(copy, OnlyProxy(copy)).Running);
    }

    // A step added to the line changes what the mapping does.
    {
        auto copy = patch;
        std::wstring next{};

        for (auto const& connection : copy.Connections)
        {
            if (connection.SourceId == proxyId)
            {
                next = connection.DestinationId;
            }
        }

        VERIFY_IS_FALSE(next.empty());

        PatchBlock extra{};
        extra.Id = L"extra";
        extra.Kind = BlockKind::Transpose;
        extra.Settings = DefaultBlockSettings(BlockKind::Transpose);
        copy.Blocks.push_back(extra);

        for (auto& connection : copy.Connections)
        {
            if (connection.SourceId == proxyId)
            {
                connection.DestinationId = L"extra";
            }
        }

        Link(copy, L"extra-link", L"extra", next);

        auto const check = CheckCiProxyRoutes(copy, OnlyProxy(copy));
        VERIFY_IS_TRUE(check.Found);
        VERIFY_IS_TRUE(check.Running);
        VERIFY_ARE_NOT_EQUAL(applied, check.Signature);
    }

    // Without the line back from the instrument, the routes aren't there.
    {
        auto copy = patch;
        std::erase_if(copy.Connections, [&proxyId](PatchConnection const& connection) { return connection.DestinationId == proxyId; });
        VERIFY_IS_FALSE(CheckCiProxyRoutes(copy, OnlyProxy(copy)).Found);
    }
}