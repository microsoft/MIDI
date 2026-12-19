// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include <windows.h>

#include "ProfileBuilderApply.h"
#include "PatchLayout.h"

#include <MidiDefs.h>

#include <algorithm>
#include <array>

namespace midipatchbay
{
    namespace
    {
        using midiapp::ci::builder::ApplyPlan;
        using midiapp::ci::builder::Controller;
        using midiapp::ci::builder::ControllerKind;
        using midiapp::ci::builder::Direction;
        using midiapp::ci::builder::DirectionPlan;
        using midiapp::ci::builder::ParameterStep;

        // Half a step's size on the canvas, the same as the main window uses when it drops one.
        constexpr double BlockHalfWidth = 104.0;
        constexpr double BlockHalfHeight = 38.0;

        constexpr int RankCount = 4;

        // The order the steps go in, on the way to the instrument: the responder first, so it
        // sees what apps send before anything changes it, then the filter, which works on the
        // numbers apps send, then the map, and the RPN and NRPN transform last.
        int RankOf(_In_ BlockKind kind) noexcept
        {
            switch (kind)
            {
            case BlockKind::CiResponder: return 0;
            case BlockKind::ControlChangeFilter: return 1;
            case BlockKind::ControlChangeMap: return 2;
            case BlockKind::ParameterTransform: return 3;
            default: return -1;
            }
        }

        bool CarriesGroup(_In_ int32_t groupIndex, _In_ uint8_t group) noexcept
        {
            return groupIndex == AllGroups || groupIndex == static_cast<int32_t>(group);
        }

        // The only connection into (or out of) a node, or null when there are none or several.
        PatchConnection const* OnlyConnection(
            _In_ PatchDocument const& patch,
            _In_ std::wstring const& nodeId,
            _In_ bool into) noexcept
        {
            PatchConnection const* found{ nullptr };

            for (auto const& connection : patch.Connections)
            {
                if ((into ? connection.DestinationId : connection.SourceId) == nodeId)
                {
                    if (found != nullptr)
                    {
                        return nullptr;
                    }

                    found = &connection;
                }
            }

            return found;
        }

        // More than any patch would chain, so a circle of steps can't hold a walk forever.
        constexpr size_t MaximumLineHops = 64;

        // A line into (or out of) an instrument, from the instrument's end: the connections and
        // the steps on it, and the node it starts (or ends) at.
        struct Line
        {
            std::wstring Origin{};
            std::vector<PatchConnection const*> Connections{};
            std::vector<PatchBlock const*> Blocks{};
        };

        Line WalkLine(_In_ PatchDocument const& patch, _In_ PatchConnection const& connection, _In_ bool into)
        {
            Line line{};
            line.Connections.push_back(&connection);

            auto node = into ? connection.SourceId : connection.DestinationId;

            for (size_t hops = 0; hops < MaximumLineHops; hops++)
            {
                auto const* block = patch.FindBlock(node);

                if (block == nullptr)
                {
                    break;
                }

                line.Blocks.push_back(block);

                auto const* next = OnlyConnection(patch, block->Id, into);

                if (next == nullptr)
                {
                    break;
                }

                line.Connections.push_back(next);
                node = into ? next->SourceId : next->DestinationId;
            }

            line.Origin = node;
            return line;
        }

        bool IsCiProxyNode(_In_ PatchDocument const& patch, _In_ std::wstring const& nodeId) noexcept
        {
            auto const* endpoint = patch.FindEndpoint(nodeId);
            return endpoint != nullptr && endpoint->IsCiProxy();
        }

        // The connection that carries the group into (or out of) the instrument. One that names
        // the group wins over one for every group, and a muted one is the last choice. With an
        // origin, only a line from it counts. Without one, a line from a MIDI-CI proxy doesn't.
        PatchConnection const* InstrumentConnection(
            _In_ PatchDocument const& patch,
            _In_ std::wstring const& instrumentId,
            _In_ uint8_t group,
            _In_ bool into,
            _In_ std::wstring const& origin)
        {
            PatchConnection const* best{ nullptr };
            int bestScore{ -1 };

            for (auto const& connection : patch.Connections)
            {
                auto const& end = into ? connection.DestinationId : connection.SourceId;
                auto const groupIndex = into ? connection.DestinationGroupIndex : connection.SourceGroupIndex;

                if (end != instrumentId || !CarriesGroup(groupIndex, group))
                {
                    continue;
                }

                auto const from = WalkLine(patch, connection, into).Origin;

                if (origin.empty() ? IsCiProxyNode(patch, from) : from != origin)
                {
                    continue;
                }

                auto const score = (connection.Muted ? 0 : 2) + (groupIndex == AllGroups ? 0 : 1);

                if (score > bestScore)
                {
                    best = &connection;
                    bestScore = score;
                }
            }

            return best;
        }

        // The Builder's steps in a single line next to the instrument, nearest first. Each kind
        // once, and only steps with one way in and one way out, so a step that's shared with
        // another route is never changed.
        struct Run
        {
            std::wstring Entry{};
            std::vector<PatchBlock const*> Blocks{};
        };

        Run WalkRun(
            _In_ PatchDocument const& patch,
            _In_ std::wstring const& instrumentId,
            _In_ uint8_t group,
            _In_ Direction way,
            _In_ std::wstring const& origin)
        {
            Run run{};

            auto const toInstrument = way == Direction::ToInstrument;
            auto const* connection = InstrumentConnection(patch, instrumentId, group, toInstrument, origin);

            if (connection == nullptr)
            {
                return run;
            }

            run.Entry = connection->Id;

            std::array<bool, RankCount> seen{};

            while (connection != nullptr)
            {
                auto const* block = patch.FindBlock(toInstrument ? connection->SourceId : connection->DestinationId);

                if (block == nullptr)
                {
                    break;
                }

                auto const rank = RankOf(block->Kind);

                // The responder and the filter belong on the way in only.
                if (rank < 0 || seen[static_cast<size_t>(rank)] || (!toInstrument && rank < 2))
                {
                    break;
                }

                if (OnlyConnection(patch, block->Id, true) == nullptr || OnlyConnection(patch, block->Id, false) == nullptr)
                {
                    break;
                }

                seen[static_cast<size_t>(rank)] = true;
                run.Blocks.push_back(block);

                connection = OnlyConnection(patch, block->Id, toInstrument);
            }

            return run;
        }

        PatchBlock const* RunBlock(_In_ Run const& run, _In_ BlockKind kind) noexcept
        {
            for (auto const* block : run.Blocks)
            {
                if (block->Kind == kind)
                {
                    return block;
                }
            }

            return nullptr;
        }

        ParameterKind ParameterKindOf(_In_ ControllerKind kind) noexcept
        {
            return kind == ControllerKind::Assignable ? ParameterKind::Assignable : ParameterKind::Registered;
        }

        void ReadMap(_In_ PatchBlock const* block, _Inout_ DirectionPlan& plan) noexcept
        {
            if (block == nullptr || block->Bypassed)
            {
                return;
            }

            for (size_t number = 0; number < plan.ControlMap.size() && number < block->Settings.Transform.ControlMap.size(); number++)
            {
                auto const target = block->Settings.Transform.ControlMap[number];
                plan.ControlMap[number] = target >= 0 && target <= 127 ? target : static_cast<int16_t>(-1);
            }
        }

        void ReadParameters(_In_ PatchBlock const* block, _Inout_ DirectionPlan& plan)
        {
            if (block == nullptr || block->Bypassed)
            {
                return;
            }

            for (auto const& row : block->Settings.ParameterTransform.Rows)
            {
                if (row.From.Kind == ParameterKind::Either || row.From.Bank < 0 || row.From.Index < 0 ||
                    row.From.Bank > 127 || row.From.Index > 127)
                {
                    continue;
                }

                ParameterStep step{};
                step.From.Kind = row.From.Kind == ParameterKind::Assignable ? ControllerKind::Assignable : ControllerKind::Registered;
                step.From.Bank = static_cast<uint8_t>(row.From.Bank);
                step.From.Index = static_cast<uint8_t>(row.From.Index);

                // A field the row leaves alone keeps what came in.
                step.To = step.From;

                if (row.ToKind != ParameterKind::Either)
                {
                    step.To.Kind = row.ToKind == ParameterKind::Assignable ? ControllerKind::Assignable : ControllerKind::Registered;
                }

                if (row.ToBank >= 0 && row.ToBank <= 127)
                {
                    step.To.Bank = static_cast<uint8_t>(row.ToBank);
                }

                if (row.ToIndex >= 0 && row.ToIndex <= 127)
                {
                    step.To.Index = static_cast<uint8_t>(row.ToIndex);
                }

                plan.Parameters.push_back(step);
            }
        }

        // What a step of this kind holds for the plan, or nothing when the plan doesn't need
        // one.
        std::optional<BlockSettings> WantedSettings(_In_ BlockKind kind, _In_ DirectionPlan const& plan)
        {
            auto settings = DefaultBlockSettings(kind);

            switch (kind)
            {
            case BlockKind::ControlChangeFilter:
                if (!plan.HasKeepOut())
                {
                    return std::nullopt;
                }

                settings.Values.Mode = ValueSetMode::List;
                settings.Values.Action = FilterAction::KeepOut;
                settings.Values.List = plan.KeepOut;
                return settings;

            case BlockKind::ControlChangeMap:
                if (!plan.HasControlMap())
                {
                    return std::nullopt;
                }

                settings.Transform.ControlMap = plan.ControlMap;
                return settings;

            case BlockKind::ParameterTransform:
                if (plan.Parameters.empty())
                {
                    return std::nullopt;
                }

                for (auto const& step : plan.Parameters)
                {
                    if (settings.ParameterTransform.Rows.size() >= MaximumParameterRows)
                    {
                        break;
                    }

                    ParameterMapRow row{};
                    row.From.Kind = ParameterKindOf(step.From.Kind);
                    row.From.Bank = step.From.Bank;
                    row.From.Index = step.From.Index;
                    row.ToKind = ParameterKindOf(step.To.Kind);
                    row.ToBank = step.To.Bank;
                    row.ToIndex = step.To.Index;

                    settings.ParameterTransform.Rows.push_back(row);
                }

                return settings;

            default:
                return std::nullopt;
            }
        }

        // Splits a connection with a new step, halfway between its two ends.
        std::wstring InsertStep(
            _Inout_ PatchDocument& patch,
            _In_ std::wstring const& connectionId,
            _In_ BlockKind kind,
            _In_ BlockSettings settings)
        {
            auto const* found = patch.FindConnection(connectionId);

            if (found == nullptr)
            {
                return {};
            }

            auto const original = *found;

            PatchBlock block{};
            block.Id = PatchDocument::NewId();
            block.Kind = kind;
            block.Settings = std::move(settings);

            auto const* sourceX = patch.NodeX(original.SourceId);
            auto const* sourceY = patch.NodeY(original.SourceId);
            auto const* destinationX = patch.NodeX(original.DestinationId);
            auto const* destinationY = patch.NodeY(original.DestinationId);

            if (sourceX != nullptr && sourceY != nullptr && destinationX != nullptr && destinationY != nullptr)
            {
                auto const sourceSize = EstimatedNodeSize(patch, original.SourceId);
                auto const middleX = (*sourceX + sourceSize.Width + *destinationX) / 2;
                auto const middleY = (*sourceY + *destinationY) / 2 + BlockHalfHeight;

                block.CanvasX = (std::max)(0.0, middleX - BlockHalfWidth);
                block.CanvasY = (std::max)(0.0, middleY - BlockHalfHeight);
            }

            // The first half keeps the link's id and its mute. The second half takes the group
            // the link was sending to.
            auto* first = patch.FindConnection(connectionId);
            first->DestinationId = block.Id;
            first->DestinationGroupIndex = AllGroups;

            PatchConnection second{};
            second.Id = PatchDocument::NewId();
            second.SourceId = block.Id;
            second.SourceGroupIndex = DefaultWayOf(kind);
            second.DestinationId = original.DestinationId;
            second.DestinationGroupIndex = original.DestinationGroupIndex;

            auto id = block.Id;

            patch.Blocks.push_back(std::move(block));
            patch.Connections.push_back(std::move(second));

            return id;
        }

        // Where a missing step of this rank goes: before the step farthest from the instrument
        // that should come after it, on the way in; before the nearest one, on the way out.
        // Otherwise next to the instrument on the way in, and after the last step on the way
        // out.
        std::wstring InsertionConnection(
            _In_ PatchDocument const& patch,
            _In_ Run const& run,
            _In_ int rank,
            _In_ Direction way)
        {
            if (way == Direction::ToInstrument)
            {
                for (auto block = run.Blocks.rbegin(); block != run.Blocks.rend(); ++block)
                {
                    if (RankOf((*block)->Kind) > rank)
                    {
                        auto const* into = OnlyConnection(patch, (*block)->Id, true);
                        return into == nullptr ? std::wstring{} : into->Id;
                    }
                }

                return run.Entry;
            }

            for (auto const* block : run.Blocks)
            {
                if (RankOf(block->Kind) > rank)
                {
                    auto const* into = OnlyConnection(patch, block->Id, true);
                    return into == nullptr ? std::wstring{} : into->Id;
                }
            }

            if (run.Blocks.empty())
            {
                return run.Entry;
            }

            auto const* out = OnlyConnection(patch, run.Blocks.back()->Id, false);
            return out == nullptr ? std::wstring{} : out->Id;
        }

        // Puts one kind of step in place. false when the patch is full.
        bool PlaceStep(
            _Inout_ PatchDocument& patch,
            _In_ std::wstring const& instrumentId,
            _In_ uint8_t group,
            _In_ Direction way,
            _In_ BlockKind kind,
            _In_ std::optional<BlockSettings> const& wanted,
            _In_ std::wstring const& origin,
            _Inout_ std::vector<BuilderStepNote>& notes)
        {
            auto const run = WalkRun(patch, instrumentId, group, way, origin);
            auto const* existing = RunBlock(run, kind);

            if (existing != nullptr)
            {
                auto settings = wanted.value_or(DefaultBlockSettings(kind));
                auto* block = patch.FindBlock(existing->Id);

                auto const same = BlockSettingsSignature(kind, settings) == BlockSettingsSignature(kind, block->Settings);

                // A bypassed step that has to do something is turned back on.
                auto const unbypass = wanted.has_value() && block->Bypassed;

                if (!same || unbypass)
                {
                    block->Settings = std::move(settings);

                    if (unbypass)
                    {
                        block->Bypassed = false;
                    }

                    notes.push_back(BuilderStepNote{ kind, way, wanted.has_value() ? BuilderStepChange::Updated : BuilderStepChange::Reset, block->Id });
                }

                return true;
            }

            if (!wanted.has_value())
            {
                return true;
            }

            if (patch.Blocks.size() >= MaximumBlocksPerPatch || patch.Connections.size() >= MaximumConnectionsPerPatch)
            {
                return false;
            }

            auto const connection = InsertionConnection(patch, run, RankOf(kind), way);
            auto id = connection.empty() ? std::wstring{} : InsertStep(patch, connection, kind, *wanted);

            if (id.empty())
            {
                return false;
            }

            notes.push_back(BuilderStepNote{ kind, way, BuilderStepChange::Added, std::move(id) });
            return true;
        }

        // The filter, map and RPN and NRPN steps on the line to the instrument, and the map and
        // RPN and NRPN steps on the line back when there is one. false when the patch is full.
        bool PlaceMappingSteps(
            _Inout_ PatchDocument& patch,
            _In_ std::wstring const& instrumentId,
            _In_ ApplyPlan const& plan,
            _In_ std::wstring const& origin,
            _Inout_ std::vector<BuilderStepNote>& notes)
        {
            struct Place
            {
                Direction Way;
                BlockKind Kind;
                DirectionPlan const* Plan;
            };

            Place const places[]
            {
                { Direction::ToInstrument, BlockKind::ControlChangeFilter, &plan.ToInstrument },
                { Direction::ToInstrument, BlockKind::ControlChangeMap, &plan.ToInstrument },
                { Direction::ToInstrument, BlockKind::ParameterTransform, &plan.ToInstrument },
                { Direction::FromInstrument, BlockKind::ControlChangeMap, &plan.FromInstrument },
                { Direction::FromInstrument, BlockKind::ParameterTransform, &plan.FromInstrument },
            };

            for (auto const& place : places)
            {
                if (place.Way == Direction::FromInstrument && InstrumentConnection(patch, instrumentId, plan.Group, false, origin) == nullptr)
                {
                    continue;
                }

                if (!PlaceStep(patch, instrumentId, plan.Group, place.Way, place.Kind, WantedSettings(place.Kind, *place.Plan), origin, notes))
                {
                    return false;
                }
            }

            return true;
        }

        // Where a new proxy goes: to the left of the instrument, level with it.
        constexpr double ProxyOffsetX = 520.0;
    }

    _Use_decl_annotations_
    std::wstring LineOrigin(PatchDocument const& patch, PatchConnection const& connection, bool into)
    {
        return WalkLine(patch, connection, into).Origin;
    }

    _Use_decl_annotations_
    PatchEndpoint const* FindCiProxy(PatchDocument const& patch, std::wstring const& instrumentId, uint8_t group) noexcept
    {
        for (auto const& endpoint : patch.Endpoints)
        {
            if (endpoint.IsCiProxy() && endpoint.CiProxy->InstrumentId == instrumentId && endpoint.CiProxy->Group == group)
            {
                return &endpoint;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    CiProxyRouteCheck CheckCiProxyRoutes(PatchDocument const& patch, PatchEndpoint const& proxy) noexcept
    {
        CiProxyRouteCheck check{};

        if (!proxy.IsCiProxy())
        {
            return check;
        }

        try
        {
            auto const& settings = *proxy.CiProxy;

            auto const* in = InstrumentConnection(patch, settings.InstrumentId, settings.Group, true, proxy.Id);
            auto const* out = InstrumentConnection(patch, settings.InstrumentId, settings.Group, false, proxy.Id);

            if (in == nullptr || out == nullptr)
            {
                return check;
            }

            check.Found = true;
            check.Running = true;

            // FNV-1a, which is stable from one run of the app to the next.
            uint64_t hash{ 14695981039346656037ull };

            auto const add = [&hash](std::wstring const& text)
                {
                    for (auto const character : text)
                    {
                        hash ^= static_cast<uint64_t>(static_cast<uint16_t>(character));
                        hash *= 1099511628211ull;
                    }
                };

            for (auto const* start : { in, out })
            {
                auto const line = WalkLine(patch, *start, start == in);

                add(start == in ? L"T:" : L"F:");

                for (auto const* connection : line.Connections)
                {
                    check.Running = check.Running && !connection->Muted;
                }

                for (auto const* block : line.Blocks)
                {
                    check.Running = check.Running && !block->Bypassed;

                    add(std::to_wstring(static_cast<int32_t>(block->Kind)) + L'=' +
                        BlockSettingsSignature(block->Kind, block->Settings) + L';');
                }
            }

            check.Signature = hash;
        }
        catch (...)
        {
            check = CiProxyRouteCheck{};
        }

        return check;
    }

    _Use_decl_annotations_
    BuilderSteps FindBuilderSteps(PatchDocument const& patch, std::wstring const& instrumentId, uint8_t group, std::wstring const& origin)
    {
        BuilderSteps steps{};

        auto const idOf = [](PatchBlock const* block) { return block == nullptr ? std::wstring{} : block->Id; };

        auto const in = WalkRun(patch, instrumentId, group, Direction::ToInstrument, origin);
        steps.InConnectionId = in.Entry;
        steps.Responder = idOf(RunBlock(in, BlockKind::CiResponder));
        steps.ToFilter = idOf(RunBlock(in, BlockKind::ControlChangeFilter));
        steps.ToMap = idOf(RunBlock(in, BlockKind::ControlChangeMap));
        steps.ToParameters = idOf(RunBlock(in, BlockKind::ParameterTransform));

        auto const out = WalkRun(patch, instrumentId, group, Direction::FromInstrument, origin);
        steps.OutConnectionId = out.Entry;
        steps.FromMap = idOf(RunBlock(out, BlockKind::ControlChangeMap));
        steps.FromParameters = idOf(RunBlock(out, BlockKind::ParameterTransform));

        return steps;
    }

    _Use_decl_annotations_
    void ReadBuilderRoutes(
        PatchDocument const& patch,
        BuilderSteps const& steps,
        DirectionPlan& fromInstrument,
        DirectionPlan& toInstrument)
    {
        fromInstrument = DirectionPlan{};
        toInstrument = DirectionPlan{};

        auto const blockOf = [&patch](std::wstring const& id) -> PatchBlock const*
            {
                return id.empty() ? nullptr : patch.FindBlock(id);
            };

        ReadMap(blockOf(steps.FromMap), fromInstrument);
        ReadParameters(blockOf(steps.FromParameters), fromInstrument);

        ReadMap(blockOf(steps.ToMap), toInstrument);
        ReadParameters(blockOf(steps.ToParameters), toInstrument);

        if (auto const* filter = blockOf(steps.ToFilter); filter != nullptr && !filter->Bypassed &&
            filter->Settings.Values.Mode == ValueSetMode::List && filter->Settings.Values.Action == FilterAction::KeepOut)
        {
            toInstrument.KeepOut = filter->Settings.Values.List;
        }
    }

    _Use_decl_annotations_
    CiResponderSettings BuilderResponderSettings(std::wstring const& fileName)
    {
        auto settings = DefaultBlockSettings(BlockKind::CiResponder).CiResponder;

        settings.Manufacturer = {
            MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE1,
            MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE2,
            MIDI_MANUFACTURER_SYSEX_ID_MICROSOFT_BYTE3 };

        settings.Family = MIDI_DEVICE_FAMILY_WINDOWS_11;
        settings.Model = MIDI_DEVICE_FAMILY_MODEL_NUMBER_PATCHBAY_MIDI_CI_PROXY;
        settings.FileName = fileName;

        return settings;
    }

    _Use_decl_annotations_
    BuilderApplyResult ApplyBuilderPlan(
        PatchDocument& patch,
        std::wstring const& instrumentId,
        ApplyPlan const& plan,
        std::function<std::wstring()> const& newFileName)
    {
        BuilderApplyResult result{};

        auto const* instrument = patch.FindEndpoint(instrumentId);

        if (instrument == nullptr || instrument->IsHosted())
        {
            result.Status = BuilderApplyStatus::NoInstrument;
            return result;
        }

        auto const group = plan.Group;

        if (InstrumentConnection(patch, instrumentId, group, true, {}) == nullptr)
        {
            result.Status = BuilderApplyStatus::NotConnectedIn;
            return result;
        }

        if (!plan.FromInstrument.IsEmpty() && InstrumentConnection(patch, instrumentId, group, false, {}) == nullptr)
        {
            result.Status = BuilderApplyStatus::NotConnectedOut;
            return result;
        }

        // Worked on a copy, so a patch that fills up partway is left as it was.
        auto working = patch;
        std::vector<BuilderStepNote> notes{};

        // The responder.
        {
            auto const run = WalkRun(working, instrumentId, group, Direction::ToInstrument, {});
            auto const* existing = RunBlock(run, BlockKind::CiResponder);

            if (existing != nullptr)
            {
                auto* block = working.FindBlock(existing->Id);
                auto changed = false;

                if (block->Settings.CiResponder.FileName.empty())
                {
                    block->Settings.CiResponder.FileName = newFileName ? newFileName() : std::wstring{};
                    changed = true;
                }

                if (block->Bypassed)
                {
                    block->Bypassed = false;
                    changed = true;
                }

                result.ResponderId = block->Id;
                result.FileName = block->Settings.CiResponder.FileName;

                if (changed)
                {
                    notes.push_back(BuilderStepNote{ BlockKind::CiResponder, Direction::ToInstrument, BuilderStepChange::Updated, block->Id });
                }
            }
            else
            {
                auto const fileName = newFileName ? newFileName() : std::wstring{};

                if (!IsCiFileName(fileName))
                {
                    result.Status = BuilderApplyStatus::NoFileName;
                    return result;
                }

                auto settings = DefaultBlockSettings(BlockKind::CiResponder);
                settings.CiResponder = BuilderResponderSettings(fileName);

                if (!PlaceStep(working, instrumentId, group, Direction::ToInstrument, BlockKind::CiResponder, settings, {}, notes))
                {
                    result.Status = working.Blocks.size() >= MaximumBlocksPerPatch ? BuilderApplyStatus::StepLimit : BuilderApplyStatus::ConnectionLimit;
                    return result;
                }

                result.ResponderId = notes.back().BlockId;
                result.FileName = fileName;
            }

            if (!IsCiFileName(result.FileName))
            {
                result.Status = BuilderApplyStatus::NoFileName;
                return result;
            }
        }

        if (!PlaceMappingSteps(working, instrumentId, plan, {}, notes))
        {
            result.Status = working.Blocks.size() >= MaximumBlocksPerPatch ? BuilderApplyStatus::StepLimit : BuilderApplyStatus::ConnectionLimit;
            return result;
        }

        patch = std::move(working);

        result.Status = BuilderApplyStatus::Applied;
        result.Steps = std::move(notes);
        return result;
    }

    _Use_decl_annotations_
    BuilderApplyResult ApplyBuilderProxyPlan(
        PatchDocument& patch,
        std::wstring const& instrumentId,
        ApplyPlan const& plan,
        std::wstring const& proxyName,
        std::function<std::wstring()> const& newFileName)
    {
        BuilderApplyResult result{};

        auto const* instrument = patch.FindEndpoint(instrumentId);

        if (instrument == nullptr || instrument->IsHosted())
        {
            result.Status = BuilderApplyStatus::NoInstrument;
            return result;
        }

        auto const group = plan.Group;

        // Worked on a copy, so a patch that fills up partway is left as it was.
        auto working = patch;
        std::vector<BuilderStepNote> notes{};

        std::wstring proxyId{};

        if (auto const* existing = FindCiProxy(working, instrumentId, group); existing != nullptr)
        {
            proxyId = existing->Id;
        }
        else
        {
            if (working.CiProxyCount() >= MaximumCiProxiesPerPatch || working.Endpoints.size() >= MaximumEndpointsPerPatch)
            {
                result.Status = BuilderApplyStatus::ProxyLimit;
                return result;
            }

            PatchEndpoint proxy{};
            proxy.Id = PatchDocument::NewId();
            proxy.DisplayName = proxyName;
            proxy.CanvasX = (std::max)(0.0, instrument->CanvasX - ProxyOffsetX);
            proxy.CanvasY = instrument->CanvasY;

            CiProxySettings settings{};
            settings.InstrumentId = instrumentId;
            settings.Group = group;
            proxy.CiProxy = std::move(settings);

            proxyId = proxy.Id;
            working.Endpoints.push_back(std::move(proxy));
            result.ProxyAdded = true;
        }

        // The two lines, when they aren't there.
        for (auto const into : { true, false })
        {
            if (InstrumentConnection(working, instrumentId, group, into, proxyId) != nullptr)
            {
                continue;
            }

            if (working.Connections.size() >= MaximumConnectionsPerPatch)
            {
                result.Status = BuilderApplyStatus::ConnectionLimit;
                return result;
            }

            PatchConnection link{};
            link.Id = PatchDocument::NewId();
            link.SourceId = into ? proxyId : instrumentId;
            link.SourceGroupIndex = into ? 0 : static_cast<int32_t>(group);
            link.DestinationId = into ? instrumentId : proxyId;
            link.DestinationGroupIndex = into ? static_cast<int32_t>(group) : 0;

            working.Connections.push_back(std::move(link));
        }

        // A line that was muted is turned back on, since the profile needs it.
        for (auto const into : { true, false })
        {
            if (auto const* found = InstrumentConnection(working, instrumentId, group, into, proxyId); found != nullptr && found->Muted)
            {
                working.FindConnection(found->Id)->Muted = false;
            }
        }

        auto* proxy = working.FindEndpoint(proxyId);

        auto fileName = proxy->CiProxy->FileName;

        if (fileName.empty())
        {
            fileName = newFileName ? newFileName() : std::wstring{};
        }

        if (!IsCiFileName(fileName))
        {
            result.Status = BuilderApplyStatus::NoFileName;
            return result;
        }

        if (!PlaceMappingSteps(working, instrumentId, plan, proxyId, notes))
        {
            result.Status = working.Blocks.size() >= MaximumBlocksPerPatch ? BuilderApplyStatus::StepLimit : BuilderApplyStatus::ConnectionLimit;
            return result;
        }

        // Steps that are on the line but the plan doesn't place, such as one the person added,
        // are part of the mapping too, so they're turned back on when bypassed.
        for (auto const into : { true, false })
        {
            if (auto const* found = InstrumentConnection(working, instrumentId, group, into, proxyId); found != nullptr)
            {
                for (auto const* block : WalkLine(working, *found, into).Blocks)
                {
                    if (block->Bypassed)
                    {
                        working.FindBlock(block->Id)->Bypassed = false;
                        notes.push_back(BuilderStepNote{ block->Kind, into ? Direction::ToInstrument : Direction::FromInstrument, BuilderStepChange::Updated, block->Id });
                    }
                }
            }
        }

        proxy = working.FindEndpoint(proxyId);

        auto& settings = *proxy->CiProxy;
        settings.Channel = plan.Channel;
        settings.Level = plan.Level;
        settings.FileName = fileName;
        settings.Wanted = plan.Effective != midiapp::ci::builder::Claim::None;
        settings.RemoteOff = false;
        settings.PauseOnOtherPrograms = plan.PauseOnOtherPrograms;
        settings.CheckedProgram = plan.PauseOnOtherPrograms ? plan.CheckedProgram : std::nullopt;
        settings.MappingSignature = CheckCiProxyRoutes(working, *proxy).Signature;

        patch = std::move(working);

        result.Status = BuilderApplyStatus::Applied;
        result.ProxyId = proxyId;
        result.FileName = fileName;
        result.Steps = std::move(notes);
        return result;
    }
}