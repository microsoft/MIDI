// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppCommandTests.h"

#include "AppCommand.h"
#include "AppCommandBindings.h"
#include "AppDocument.h"
#include "AppEditCommand.h"
#include "PlacementIdentity.h"
#include "ResourceCopyPath.h"
#include "SequenceEdits.h"
#include "SequencerAutomation.h"
#include "Strings.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr bool ResourceCopyRejectsSelfReference()
    {
        int dictionary{};
        ResourceCopyPath const root{ &dictionary };
        ResourceCopyPath const self{ &dictionary, &root };
        return root.Check() == ResourceCopyPath::Status::Ready &&
            self.Check() == ResourceCopyPath::Status::Cycle;
    }

    constexpr bool ResourceCopyRejectsAncestorReference()
    {
        int dictionaries[3]{};
        ResourceCopyPath const root{ &dictionaries[0] };
        ResourceCopyPath const child{ &dictionaries[1], &root };
        ResourceCopyPath const grandchild{ &dictionaries[2], &child };
        ResourceCopyPath const backEdge{ &dictionaries[0], &grandchild };
        return grandchild.Check() == ResourceCopyPath::Status::Ready &&
            backEdge.Check() == ResourceCopyPath::Status::Cycle;
    }

    constexpr bool ResourceCopyAllowsSharedChildOnSeparatePaths()
    {
        int dictionaries[4]{};
        ResourceCopyPath const root{ &dictionaries[0] };
        {
            ResourceCopyPath const left{ &dictionaries[1], &root };
            ResourceCopyPath const shared{ &dictionaries[3], &left };
            ResourceCopyPath const cycle{ &dictionaries[1], &shared };
            if (shared.Check() != ResourceCopyPath::Status::Ready ||
                cycle.Check() != ResourceCopyPath::Status::Cycle) { return false; }
        }
        ResourceCopyPath const right{ &dictionaries[2], &root };
        ResourceCopyPath const shared{ &dictionaries[3], &right };
        return shared.Check() == ResourceCopyPath::Status::Ready;
    }

    constexpr bool ResourceCopyBoundsDepth()
    {
        std::array<int, ResourceCopyPath::MaximumDepth + 1> dictionaries{};
        std::array<std::optional<ResourceCopyPath>, dictionaries.size()> path{};
        for (size_t i = 0; i < path.size(); ++i)
        {
            path[i].emplace(&dictionaries[i], i ? &*path[i - 1] : nullptr);
            auto const expected = i < ResourceCopyPath::MaximumDepth ?
                ResourceCopyPath::Status::Ready : ResourceCopyPath::Status::DepthLimit;
            if (path[i]->Check() != expected) { return false; }
        }
        return true;
    }

    static_assert(ResourceCopyRejectsSelfReference());
    static_assert(ResourceCopyRejectsAncestorReference());
    static_assert(ResourceCopyAllowsSharedChildOnSeparatePaths());
    static_assert(ResourceCopyBoundsDepth());

    constexpr int64_t Bar = TicksPerQuarterNote * 4;
    constexpr DocumentId Open{ 7 };

    // Tracks a and b, each with clip k placed twice. Every placement has an id.
    Sequence Song(PlacementIdSource& ids)
    {
        Sequence sequence{};

        Clip clip{};
        clip.Id = L"k";
        clip.Length = Bar;
        sequence.Clips.push_back(clip);

        for (auto const id : { L"a", L"b" })
        {
            Track track{};
            track.Id = id;
            track.Timeline.push_back(Placement{ L"k", 0, 0 });
            track.Timeline.push_back(Placement{ L"k", 2 * Bar, 0 });
            sequence.Tracks.push_back(track);
        }

        AssignAllPlacementIds(sequence, ids);
        return sequence;
    }

    CommandContext WithSong()
    {
        CommandContext context{};
        context.Document = Open;
        context.DocumentVersion = 3;
        return context;
    }

    CommandInfo const& Command(wchar_t const* id)
    {
        auto const found = FindCommand(id);
        VERIFY_IS_NOT_NULL(found);
        return *found;
    }

    struct CommandHost
    {
        CommandContext Current{ WithSong() };
        CommandEnablement Available{};
        std::vector<ApplicationCommandRequest> Requests{};
        std::vector<CommandResult> Results{};
        std::function<void(ApplicationCommandRequest, CommandCompletion)> Handler{};

        ApplicationCommandHost Callbacks()
        {
            return {
                .ReadContext = [this]() { return Current; },
                .Enablement = [this](ApplicationCommand, CommandContext const&) { return Available; },
                .Run = [this](ApplicationCommandRequest request, CommandCompletion complete)
                {
                    Requests.push_back(request);
                    if (Handler) { Handler(std::move(request), complete); }
                    else { complete(CommandDone()); }
                },
                .Text = [](std::wstring_view key) { return std::wstring{ key }; },
                .Report = [this](std::wstring_view, CommandResult const& result) { Results.push_back(result); },
            };
        }
    };

    struct ExtraUndo : commandkit::IUndo
    {
        size_t Calls{ 0 };
        void Begin(_In_ std::wstring const&) override { ++Calls; }
        void End() override { ++Calls; }
        void Cancel() override { ++Calls; }
    };
}

void AppCommandTests::EachResultSaysWhatHappened()
{
    auto const done = CommandDone(L"Move clip");
    VERIFY_IS_TRUE(done.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"Move clip" }, done.StepName);
    VERIFY_IS_TRUE(done.MessageKey.empty());

    auto const canceled = CommandCanceled(CanceledReason::Closing);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Canceled), static_cast<int>(canceled.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandCanceledClosing" }, canceled.MessageKey);

    auto const stale = CommandStale(StaleReason::TrackChanged);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(stale.Status));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::TrackChanged), static_cast<int>(stale.WhyStale));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandStaleTrackChanged" }, stale.MessageKey);

    auto const notAvailable = CommandNotAvailable(NoClipEditorMessageKey);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::NotAvailable), static_cast<int>(notAvailable.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandNotAvailableNoClipEditor" }, notAvailable.MessageKey);

    // A failure always has a message for a person, and its detail is only for the log.
    auto const failed = CommandFailed({}, L"detail");
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), static_cast<int>(failed.Status));
    VERIFY_ARE_EQUAL(std::wstring{ UnexpectedFailureMessageKey }, failed.MessageKey);

    auto const line = DescribeForLog(L"edit.undo", stale);
    VERIFY_IS_TRUE(line.find(L"edit.undo") != std::wstring::npos);
    VERIFY_IS_TRUE(line.find(L"TrackChanged") != std::wstring::npos);
}

void AppCommandTests::MappedIdsAreUniqueAndFound()
{
    std::set<std::wstring_view> ids{};

    for (auto const& command : MappedCommands())
    {
        VERIFY_IS_FALSE(command.Id.empty());
        VERIFY_IS_TRUE(ids.insert(command.Id).second);
        VERIFY_IS_TRUE(&command == FindCommand(command.Id));
    }

    VERIFY_IS_NULL(FindCommand(L"no.such.command"));
}

void AppCommandTests::ScriptCommandsFollowTheFeatureSwitch()
{
    // SequencerFeatures.props decides whether scripts are in the build. Without them, their commands
    // aren't in the catalog, so no menu, palette entry or shortcut can reach them.
    auto const commands = MappedCommands();
    bool const listed = std::any_of(commands.begin(), commands.end(), [](CommandInfo const& command)
    {
        return command.Operation == ApplicationCommand::RunCommandScript ||
            command.Operation == ApplicationCommand::StopCommandScript;
    });
#ifdef MIDISEQUENCER_SCRIPTS_AND_MCP
    VERIFY_IS_NOT_NULL(FindCommand(L"script.run"));
    VERIFY_IS_NOT_NULL(FindCommand(L"script.stop"));
    VERIFY_IS_TRUE(listed);
#else
    VERIFY_IS_NULL(FindCommand(L"script.run"));
    VERIFY_IS_NULL(FindCommand(L"script.stop"));
    VERIFY_IS_FALSE(listed);
#endif
}

void AppCommandTests::UndoAndRedoWaitForAGesture()
{
    auto context = WithSong();
    context.GestureActive = true;

    for (auto const id : { L"edit.undo", L"edit.redo" })
    {
        auto const enablement = CanRun(Command(id), context);
        VERIFY_IS_FALSE(enablement.Enabled);
        VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, enablement.ReasonKey);
    }

    context.GestureActive = false;
    VERIFY_IS_TRUE(CanRun(Command(L"edit.undo"), context).Enabled);
}

void AppCommandTests::OpeningASongDoesntWaitForAGesture()
{
    // Today New, Open, a recent file and the sample don't check for a drag, and that stays.
    CommandContext context{};
    context.GestureActive = true;

    for (auto const id : { L"file.new", L"file.open", L"file.openRecent", L"file.openSample" })
    {
        VERIFY_IS_TRUE(Command(id).ReplacesSong);
        VERIFY_IS_TRUE(CanRun(Command(id), context).Enabled);
    }
}

void AppCommandTests::SongCommandsNeedASong()
{
    CommandContext context{};

    auto const enablement = CanRun(Command(L"edit.undo"), context);
    VERIFY_IS_FALSE(enablement.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ NoSongMessageKey }, enablement.ReasonKey);
}

void AppCommandTests::PaneAndEditorCommandsNeedTheirPlace()
{
    CommandInfo const paneCommand{ .Id = L"test.pane", .Scope = CommandScope::Pane, .Pane = L"pane.arrangement" };
    CommandInfo const editorCommand{ .Id = L"test.editor", .Scope = CommandScope::Editor };

    auto context = WithSong();
    context.FocusedPane = L"pane.mixer";

    auto const otherPane = CanRun(paneCommand, context);
    VERIFY_IS_FALSE(otherPane.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ OtherPaneMessageKey }, otherPane.ReasonKey);

    context.FocusedPane = L"pane.arrangement";
    VERIFY_IS_TRUE(CanRun(paneCommand, context).Enabled);

    // Disabled with a reason, not hidden (contracts.md section 4.1).
    auto const noEditor = CanRun(editorCommand, context);
    VERIFY_IS_FALSE(noEditor.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ NoClipEditorMessageKey }, noEditor.ReasonKey);

    context.Editor = EditorContext{ Open, L"k", L"a", 1 };
    VERIFY_IS_TRUE(CanRun(editorCommand, context).Enabled);
}

void AppCommandTests::ASongFromANewerVersionTurnsNothingOff()
{
    // The flag protects the file when it's saved (contracts.md section 6.8). It isn't a reason
    // to turn a command off.
    auto context = WithSong();
    context.ReadOnly = true;
    context.Editor = EditorContext{ Open, L"k", L"a", 1 };

    for (auto const& command : MappedCommands())
    {
        VERIFY_IS_TRUE(CanRun(command, context).Enabled);
    }
}

void AppCommandTests::AReferenceFromAnotherSongIsStale()
{
    PlacementIdSource ids{};
    auto const song = Song(ids);
    auto const first = song.Tracks[0].Timeline[0].RuntimeId;

    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open - 1, first });
    VERIFY_IS_FALSE(resolution.Resolved());
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(resolution.Problem));

    // With no song open, nothing resolves.
    VERIFY_ARE_EQUAL(
        static_cast<int>(StaleReason::DocumentChanged),
        static_cast<int>(ResolvePlacement(song, NoDocument, PlacementRef{ NoDocument, first }).Problem));
}

void AppCommandTests::AReferenceToADeletedPlacementIsGone()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const deleted = song.Tracks[0].Timeline[1].RuntimeId;

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin() + 1);

    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open, deleted });
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::ObjectGone), static_cast<int>(resolution.Problem));

    // An empty reference never finds anything.
    VERIFY_ARE_EQUAL(
        static_cast<int>(StaleReason::ObjectGone),
        static_cast<int>(ResolvePlacement(song, Open, PlacementRef{ Open, NoPlacementId }).Problem));
}

void AppCommandTests::AReferenceFollowsAMoveToAnotherTrack()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const moving = song.Tracks[0].Timeline[0];

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin());
    song.Tracks[1].Timeline.push_back(moving);

    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open, moving.RuntimeId });
    VERIFY_IS_TRUE(resolution.Resolved());
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, resolution.Where.TrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, resolution.Where.Index);
}

void AppCommandTests::AnExpectedTrackIsCheckedAfterResolving()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const moving = song.Tracks[0].Timeline[0];

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin());
    song.Tracks[1].Timeline.push_back(moving);

    // Track a now has a placement of the same clip at the same place in its list. It isn't used.
    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open, moving.RuntimeId }, L"a");
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::TrackChanged), static_cast<int>(resolution.Problem));

    VERIFY_IS_TRUE(ResolvePlacement(song, Open, PlacementRef{ Open, moving.RuntimeId }, L"b").Resolved());
}

void AppCommandTests::PreconditionsCheckTheSongThenTheVersionThenThePlacements()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const kept = song.Tracks[0].Timeline[0].RuntimeId;
    auto const deleted = song.Tracks[1].Timeline[0].RuntimeId;

    song.Tracks[1].Timeline.erase(song.Tracks[1].Timeline.begin());

    EditPreconditions preconditions{};
    preconditions.Document = Open;
    preconditions.Version = 3;
    preconditions.Placements = { PlacementRef{ Open, kept } };

    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 3, preconditions)));

    // Every problem at once: the song is reported first.
    preconditions.Placements.push_back(PlacementRef{ Open, deleted });
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, Open + 1, 4, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 4, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::ObjectGone), static_cast<int>(CheckPreconditions(song, Open, 3, preconditions)));

    // Without a version, edits since don't matter, only whether the placements are still there.
    preconditions.Version.reset();
    preconditions.Placements.pop_back();
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 99, preconditions)));

    preconditions.ExpectedTrackId = L"b";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::TrackChanged), static_cast<int>(CheckPreconditions(song, Open, 99, preconditions)));
}

void AppCommandTests::IndependentAppendChecksOnlyTheSong()
{
    // Work with no captured target or computed timing can opt into a document-only check.
    PlacementIdSource ids{};
    auto const song = Song(ids);
    auto const preconditions = EditPreconditions{ .Document = Open };

    // Edits made meanwhile, even many, don't refuse it.
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 0, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 500, preconditions)));

    // A different song, or none, does, and says why.
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, Open + 1, 0, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, NoDocument, 0, preconditions)));

    auto const stale = CommandStale(StaleReason::DocumentChanged);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(stale.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandStaleDocumentChanged" }, stale.MessageKey);
}

void AppCommandTests::CapturedTimingAllowsUnrelatedEditsButNotDifferentMaps()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    song.Tempo = { TempoPoint{ 0, 120.0 } };
    song.Meter = { MeterChange{ 0, 4, 4 } };
    EditPreconditions const timing{ .Document = Open, .Tempo = song.Tempo, .Meter = song.Meter };

    song.Tracks[0].Name = L"Renamed while reading";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 500, timing)));
    song.Tempo[0].BeatsPerMinute = 90;
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 501, timing)));
    song.Tempo = *timing.Tempo;
    song.Meter[0].Numerator = 3;
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 502, timing)));
}

void AppCommandTests::ACapturedTrackIsNotRedirectedAfterOtherTracksChange()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    EditPreconditions const destination{ .Document = Open, .Tracks = { L"a" } };

    std::swap(song.Tracks[0], song.Tracks[1]);
    FindTrack(song, L"a")->Name = L"New name";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 10, destination)));

    song.Tracks.erase(song.Tracks.begin() + 1);
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::ObjectGone), static_cast<int>(CheckPreconditions(song, Open, 11, destination)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, Open + 1, 11, destination)));
}

void AppCommandTests::ResizePreviewIsWithdrawnBeforeWaiting()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const original = song.Tracks[0].Timeline[0];
    PlacementRef const ref{ Open, original.RuntimeId };
    song.Tracks[0].Timeline[0].Length = 9600;
    song.Tracks[0].Timeline[1].Tick = original.Tick;
    song.Tracks[0].Timeline[1].Length = 9600;
    song.Tracks[1].Name = L"An unrelated edit";
    std::swap(song.Tracks[0].Timeline[0], song.Tracks[0].Timeline[1]);

    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(RevertPlacementLengthPreview(song, Open, ref, original.Length, 9600)));
    auto const at = ResolvePlacement(song, Open, ref).Where;
    VERIFY_ARE_EQUAL(original.Length, FindTrack(song, at.TrackId)->Timeline[at.Index].Length);
    VERIFY_ARE_EQUAL(int64_t{ 9600 }, song.Tracks[0].Timeline[0].Length);
    VERIFY_ARE_EQUAL(std::wstring{ L"An unrelated edit" }, song.Tracks[1].Name);

    EditPreconditions const resize{ .Document = Open, .Version = 1, .Placements = { ref }, .ExpectedTrackId = at.TrackId };
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 1, resize)));
    song.Tracks[1].Name = L"Another edit during the dialog";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 2, resize)));
    VERIFY_ARE_EQUAL(original.Length, FindTrack(song, at.TrackId)->Timeline[at.Index].Length);
    VERIFY_ARE_EQUAL(std::wstring{ L"Another edit during the dialog" }, song.Tracks[1].Name);
}

void AppCommandTests::ResizePreviewNeverOverwritesAnotherLengthOrSong()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const original = song.Tracks[0].Timeline[0];
    PlacementRef const ref{ Open, original.RuntimeId };
    song.Tracks[0].Timeline[0].Length = 4800;

    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(RevertPlacementLengthPreview(song, Open, ref, original.Length, 9600)));
    VERIFY_ARE_EQUAL(int64_t{ 4800 }, song.Tracks[0].Timeline[0].Length);
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(RevertPlacementLengthPreview(song, Open + 1, ref, original.Length, 4800)));
    VERIFY_ARE_EQUAL(int64_t{ 4800 }, song.Tracks[0].Timeline[0].Length);
}

void AppCommandTests::RegisteredCommandsUseTheCanonicalHandler()
{
    CommandHost host{};
    host.Current.Editor = EditorContext{ Open, L"k", L"a", 1 };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    bindings.SetShellCallbacks({
        .Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; },
        .Run = [&host](ApplicationCommandRequest request, CommandCompletion complete)
        {
            host.Requests.push_back(std::move(request));
            complete(CommandDone());
        },
    });
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    for (auto const& mapped : MappedCommands())
    {
        if (mapped.Operation == ApplicationCommand::None) { continue; }
        VERIFY_IS_NOT_NULL(registry.Find(std::wstring{ mapped.Id }));
        VERIFY_IS_TRUE(registry.WhyNot(std::wstring{ mapped.Id }).empty());
        ApplicationCommandArguments arguments{};
        if (mapped.Operation == ApplicationCommand::SetSetting || mapped.Operation == ApplicationCommand::ResetSetting)
        {
            arguments.Path = L"settings.showRomanNumerals";
        }
        if (mapped.Operation == ApplicationCommand::SetSetting) { arguments.Value = commandkit::Value{ true }; }
        if (mapped.Operation == ApplicationCommand::LoadLayout) { arguments.LayoutName = L"Saved layout"; }
        auto invocation = bindings.Invoke(mapped.Id, commandkit::Source::Menu, std::move(arguments));
        VERIFY_IS_TRUE(invocation->Result.has_value());
        VERIFY_IS_TRUE(invocation->Result->IsDone());
        VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Done), static_cast<int>(invocation->Run->State()));
        VERIFY_ARE_EQUAL(static_cast<int>(mapped.Operation), static_cast<int>(host.Requests.back().Operation));
        VERIFY_ARE_EQUAL(host.Current.Document, host.Requests.back().Context.Document);
    }
    VERIFY_ARE_EQUAL(host.Requests.size(), host.Results.size());
}

void AppCommandTests::RegistryEnablementRefusesWithoutInvoking()
{
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    host.Available = { false, L"UndoNothing" };

    VERIFY_IS_FALSE(bindings.Enablement(L"edit.undo", host.Current).Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ L"UndoNothing" }, registry.WhyNot(L"edit.undo"));
    auto denied = bindings.Invoke(L"edit.undo", commandkit::Source::Menu);
    VERIFY_IS_TRUE(host.Requests.empty());
    VERIFY_IS_TRUE(denied->Result.has_value());
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::NotAvailable), static_cast<int>(denied->Result->Status));
    VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Failed), static_cast<int>(denied->Run->State()));

    host.Available = {};
    host.Current.GestureActive = true;
    VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, registry.WhyNot(L"edit.undo"));
    host.Current.GestureActive = false;
    VERIFY_IS_TRUE(bindings.Invoke(L"edit.undo", commandkit::Source::Menu)->Result->IsDone());
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Requests.size());
}

void AppCommandTests::RegistryArgumentsAreStrictlyTyped()
{
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    commandkit::RunOptions wrongPath{};
    wrongPath.args.emplace_back(L"path", commandkit::Value{ true });
    auto badPath = registry.Start(L"file.open", std::move(wrongPath));
    VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Failed), static_cast<int>(badPath->State()));
    VERIFY_ARE_EQUAL(std::wstring{ CommandArgumentsMessageKey }, host.Results.back().MessageKey);

    commandkit::RunOptions wrongToggle{};
    wrongToggle.args.emplace_back(L"on", commandkit::Value{ L"true" });
    auto badToggle = registry.Start(L"record.record", std::move(wrongToggle));
    VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Failed), static_cast<int>(badToggle->State()));
    VERIFY_IS_TRUE(host.Requests.empty());

    auto quote = bindings.Invoke(L"file.open", commandkit::Source::Menu, { .Path = L"bad\"path.midisequence" });
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), static_cast<int>(quote->Result->Status));

    auto good = bindings.Invoke(L"file.open", commandkit::Source::Menu, { .Path = L"C:\\Songs\\Song.midisequence" });
    VERIFY_IS_TRUE(good->Result->IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"C:\\Songs\\Song.midisequence" }, *host.Requests.back().Arguments.Path);
    auto off = bindings.Invoke(L"record.record", commandkit::Source::Button, { .On = false });
    VERIFY_IS_TRUE(off->Result->IsDone());
    VERIFY_IS_TRUE(host.Requests.back().Arguments.On.has_value());
    VERIFY_IS_FALSE(*host.Requests.back().Arguments.On);

    for (auto const id : { L"file.importStandardMidiFile", L"file.importClipFile", L"file.importDawProject",
        L"file.importMusicXml", L"file.importCapture", L"file.exportStandardMidiFile", L"file.exportClipFiles",
        L"file.exportDawProject", L"file.exportMusicXml", L"file.exportLyrics" })
    {
        auto selected = bindings.Invoke(id, commandkit::Source::Menu, { .Path = L"C:\\Songs\\Selected file" });
        VERIFY_IS_TRUE(selected->Result->IsDone());
        VERIFY_ARE_EQUAL(std::wstring{ L"C:\\Songs\\Selected file" }, *host.Requests.back().Arguments.Path);

        commandkit::RunOptions wrong{};
        wrong.args.emplace_back(L"path", commandkit::Value{ true });
        auto const count = host.Requests.size();
        VERIFY_IS_TRUE(registry.Start(id, std::move(wrong))->State() == commandkit::RunState::Failed);
        VERIFY_ARE_EQUAL(count, host.Requests.size());
    }
}

void AppCommandTests::LayoutCommandsUseTypedNamesAndKeepFailures()
{
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    std::vector<ApplicationCommandRequest> requests{};
    CommandCompletion finish{};
    bindings.SetShellCallbacks({
        .Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; },
        .Run = [&](ApplicationCommandRequest request, CommandCompletion complete)
        {
            requests.push_back(std::move(request));
            finish = std::move(complete);
        },
    });
    commandkit::RunOptions wrong{};
    wrong.args.emplace_back(L"Name", commandkit::Value{ true });
    VERIFY_IS_TRUE(registry.Start(L"layout.load", std::move(wrong))->State() == commandkit::RunState::Failed);
    VERIFY_IS_TRUE(bindings.Invoke(L"layout.load", commandkit::Source::Menu)->Result->Status == CommandStatus::Failed);
    for (auto const& name : { std::wstring{}, std::wstring{ L"bad\0name", 8 } })
    {
        VERIFY_IS_TRUE(bindings.Invoke(L"layout.load", commandkit::Source::Menu, { .LayoutName = name })->Result->Status == CommandStatus::Failed);
    }
    VERIFY_IS_TRUE(requests.empty());

    CommandContext captured{};
    captured.ShellTarget = std::make_shared<ShellCommandTarget>(ShellCommandTarget{ 41 });
    auto loaded = bindings.InvokeInContext(L"layout.load", commandkit::Source::Menu, captured, { .LayoutName = L"Session \u00e9" });
    VERIFY_IS_FALSE(loaded->Result.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"Session \u00e9" }, *requests.back().Arguments.LayoutName);
    VERIFY_IS_TRUE(requests.back().Context.ShellTarget == captured.ShellTarget);
    VERIFY_IS_TRUE(requests.back().Operation == ApplicationCommand::LoadLayout);
    VERIFY_IS_TRUE(host.Requests.empty());
    finish(CommandNotAvailable(GestureMessageKey));
    VERIFY_IS_TRUE(loaded->Result->Status == CommandStatus::NotAvailable);

    auto reset = bindings.InvokeInContext(L"layout.reset", commandkit::Source::Menu, captured);
    VERIFY_IS_TRUE(requests.back().Operation == ApplicationCommand::ResetLayout);
    VERIFY_IS_FALSE(requests.back().Arguments.LayoutName.has_value());
    finish(CommandFailed(UnexpectedFailureMessageKey, L"The layout transition did not complete."));
    VERIFY_IS_TRUE(reset->Result->Status == CommandStatus::Failed);
    auto const count = requests.size();
    VERIFY_IS_TRUE(bindings.Invoke(L"layout.reset", commandkit::Source::Menu,
        { .LayoutName = L"unexpected" })->Result->Status == CommandStatus::Failed);
    VERIFY_ARE_EQUAL(count, requests.size());
    captured.GestureActive = true;
    VERIFY_IS_FALSE(bindings.Enablement(L"layout.reset", captured).Enabled);
}

void AppCommandTests::MenuKeepsItsExplicitContext()
{
    CommandHost host{};
    auto captured = WithSong();
    captured.Focus = FocusedPart::ClipEditor;
    captured.Editor = EditorContext{ Open, L"k", L"a", 1 };
    captured.Selection.TrackIds = { L"a" };
    auto editing = std::make_shared<EditCommandContext>();
    editing->HasSelections = true;
    editing->ClipTick = Bar;
    editing->Notes.push_back(Note{});
    captured.Editing = editing;
    captured.ShellTarget = std::make_shared<ShellCommandTarget>(ShellCommandTarget{ 21 });
    CommandCompletion finish{};
    host.Handler = [&finish](ApplicationCommandRequest, CommandCompletion complete) { finish = std::move(complete); };
    size_t reads{ 0 };
    size_t captures{ 0 };
    auto callbacks = host.Callbacks();
    callbacks.ReadContext = [&]() { ++reads; return host.Current; };
    callbacks.Capture = [&](ApplicationCommand, CommandContext context) { ++captures; return context; };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, std::move(callbacks) };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    host.Current.Document = Open + 1;
    host.Current.Focus = FocusedPart::Text;
    host.Current.Selection.TrackIds = { L"another-track" };
    auto invocation = bindings.InvokeInContext(L"edit.paste", commandkit::Source::Menu, captured);
    VERIFY_IS_FALSE(invocation->Result.has_value());
    VERIFY_ARE_EQUAL(size_t{ 0 }, reads);
    VERIFY_ARE_EQUAL(size_t{ 0 }, captures);
    VERIFY_ARE_EQUAL(Open, host.Requests.back().Context.Document);
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, host.Requests.back().Context.Selection.TrackIds.front());
    VERIFY_ARE_EQUAL(Bar, host.Requests.back().Context.Editing->ClipTick);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Requests.back().Context.Editing->Notes.size());
    VERIFY_IS_TRUE(host.Requests.back().Context.ShellTarget == captured.ShellTarget);

    finish(CommandStale(StaleReason::DocumentChanged));
    VERIFY_IS_TRUE(invocation->Result->Status == CommandStatus::Stale);
    VERIFY_ARE_EQUAL(size_t{ 0 }, reads);
    VERIFY_ARE_EQUAL(size_t{ 0 }, captures);
}

void AppCommandTests::InvocationCapturesOnceButEnablementDoesNot()
{
    CommandHost host{};
    host.Current.ShellTarget = std::make_shared<ShellCommandTarget>(ShellCommandTarget{ 21 });
    auto callbacks = host.Callbacks();
    size_t captures{ 0 };
    bool failCapture{ false };
    callbacks.Capture = [&](ApplicationCommand operation, CommandContext context)
    {
        VERIFY_IS_TRUE(operation == ApplicationCommand::Copy);
        ++captures;
        if (failCapture) { throw std::runtime_error("capture failure"); }
        context.Selection.TrackIds = { L"captured" };
        return context;
    };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, std::move(callbacks) };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    VERIFY_IS_TRUE(bindings.Enablement(L"edit.copy", host.Current).Enabled);
    VERIFY_IS_TRUE(registry.WhyNot(L"edit.copy").empty());
    VERIFY_ARE_EQUAL(size_t{ 0 }, captures);

    VERIFY_IS_TRUE(bindings.Invoke(L"edit.copy", commandkit::Source::Key)->Result->IsDone());
    VERIFY_ARE_EQUAL(size_t{ 1 }, captures);
    VERIFY_ARE_EQUAL(std::wstring{ L"captured" }, host.Requests.back().Context.Selection.TrackIds.front());
    VERIFY_IS_TRUE(host.Requests.back().Context.ShellTarget == host.Current.ShellTarget);
    VERIFY_IS_TRUE(registry.Start(L"edit.copy")->State() == commandkit::RunState::Done);
    VERIFY_ARE_EQUAL(size_t{ 2 }, captures);
    VERIFY_IS_TRUE(host.Requests.back().Context.ShellTarget == host.Current.ShellTarget);

    failCapture = true;
    auto failed = bindings.Invoke(L"edit.copy", commandkit::Source::Menu);
    VERIFY_IS_TRUE(failed->Result->Status == CommandStatus::Failed);
    VERIFY_IS_FALSE(failed->HandlerStarted);
    VERIFY_ARE_EQUAL(size_t{ 2 }, host.Requests.size());
}

void AppCommandTests::NativeTextTargetsNeverFallBackToTheSong()
{
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    std::vector<ApplicationCommandRequest> native{};
    std::vector<CommandCompletion> finishes{};
    bool available{ true };
    bindings.SetShellCallbacks({
        .Enablement = [&](ApplicationCommand, CommandContext const&)
        {
            return available ? CommandEnablement{} : CommandEnablement{ false, CommandTextTargetMessageKey };
        },
        .Run = [&](ApplicationCommandRequest request, CommandCompletion complete)
        {
            native.push_back(std::move(request));
            finishes.push_back(std::move(complete));
        },
    });

    auto first = WithSong();
    first.Focus = FocusedPart::Text;
    first.NativeTextTarget = std::make_shared<NativeTextCommandTarget>(NativeTextCommandTarget{ 11 });
    auto second = first;
    second.NativeTextTarget = std::make_shared<NativeTextCommandTarget>(NativeTextCommandTarget{ 12 });
    auto pending = bindings.InvokeInContext(L"edit.paste", commandkit::Source::Menu, first);
    auto later = bindings.InvokeInContext(L"edit.copy", commandkit::Source::Menu, second);
    VERIFY_IS_FALSE(pending->Result.has_value());
    VERIFY_IS_FALSE(later->Result.has_value());
    VERIFY_ARE_EQUAL(uint64_t{ 11 }, native[0].Context.NativeTextTarget->Id);
    VERIFY_ARE_EQUAL(uint64_t{ 12 }, native[1].Context.NativeTextTarget->Id);
    finishes[1](CommandDone());
    finishes[0](CommandStale(StaleReason::VersionChanged));
    VERIFY_IS_TRUE(later->Result->IsDone());
    VERIFY_IS_TRUE(pending->Result->Status == CommandStatus::Stale);

    available = false;
    VERIFY_IS_TRUE(bindings.InvokeInContext(L"edit.undo", commandkit::Source::Menu, first)->Result->Status == CommandStatus::NotAvailable);
    available = true;
    first.NativeTextTarget.reset();
    VERIFY_IS_TRUE(bindings.InvokeInContext(L"edit.delete", commandkit::Source::Menu, first)->Result->Status == CommandStatus::NotAvailable);
    VERIFY_ARE_EQUAL(size_t{ 2 }, native.size());
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::ShellCommandsWaitForTheirRealCompletion()
{
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    VERIFY_IS_FALSE(bindings.Enablement(L"file.closeWindow", host.Current).Enabled);
    CommandCompletion finish{};
    bindings.SetShellCallbacks({
        .Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; },
        .Run = [&finish](ApplicationCommandRequest, CommandCompletion complete) { finish = std::move(complete); },
    });

    // A window command doesn't need a native text lease just because a text box had focus.
    host.Current.Focus = FocusedPart::Text;
    auto reportedFailure = CommandFailed(L"CommandFailedSequenceInfo", L"The commit refusal was already shown.");
    reportedFailure.MessageShown = true;
    for (auto const id : { L"file.closeWindow", L"remote.remoteControl", L"provenance.sequenceInfo", L"settings.open", L"studio.setup", L"transport.positionDisplay",
        L"stage.editSetlist", L"lyrics.editLyrics", L"perform.performanceSettings", L"studio.setTransposeSource" })
    {
        for (auto const& result : { CommandCanceled(CanceledReason::Person), CommandCanceled(CanceledReason::Closing),
            CommandStale(StaleReason::ObjectGone), CommandStale(StaleReason::DocumentChanged), CommandStale(StaleReason::VersionChanged),
            CommandNotAvailable(CommandShellMessageKey), CommandFailed(UnexpectedFailureMessageKey, L"dialog failed"), reportedFailure, CommandDone() })
        {
            auto captured = host.Current;
            if (std::wstring_view{ id } == L"settings.open" || std::wstring_view{ id } == L"studio.setup" ||
                std::wstring_view{ id } == L"stage.editSetlist" || std::wstring_view{ id } == L"perform.performanceSettings" ||
                std::wstring_view{ id } == L"studio.setTransposeSource")
            {
                captured.Document = NoDocument;
                captured.DocumentVersion = 0;
            }
            auto invocation = bindings.InvokeInContext(id, commandkit::Source::Menu, captured);
            VERIFY_IS_FALSE(invocation->Result.has_value());
            VERIFY_IS_FALSE(invocation->Run->Finished());
            finish(result);
            VERIFY_IS_TRUE(invocation->Result->Status == result.Status);
            VERIFY_IS_TRUE(invocation->Result->WhyCanceled == result.WhyCanceled);
            VERIFY_IS_TRUE(invocation->Result->WhyStale == result.WhyStale);
            VERIFY_ARE_EQUAL(result.MessageShown, invocation->Result->MessageShown);
            VERIFY_ARE_EQUAL(result.MessageShown, host.Results.back().MessageShown);
            auto const count = host.Results.size();
            finish(CommandDone());
            VERIFY_ARE_EQUAL(count, host.Results.size());
        }
    }
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::SettingsReachesTheShellFromMenuAndKey()
{
    // Every command sent to the shell has a shell handler, so none can fall through to "not
    // available" the way settings.open once did.
    for (auto const& info : MappedCommands())
    {
        VERIFY_ARE_EQUAL(UsesShellCommand(info.Operation, CommandContext{}), ShellHandlerFor(info.Operation) != ShellCommandHandler::None);

        // Menus and shortcut settings read these with GetString, which can't find an x:Uid property
        // key such as "MenuSetlist.Text" and shows the key itself instead.
        VERIFY_IS_TRUE(info.NameKey.find(L'.') == std::wstring_view::npos);
        VERIFY_IS_TRUE(info.GroupKey.find(L'.') == std::wstring_view::npos);
    }
    VERIFY_IS_TRUE(ShellHandlerFor(ApplicationCommand::ShowSettings) == ShellCommandHandler::Settings);

    CommandHost host{};
    host.Current.Document = NoDocument;
    host.Current.DocumentVersion = 0;
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    auto available = CommandEnablement{};
    std::vector<ApplicationCommandRequest> shell{};
    bindings.SetShellCallbacks({
        .Enablement = [&available](ApplicationCommand, CommandContext const&) { return available; },
        .Run = [&shell](ApplicationCommandRequest request, CommandCompletion complete)
        {
            shell.push_back(std::move(request));
            complete(CommandDone());
        },
    });

    // Edit > Settings and Ctrl+, reach the same shell route, with or without a song.
    auto const menu = bindings.InvokeInContext(L"settings.open", commandkit::Source::Menu, host.Current);
    VERIFY_IS_TRUE(menu->Result.has_value() && menu->Result->IsDone());
    VERIFY_IS_TRUE(registry.HandleKey({ 0xbc, commandkit::Ctrl }, {}) == commandkit::KeyResult::Handled);
    VERIFY_ARE_EQUAL(size_t{ 2 }, shell.size());
    for (auto const& request : shell)
    {
        VERIFY_IS_TRUE(request.Operation == ApplicationCommand::ShowSettings);
    }

    // When the shell can't open Settings, neither route runs it.
    available = { false, CommandShellMessageKey };
    VERIFY_IS_FALSE(bindings.Enablement(L"settings.open", host.Current).Enabled);
    auto const refused = bindings.InvokeInContext(L"settings.open", commandkit::Source::Menu, host.Current);
    VERIFY_IS_TRUE(refused->Result.has_value() && refused->Result->Status == CommandStatus::NotAvailable);
    VERIFY_IS_TRUE(registry.HandleKey({ 0xbc, commandkit::Ctrl }, {}) == commandkit::KeyResult::NotHandled);
    VERIFY_ARE_EQUAL(size_t{ 2 }, shell.size());
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::MenuDialogsKeepTheirScopeAndShellRoute()
{
    struct Expected
    {
        wchar_t const* Id;
        ApplicationCommand Operation;
        CommandScope Scope;
        bool EditsSong;
        wchar_t const* Group;
        ShellCommandHandler Handler{ ShellCommandHandler::Dialog };
    };

    // Performance recording settings is a Settings page now, not a dialog box, but its menu item
    // keeps the same place and needs no song.
    for (auto const& expected : {
        Expected{ L"stage.editSetlist", ApplicationCommand::ShowSetlist, CommandScope::Window, false, L"CommandGroupFile" },
        Expected{ L"lyrics.editLyrics", ApplicationCommand::ShowLyrics, CommandScope::Document, true, L"CommandGroupSequence" },
        Expected{ L"perform.performanceSettings", ApplicationCommand::ShowPerformanceSettings, CommandScope::Window, false, L"CommandGroupSequence",
            ShellCommandHandler::SettingsTab },
        Expected{ L"studio.setTransposeSource", ApplicationCommand::ShowTransposeSource, CommandScope::Window, false, L"CommandGroupStudio" } })
    {
        auto const& info = Command(expected.Id);
        VERIFY_IS_TRUE(info.Operation == expected.Operation);
        VERIFY_IS_TRUE(info.Scope == expected.Scope);
        VERIFY_ARE_EQUAL(expected.EditsSong, info.EditsSong);
        VERIFY_ARE_EQUAL(expected.EditsSong, info.WaitsForGesture);
        VERIFY_IS_FALSE(info.ReplacesSong);
        VERIFY_ARE_EQUAL(expected.Handler == ShellCommandHandler::Dialog, info.HasDialog);
        VERIFY_IS_TRUE(info.GroupKey == expected.Group);
        VERIFY_IS_FALSE(info.NameKey.empty());

        // None of these had a shortcut before, and none gets one.
        VERIFY_IS_TRUE(info.DefaultKey == commandkit::KeyChord{});
        VERIFY_IS_TRUE(info.AlternateDefaultKey == commandkit::KeyChord{});
        VERIFY_IS_TRUE(ShellHandlerFor(info.Operation) == expected.Handler);
        VERIFY_IS_TRUE(UsesShellCommand(info.Operation, WithSong()));
    }

    CommandHost host{};
    host.Current.Document = NoDocument;
    host.Current.DocumentVersion = 0;
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    std::vector<ApplicationCommandRequest> shell{};
    bindings.SetShellCallbacks({
        .Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; },
        .Run = [&shell](ApplicationCommandRequest request, CommandCompletion complete)
        {
            shell.push_back(std::move(request));
            complete(CommandDone());
        },
    });

    // The setlist and the PC's settings don't need a song.
    for (auto const id : { L"stage.editSetlist", L"perform.performanceSettings", L"studio.setTransposeSource" })
    {
        VERIFY_IS_TRUE(bindings.InvokeInContext(id, commandkit::Source::Menu, host.Current)->Result->IsDone());
    }
    VERIFY_ARE_EQUAL(size_t{ 3 }, shell.size());

    // The words belong to a song, and wait for a drag to end, so neither refusal reaches the shell.
    auto const noSong = bindings.InvokeInContext(L"lyrics.editLyrics", commandkit::Source::Menu, host.Current);
    VERIFY_IS_TRUE(noSong->Result->Status == CommandStatus::NotAvailable);
    VERIFY_ARE_EQUAL(std::wstring{ NoSongMessageKey }, noSong->Result->MessageKey);

    auto dragging = WithSong();
    dragging.GestureActive = true;
    auto const waiting = bindings.InvokeInContext(L"lyrics.editLyrics", commandkit::Source::Menu, dragging);
    VERIFY_IS_TRUE(waiting->Result->Status == CommandStatus::NotAvailable);
    VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, waiting->Result->MessageKey);
    VERIFY_ARE_EQUAL(size_t{ 3 }, shell.size());

    // With a song and no drag, the editor opens for the song the menu captured.
    auto const song = WithSong();
    VERIFY_IS_TRUE(bindings.InvokeInContext(L"lyrics.editLyrics", commandkit::Source::Menu, song)->Result->IsDone());
    VERIFY_ARE_EQUAL(size_t{ 4 }, shell.size());
    VERIFY_IS_TRUE(shell.back().Operation == ApplicationCommand::ShowLyrics);
    VERIFY_ARE_EQUAL(song.Document, shell.back().Context.Document);
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::AskAnAiAssistantIsRefusedWhileItsSettingIsOff()
{
    // A dialog for the open song on the Sequence menu, like Lyrics…, with no shortcut of its own.
    auto const& info = Command(L"harmony.askAssistant");
    VERIFY_IS_TRUE(info.Operation == ApplicationCommand::AskAssistant);
    VERIFY_IS_TRUE(info.Scope == CommandScope::Document);
    VERIFY_IS_TRUE(info.EditsSong);
    VERIFY_IS_TRUE(info.WaitsForGesture);
    VERIFY_IS_TRUE(info.HasDialog);
    VERIFY_IS_TRUE(info.GroupKey == std::wstring_view{ L"CommandGroupSequence" });
    VERIFY_IS_TRUE(info.DefaultKey == commandkit::KeyChord{});
    VERIFY_IS_TRUE(ShellHandlerFor(info.Operation) == ShellCommandHandler::Dialog);
    VERIFY_IS_TRUE(UsesShellCommand(info.Operation, WithSong()));

    VERIFY_IS_TRUE(AskAssistantEnablement(true).Enabled);
    auto const off = AskAssistantEnablement(false);
    VERIFY_IS_FALSE(off.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ AssistantOffMessageKey }, off.ReasonKey);

    // The shell asks the setting the way the app does, so a shortcut or the command palette can't
    // open what Settings hides.
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    auto shown = false;
    std::vector<ApplicationCommandRequest> shell{};
    bindings.SetShellCallbacks({
        .Enablement = [&shown](ApplicationCommand operation, CommandContext const&)
        {
            return operation == ApplicationCommand::AskAssistant ? AskAssistantEnablement(shown) : CommandEnablement{};
        },
        .Run = [&shell](ApplicationCommandRequest request, CommandCompletion complete)
        {
            shell.push_back(std::move(request));
            complete(CommandDone());
        },
    });

    auto const song = WithSong();
    VERIFY_IS_FALSE(bindings.Enablement(L"harmony.askAssistant", song).Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ AssistantOffMessageKey }, registry.WhyNot(L"harmony.askAssistant"));
    auto const refused = bindings.InvokeInContext(L"harmony.askAssistant", commandkit::Source::Menu, song);
    VERIFY_IS_TRUE(refused->Result->Status == CommandStatus::NotAvailable);
    VERIFY_ARE_EQUAL(std::wstring{ AssistantOffMessageKey }, refused->Result->MessageKey);
    VERIFY_IS_TRUE(shell.empty());

    // Turned on, it still needs a song and waits for a drag to end, before the setting is asked.
    shown = true;
    auto noSong = song;
    noSong.Document = NoDocument;
    noSong.DocumentVersion = 0;
    VERIFY_ARE_EQUAL(std::wstring{ NoSongMessageKey }, bindings.InvokeInContext(L"harmony.askAssistant", commandkit::Source::Menu, noSong)->Result->MessageKey);
    auto dragging = song;
    dragging.GestureActive = true;
    VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, bindings.InvokeInContext(L"harmony.askAssistant", commandkit::Source::Menu, dragging)->Result->MessageKey);
    VERIFY_IS_TRUE(shell.empty());

    // With a song and no drag, the dialog opens for the song the menu captured.
    VERIFY_IS_TRUE(registry.WhyNot(L"harmony.askAssistant").empty());
    VERIFY_IS_TRUE(bindings.InvokeInContext(L"harmony.askAssistant", commandkit::Source::Menu, song)->Result->IsDone());
    VERIFY_ARE_EQUAL(size_t{ 1 }, shell.size());
    VERIFY_IS_TRUE(shell.back().Operation == ApplicationCommand::AskAssistant);
    VERIFY_ARE_EQUAL(song.Document, shell.back().Context.Document);
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::FullNamesStandOnTheirOwnAndCaptionsStayShort()
{
    // Keyboard shortcut settings once listed Import and Export DAWproject both as "DAWproject...".
    // Every registered command's full name is in the app's strings and no two are the same.
    auto const strings = commandkit::strings::ReswFolderLookup(std::filesystem::path{ __FILE__ }.parent_path()
        .parent_path().parent_path().parent_path() / L"user-tools" / L"midi-sequencer" / L"Strings" / L"en-US");
    std::set<std::wstring> names{};
    for (auto const& info : MappedCommands())
    {
        if (info.Operation == ApplicationCommand::None) { continue; }
        auto const key = FullNameKeyOf(info);
        VERIFY_IS_FALSE(key.empty());
        VERIFY_IS_TRUE(key.find(L'.') == std::wstring_view::npos);
        VERIFY_IS_TRUE(info.FullNameKey.find(L'.') == std::wstring_view::npos);
        auto const name = strings(L"Resources", key);
        VERIFY_IS_TRUE(name.has_value(), std::wstring{ key }.c_str());
        if (name) { VERIFY_IS_TRUE(names.insert(*name).second, name->c_str()); }
    }

    // The registry, which Settings and the command palette list, has the full name. The menus keep
    // the short caption their submenu explains.
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    for (auto const& [id, full, caption] : {
        std::tuple{ L"file.importDawProject", L"CommandFullNameImportDawProject", L"CommandNameImportDawProject" },
        std::tuple{ L"file.exportDawProject", L"CommandFullNameExportDawProject", L"CommandNameExportDawProject" },
        std::tuple{ L"file.importMusicXml", L"CommandFullNameImportMusicXml", L"CommandNameImportMusicXml" },
        std::tuple{ L"file.exportMusicXml", L"CommandFullNameExportMusicXml", L"CommandNameExportMusicXml" },
        std::tuple{ L"edit.undo", L"CommandNameUndo", L"CommandNameUndo" } })
    {
        auto const registered = registry.Find(id);
        VERIFY_IS_NOT_NULL(registered);
        if (registered) { VERIFY_ARE_EQUAL(std::wstring{ full }, registered->name); }
        VERIFY_ARE_EQUAL(std::wstring{ caption }, bindings.Name(id, host.Current));
    }
}

void AppCommandTests::KeyAndChordsShowsAndHidesTheRow()
{
    // Sequence > Key and chords, the lane menu's Show Key and chords and the row's own Hide are one
    // command. On picks a side; with no On it turns the row the other way. Hiding only sets the
    // row's Hidden flag, in one undo step, so its keys and chords come back with it.
    auto const& info = Command(L"harmony.keyAndChords");
    VERIFY_IS_TRUE(info.Operation == ApplicationCommand::SetKeyAndChordsShown);
    VERIFY_IS_TRUE(info.Scope == CommandScope::Document);
    VERIFY_IS_TRUE(info.EditsSong);
    VERIFY_IS_TRUE(info.AcceptsOn);
    VERIFY_IS_FALSE(info.HasDialog);
    VERIFY_IS_FALSE(UsesShellCommand(info.Operation, WithSong()));

    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    for (auto const on : { std::optional<bool>{}, std::optional<bool>{ true }, std::optional<bool>{ false } })
    {
        commandkit::RunOptions options{};
        options.source = commandkit::Source::Menu;
        if (on) { options.args.emplace_back(L"on", commandkit::Value{ *on }); }
        auto const run = registry.Start(L"harmony.keyAndChords", std::move(options));
        VERIFY_IS_NOT_NULL(run.get());
        VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Done), static_cast<int>(run->State()));
        VERIFY_IS_TRUE(host.Requests.back().Operation == ApplicationCommand::SetKeyAndChordsShown);
        VERIFY_IS_TRUE(host.Requests.back().Arguments.On == on);
    }
    VERIFY_ARE_EQUAL(size_t{ 3 }, host.Requests.size());
}

void AppCommandTests::LauncherIsOneStateForMenuButtonAndKey()
{
    // View > Launcher, the arrangement's Launcher button and a shortcut run one command on this
    // window's launcher. It isn't a song edit, and it waits while a drag is going.
    auto const& info = Command(L"arrange.launcher");
    VERIFY_IS_TRUE(info.Operation == ApplicationCommand::SetLauncherShown);
    VERIFY_IS_TRUE(info.Scope == CommandScope::Window);
    VERIFY_IS_FALSE(info.EditsSong);
    VERIFY_IS_TRUE(info.WaitsForGesture);
    VERIFY_IS_TRUE(info.AcceptsOn);
    VERIFY_IS_FALSE(info.HasDialog);
    VERIFY_IS_TRUE(info.GroupKey == std::wstring_view{ L"CommandGroupView" });
    VERIFY_IS_TRUE(info.DefaultKey == commandkit::KeyChord{});
    VERIFY_IS_FALSE(UsesShellCommand(info.Operation, WithSong()));
    VERIFY_IS_FALSE(IsSettingsCommand(info.Operation));

    auto dragging = WithSong();
    dragging.GestureActive = true;
    VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, CanRun(info, dragging).ReasonKey);

    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    for (auto const on : { std::optional<bool>{ false }, std::optional<bool>{ true }, std::optional<bool>{} })
    {
        auto const invocation = bindings.Invoke(L"arrange.launcher", commandkit::Source::Button, ApplicationCommandArguments{ .On = on });
        VERIFY_IS_TRUE(invocation->Result.has_value() && invocation->Result->IsDone());
        VERIFY_IS_TRUE(host.Requests.back().Operation == ApplicationCommand::SetLauncherShown);
        VERIFY_IS_TRUE(host.Requests.back().Arguments.On == on);
    }

    // Refused during a drag, so the button can go back to the state the launcher still has.
    host.Current.GestureActive = true;
    auto const refused = bindings.Invoke(L"arrange.launcher", commandkit::Source::Button, ApplicationCommandArguments{ .On = true });
    VERIFY_IS_TRUE(refused->Result.has_value() && refused->Result->Status == CommandStatus::NotAvailable);
    VERIFY_ARE_EQUAL(size_t{ 3 }, host.Requests.size());
}

void AppCommandTests::CommandPaletteRunsWhereItWasOpened()
{
    // The palette asks the person, so a script can't open it.
    auto const& info = Command(L"app.commandPalette");
    VERIFY_IS_TRUE(info.Operation == ApplicationCommand::ShowCommandPalette);
    VERIFY_IS_TRUE(info.Scope == CommandScope::Window);
    VERIFY_IS_FALSE(info.EditsSong);
    VERIFY_IS_FALSE(info.ReplacesSong);
    VERIFY_IS_TRUE(info.HasDialog);
    VERIFY_IS_TRUE(info.GroupKey == std::wstring_view{ L"CommandGroupView" });
    commandkit::KeyChord const paletteKey{ 'P', commandkit::Ctrl | commandkit::Shift };
    VERIFY_IS_TRUE(info.DefaultKey == paletteKey);
    VERIFY_IS_TRUE(info.AlternateDefaultKey == commandkit::KeyChord{});
    VERIFY_IS_FALSE(UsesShellCommand(info.Operation, WithSong()));

    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    auto const registered = registry.Find(L"app.commandPalette");
    VERIFY_IS_NOT_NULL(registered);
    VERIFY_IS_TRUE(registered->hasDialog);
    VERIFY_IS_TRUE(registered->defaults == std::vector{ commandkit::Shortcut{ { paletteKey } } });

    // While it's open, focus is in its search box. The palette was opened from somewhere else,
    // and that's the context it gets, as a menu item does.
    host.Current.Focus = FocusedPart::Text;
    auto opened = WithSong();
    opened.Focus = FocusedPart::Other;
    auto const invocation = bindings.InvokeInContext(L"app.commandPalette", commandkit::Source::Menu, opened);
    VERIFY_IS_TRUE(invocation->Result.has_value() && invocation->Result->IsDone());
    VERIFY_IS_TRUE(host.Requests.back().Operation == ApplicationCommand::ShowCommandPalette);
    VERIFY_IS_TRUE(host.Requests.back().Context.Focus == FocusedPart::Other);
}

void AppCommandTests::RequestsStayInsideTheWindow()
{
    // The shared request policy remains stricter than interactive command routing.
    auto const refusal = [](wchar_t const* id, RequestLevel level) { return std::wstring{ RequestRefusalKey(Command(id), level) }; };
    VERIFY_ARE_EQUAL(std::wstring(L"CommandRequestListOnly"), refusal(L"transport.playStop", RequestLevel::List));
    VERIFY_ARE_EQUAL(std::wstring{}, refusal(L"transport.playStop", RequestLevel::Play));
    VERIFY_ARE_EQUAL(std::wstring(L"CommandRequestEdits"), refusal(L"edit.undo", RequestLevel::Play));
    VERIFY_ARE_EQUAL(std::wstring{}, refusal(L"edit.undo", RequestLevel::Edit));

    // Files, the clipboard, the web browser and settings are out of reach at every level.
    for (auto const id : { L"file.new", L"file.save", L"edit.copy", L"edit.paste", L"settings.set", L"record.recordPerformance", L"app.onlineHelp" })
    {
        VERIFY_ARE_EQUAL(std::wstring(L"CommandRequestNever"), refusal(id, RequestLevel::Edit));
    }
    for (auto const& info : MappedCommands())
    {
        if (info.HasDialog || info.ReplacesSong)
        {
            VERIFY_ARE_EQUAL(std::wstring(L"CommandRequestNever"), std::wstring{ RequestRefusalKey(info, RequestLevel::Edit) });
        }
    }

    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    std::wstring open{ L"song:1" };
    auto const policy = MakeRequestPolicy(RequestLevel::Play, [&open]() { return open; }, [](std::wstring_view key) { return std::wstring{ key }; });

    // A pane command from outside this catalog is refused too.
    commandkit::CommandInfo pane{};
    pane.id = L"window.nextPane";
    VERIFY_ARE_EQUAL(std::wstring(L"CommandRequestNever"), policy.allow(pane));
    VERIFY_ARE_EQUAL(std::wstring(L"CommandRequestTarget"), policy.checkTarget(L""));

    auto const catalog = commandkit::CatalogToJson(registry, policy, L"song:1");
    VERIFY_IS_TRUE(catalog.find(L"\"transport.playStop\"") != std::wstring::npos);
    VERIFY_IS_TRUE(catalog.find(L"\"arrange.launcher\"") != std::wstring::npos);
    VERIFY_IS_TRUE(catalog.find(L"\"edit.undo\"") == std::wstring::npos);
    VERIFY_IS_TRUE(catalog.find(L"\"file.open\"") == std::wstring::npos);
    VERIFY_IS_TRUE(catalog.find(L"\"edit.copy\"") == std::wstring::npos);

    // Each argument is published as the kind Run reads: on is yes or no, and a layout's Name is text.
    auto const catalogLine = [&catalog](std::wstring const& id)
    {
        auto const at = catalog.find(L"{\"id\": \"" + id + L"\"");
        VERIFY_ARE_NOT_EQUAL(std::wstring::npos, at);
        return catalog.substr(at, catalog.find(L'\n', at) - at);
    };
    VERIFY_IS_TRUE(catalogLine(L"arrange.launcher").find(L"\"on\": {\"type\": \"boolean\"}") != std::wstring::npos);
    VERIFY_IS_TRUE(catalogLine(L"transport.playStop").find(L"\"on\": {\"type\": \"boolean\"}") != std::wstring::npos);
    VERIFY_IS_TRUE(catalogLine(L"layout.load").find(L"\"Name\": {\"type\": \"string\"}") != std::wstring::npos);
    VERIFY_IS_TRUE(catalog.find(L"\"on\": {}") == std::wstring::npos);

    auto const start = [&](std::wstring_view json)
    {
        commandkit::Request request{};
        commandkit::RequestError error{};
        VERIFY_IS_TRUE(commandkit::ParseRequest(json, {}, request, error));
        return commandkit::RequestRun::Start(registry, std::move(request), policy, commandkit::Source::Api);
    };

    auto const before = host.Requests.size();
    auto run = start(LR"({"format": 1, "target": "song:1", "steps": [
        {"command": "transport.playStop", "args": {"on": true}}, {"command": "arrange.launcher", "args": {"on": false}}]})");
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_ARE_EQUAL(before + 2, host.Requests.size());
    VERIFY_IS_TRUE(host.Requests[before].Operation == ApplicationCommand::PlayStop);
    VERIFY_IS_TRUE(host.Requests[before].Arguments.On == std::optional<bool>{ true });
    VERIFY_IS_TRUE(host.Requests[before + 1].Operation == ApplicationCommand::SetLauncherShown);
    VERIFY_IS_TRUE(host.Requests[before + 1].Arguments.On == std::optional<bool>{ false });

    // An edit at this level, or a request for another song, runs nothing, not even its first step.
    run = start(LR"({"format": 1, "target": "song:1", "steps": [{"command": "transport.stop"}, {"command": "edit.undo"}]})");
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::NotAllowed);
    VERIFY_ARE_EQUAL(std::wstring(L"CommandRequestEdits"), run->Error().message);
    run = start(LR"({"format": 1, "target": "song:2", "steps": [{"command": "transport.stop"}]})");
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::WrongTarget);
    VERIFY_ARE_EQUAL(before + 2, host.Requests.size());

    // on takes true or false, as a menu gives it. 1 and "yes" are refused before anything runs.
    run = start(LR"({"format": 1, "target": "song:1", "steps": [{"command": "transport.stop"}, {"command": "arrange.launcher", "args": {"on": 1}}]})");
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::BadArgument);
    run = start(LR"({"format": 1, "target": "song:1", "steps": [{"command": "transport.stop"}, {"command": "arrange.launcher", "args": {"on": "yes"}}]})");
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::BadArgument);
    VERIFY_ARE_EQUAL(before + 2, host.Requests.size());

    // Another song is opened while the first step waits, so the second step doesn't run.
    CommandCompletion finish{};
    host.Handler = [&finish](ApplicationCommandRequest, CommandCompletion complete) { finish = std::move(complete); };
    run = start(LR"({"format": 1, "target": "song:1", "steps": [
        {"command": "transport.playStop", "args": {"on": true}}, {"command": "arrange.launcher", "args": {"on": true}}]})");
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Running);
    VERIFY_ARE_EQUAL(before + 3, host.Requests.size());
    open = L"song:2";
    finish(CommandDone());
    host.Handler = {};
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Failed);
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::WrongTarget);
    VERIFY_ARE_EQUAL(size_t{ 1 }, run->Error().step.value_or(99));
    VERIFY_ARE_EQUAL(size_t{ 1 }, run->Steps().size());
    VERIFY_IS_TRUE(run->Steps()[0].state == commandkit::RunState::Done);
    VERIFY_ARE_EQUAL(before + 3, host.Requests.size());

    // A request for the song that's open now runs.
    run = start(LR"({"format": 1, "target": "song:2", "steps": [{"command": "transport.stop"}]})");
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_ARE_EQUAL(before + 4, host.Requests.size());
}

void AppCommandTests::McpRequiresVerifiedUndoAndLeavesTypingAlone()
{
    CommandHost host;
    commandkit::CommandRegistry registry;
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    auto context = WithSong();
    auto const text = [](std::wstring_view key) { return std::wstring{ key }; };
    auto const target = [&] { return std::to_wstring(context.Document); };
    auto const policy = MakeMcpRequestPolicy(target, [&] { return context; }, text);
    std::set<std::wstring> const supported{
        L"edit.undo", L"edit.redo", L"track.addTrack", L"edit.duplicate",
        L"edit.delete", L"arrange.deleteSelection", L"harmony.keyAndChords" };
    for (auto const* command : registry.Commands())
    {
        VERIFY_IS_TRUE(policy.allow(*command).empty() == supported.contains(command->id), command->id.c_str());
    }
    commandkit::CommandInfo unknown;
    unknown.id = L"unknown.mutation";
    unknown.changesProject = false;
    VERIFY_IS_FALSE(policy.allow(unknown).empty());
    commandkit::CommandInfo inspect;
    inspect.id = SequenceInspectionCommandId;
    context.Focus = FocusedPart::Text;
    VERIFY_IS_TRUE(policy.allow(inspect).empty());
    for (auto const& id : supported)
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"McpTypingHasFocus" }, policy.allow(*registry.Find(id)));
    }
    context.Focus = FocusedPart::Timeline;
    context.GestureActive = true;
    VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, policy.allow(*registry.Find(L"edit.undo")));
    VERIFY_IS_TRUE(policy.allow(inspect).empty());
    inspect.hasDialog = true;
    VERIFY_IS_FALSE(policy.allow(inspect).empty());
    inspect.hasDialog = false;
    inspect.changesProject = true;
    VERIFY_IS_FALSE(policy.allow(inspect).empty());
    VERIFY_IS_FALSE(MakeRequestPolicy(RequestLevel::Play, target, text).allow(inspect).empty());
    inspect.changesProject = false;
    VERIFY_IS_FALSE(MakeRequestPolicy(RequestLevel::List, target, text).allow(inspect).empty());
    VERIFY_IS_TRUE(MakeRequestPolicy(RequestLevel::Play, target, text).allow(inspect).empty());
    VERIFY_IS_TRUE(MakeRequestPolicy(RequestLevel::Edit, target, text).allow(inspect).empty());
}

void AppCommandTests::SequenceInspectionUsesSharedRequestResults()
{
    commandkit::CommandRegistry registry;
    SequenceInspection snapshot{
        .Document = Open, .Version = UINT64_MAX, .Name = L"Quoted \"song\" \u266a",
        .Tracks = 3, .Clips = 7, .Scenes = 2, .SelectedPlacements = 4,
        .SelectedTrack = L"track-2", .ReadOnly = true, .CanUndo = true, .CanRedo = false };
    auto const text = [](std::wstring_view key) { return std::wstring{ key }; };
    VERIFY_IS_TRUE(RegisterSequenceInspection(registry, [&] { return snapshot; }, text));
    auto const policy = MakeRequestPolicy(RequestLevel::Play,
        [&] { return std::to_wstring(snapshot.Document); }, text);
    commandkit::Request request;
    request.target = std::to_wstring(Open);
    request.steps.push_back({ SequenceInspectionCommandId, {} });
    auto run = commandkit::RequestRun::Start(registry, request, policy, commandkit::Source::Script);
    VERIFY_IS_TRUE(run->State() == commandkit::RequestState::Done);
    VERIFY_ARE_EQUAL(size_t{ 1 }, run->Steps().size());
    auto const& value = run->Steps().front().result;
    VERIFY_ARE_EQUAL(size_t{ 10 }, value.AsRecord().size());
    VERIFY_ARE_EQUAL(std::to_wstring(Open), value.Field(L"target").AsText());
    VERIFY_ARE_EQUAL(std::wstring{ L"18446744073709551615" }, value.Field(L"documentVersion").AsText());
    VERIFY_ARE_EQUAL(snapshot.Name, value.Field(L"name").AsText());
    VERIFY_IS_TRUE(value.Field(L"trackCount").GetKind() == commandkit::Value::Kind::Int);
    VERIFY_ARE_EQUAL(int64_t{ 3 }, value.Field(L"trackCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 7 }, value.Field(L"clipCount").AsInt());
    VERIFY_ARE_EQUAL(int64_t{ 2 }, value.Field(L"sceneCount").AsInt());
    VERIFY_ARE_EQUAL(std::wstring{ L"track-2" }, value.Field(L"selection").Field(L"trackId").AsText());
    VERIFY_ARE_EQUAL(int64_t{ 4 }, value.Field(L"selection").Field(L"placementCount").AsInt());
    VERIFY_IS_TRUE(value.Field(L"readOnly").AsBool());
    VERIFY_IS_TRUE(value.Field(L"canUndo").AsBool());
    VERIFY_IS_FALSE(value.Field(L"canRedo").AsBool());
    snapshot.Document = Open + 1;
    run = commandkit::RequestRun::Start(registry, request, policy, commandkit::Source::Api);
    VERIFY_IS_TRUE(run->Error().code == commandkit::RequestErrorCode::WrongTarget);
    snapshot.Document = NoDocument;
    VERIFY_ARE_EQUAL(std::wstring{ NoSongMessageKey }, registry.WhyNot(SequenceInspectionCommandId));
}

void AppCommandTests::AboutKeepsItsCapturedHost()
{
    CommandHost host{};
    size_t reads{ 0 };
    auto callbacks = host.Callbacks();
    callbacks.ReadContext = [&]() { ++reads; return host.Current; };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, std::move(callbacks) };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    std::vector<ApplicationCommandRequest> shell{};
    CommandCompletion finish{};
    bindings.SetShellCallbacks({
        .Enablement = [](ApplicationCommand, CommandContext const& context)
        {
            return context.ShellTarget && context.ShellTarget->Id != 0 ? CommandEnablement{} :
                CommandEnablement{ false, CommandShellMessageKey };
        },
        .Run = [&](ApplicationCommandRequest request, CommandCompletion complete)
        {
            shell.push_back(std::move(request));
            finish = std::move(complete);
        },
    });

    auto first = WithSong();
    VERIFY_IS_TRUE(bindings.InvokeInContext(L"app.about", commandkit::Source::Menu, first)->Result->Status == CommandStatus::NotAvailable);
    first.ShellTarget = std::make_shared<ShellCommandTarget>();
    VERIFY_IS_TRUE(bindings.InvokeInContext(L"app.about", commandkit::Source::Menu, first)->Result->Status == CommandStatus::NotAvailable);
    VERIFY_IS_TRUE(shell.empty());

    first.ShellTarget = std::make_shared<ShellCommandTarget>(ShellCommandTarget{ 21 });
    auto pending = bindings.InvokeInContext(L"app.about", commandkit::Source::Menu, first);
    VERIFY_IS_FALSE(pending->Result.has_value());
    auto second = first;
    second.ShellTarget = std::make_shared<ShellCommandTarget>(ShellCommandTarget{ 22 });
    host.Current = second;
    VERIFY_IS_TRUE(shell.back().Context.ShellTarget == first.ShellTarget);

    // The shell's weak host record went stale; the newer opening is not a substitute.
    finish(CommandStale(StaleReason::ObjectGone));
    VERIFY_IS_TRUE(pending->Result->Status == CommandStatus::Stale);
    auto later = bindings.InvokeInContext(L"app.about", commandkit::Source::Menu, second);
    VERIFY_IS_TRUE(shell.back().Context.ShellTarget == second.ShellTarget);
    finish(CommandDone());
    VERIFY_IS_TRUE(later->Result->IsDone());
    VERIFY_ARE_EQUAL(size_t{ 0 }, reads);
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::RemoteDialogAllowsSongChangesAfterOpening()
{
    Sequence sequence{};
    auto const context = WithSong();
    VERIFY_IS_TRUE(CheckDialogDocumentContext(sequence, Open, context.DocumentVersion, context,
        DialogContextScope::DocumentVersion) == StaleReason::None);
    VERIFY_IS_TRUE(CheckDialogDocumentContext(sequence, Open, context.DocumentVersion + 1, context,
        DialogContextScope::DocumentVersion) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(CheckDialogDocumentContext(sequence, Open + 1, context.DocumentVersion, context,
        DialogContextScope::DocumentVersion) == StaleReason::DocumentChanged);
    VERIFY_IS_TRUE(CheckDialogDocumentContext(sequence, Open, context.DocumentVersion + 1, context,
        DialogContextScope::Host) == StaleReason::None);
    VERIFY_IS_TRUE(CheckDialogDocumentContext(sequence, Open + 1, context.DocumentVersion + 1, context,
        DialogContextScope::Host) == StaleReason::None);
}

void AppCommandTests::SequenceInfoKeepsTypedEditsAcrossVersionChanges()
{
    PlacementIdSource ids{};
    AppDocument document{};
    document.Replace(Song(ids), {}, false);
    auto context = WithSong();
    context.Document = document.Id();
    context.DocumentVersion = document.Version;
    document.Song.Name = L"Changed while the dialog was open";
    ++document.Version;
    VERIFY_IS_TRUE(CheckDialogDocumentContext(document.Song, document.Id(), document.Version, context,
        DialogContextScope::DocumentVersion) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(CheckDialogDocumentContext(document.Song, document.Id(), document.Version, context,
        DialogContextScope::Document) == StaleReason::None);
    VERIFY_IS_TRUE(CheckDialogDocumentContext(document.Song, document.Id() + 1, document.Version, context,
        DialogContextScope::Document) == StaleReason::DocumentChanged);

    auto const beforeSave = document.Song.Name;
    std::wstring const typed{ L"Typed in the dialog" };
    ChangeList changes{};
    changes.push_back(std::make_unique<SnapshotChange<std::wstring>>(
        [](Sequence& sequence) { return &sequence.Name; }, beforeSave, typed, beforeSave.size() + typed.size()));
    document.Song.Name = typed;
    document.Undo.Commit(L"Sequence information", std::move(changes));
    VERIFY_ARE_EQUAL(typed, document.Song.Name);
    VERIFY_IS_TRUE(document.Journal.Undo(document.Song, nullptr).Result.IsDone());
    VERIFY_ARE_EQUAL(beforeSave, document.Song.Name);
}

void AppCommandTests::ClipboardFailureKeepsTheSongAndHistory()
{
    PlacementIdSource ids{};
    AppDocument document{};
    document.Replace(Song(ids), {}, false);
    auto tracks = document.Song.Tracks;
    document.Song.Tracks[0].Timeline[0].Tick = Bar;
    ChangeList changes{};
    changes.push_back(MakeTracksChange(std::move(tracks), document.Song.Tracks));
    auto const redo = document.Undo.Commit(L"Move", std::move(changes));
    VERIFY_IS_TRUE(document.Journal.Undo(document.Song, nullptr).Result.IsDone());
    auto const original = document.Song.Tracks[0].Timeline;
    auto const cost = document.Undo.TotalCost();
    auto const version = document.Version;
    size_t checks{ 0 };
    auto const validate = [&]() { ++checks; return CommandDone(); };
    auto const remove = [&]()
    {
        auto before = document.Song.Tracks;
        document.Song.Tracks[0].Timeline.erase(document.Song.Tracks[0].Timeline.begin());
        ChangeList cut{};
        cut.push_back(MakeTracksChange(std::move(before), document.Song.Tracks));
        document.Undo.Commit(L"Cut", std::move(cut));
        document.Dirty = true;
        ++document.Version;
        return CommandDone(L"Cut");
    };

    for (bool const cut : { false, true })
    {
        auto const failed = FinishClipboardCommand(false, cut, validate, remove);
        VERIFY_IS_TRUE(failed.Status == CommandStatus::Failed);
        VERIFY_ARE_EQUAL(std::wstring{ cut ? ClipboardCutFailedMessageKey : ClipboardCopyFailedMessageKey }, failed.MessageKey);
        VERIFY_IS_TRUE(document.Song.Tracks[0].Timeline == original);
        VERIFY_ARE_EQUAL(original[0].RuntimeId, document.Song.Tracks[0].Timeline[0].RuntimeId);
        VERIFY_ARE_EQUAL(version, document.Version);
        VERIFY_IS_FALSE(document.Dirty);
        VERIFY_ARE_EQUAL(size_t{ 0 }, document.Journal.UndoEntryCount());
        VERIFY_ARE_EQUAL(size_t{ 1 }, document.Journal.RedoEntryCount());
        VERIFY_ARE_EQUAL(redo, document.Undo.RedoHandle());
        VERIFY_ARE_EQUAL(cost, document.Undo.TotalCost());
    }
    VERIFY_ARE_EQUAL(size_t{ 0 }, checks);

    VERIFY_IS_TRUE(FinishClipboardCommand(true, true, validate, remove).IsDone());
    VERIFY_ARE_EQUAL(size_t{ 1 }, checks);
    VERIFY_ARE_EQUAL(size_t{ 1 }, document.Song.Tracks[0].Timeline.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, document.Journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 0 }, document.Journal.RedoEntryCount());
    VERIFY_IS_TRUE(document.Journal.Undo(document.Song, nullptr).Result.IsDone());
    VERIFY_IS_TRUE(document.Song.Tracks[0].Timeline == original);
    VERIFY_ARE_EQUAL(original[0].RuntimeId, document.Song.Tracks[0].Timeline[0].RuntimeId);
}

void AppCommandTests::PublishedCutRejectsAChangedTarget()
{
    PlacementIdSource ids{};
    AppDocument document{};
    document.Replace(Song(ids), {}, false);
    auto context = WithSong();
    context.Document = document.Id();
    context.DocumentVersion = document.Version;
    context.Editing = std::make_shared<EditCommandContext>();
    auto const original = document.Song.Tracks[0].Timeline;
    size_t cuts{ 0 };
    ++document.Version;
    auto const result = FinishClipboardCommand(true, true, [&]()
    {
        auto const stale = CheckEditCommandTarget(document.Song, document.Id(), document.Version, context, false);
        return stale == StaleReason::None ? CommandDone() : CommandStale(stale);
    }, [&]()
    {
        ++cuts;
        document.Song.Tracks[0].Timeline.clear();
        return CommandDone();
    });
    VERIFY_IS_TRUE(result.Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(result.WhyStale == StaleReason::VersionChanged);
    VERIFY_ARE_EQUAL(size_t{ 0 }, cuts);
    VERIFY_IS_TRUE(document.Song.Tracks[0].Timeline == original);
    VERIFY_IS_FALSE(document.Dirty);
    VERIFY_ARE_EQUAL(size_t{ 0 }, document.Journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 0 }, document.Journal.RedoEntryCount());
}

void AppCommandTests::ClipboardFailureAfterPublicationDoesNotClaimNothingWasCut()
{
    for (bool const cut : { false, true })
    {
        PlacementIdSource ids{};
        AppDocument document{};
        document.Replace(Song(ids), {}, false);
        auto const original = document.Song.Tracks[0].Timeline;
        bool published{ false };
        CommandResult failure{};
        try
        {
            published = true;
            auto const result = FinishClipboardCommand(published, cut, []() { return CommandDone(); }, [&]()
            {
                if (cut)
                {
                    auto before = document.Song.Tracks;
                    document.Song.Tracks[0].Timeline.erase(document.Song.Tracks[0].Timeline.begin());
                    ChangeList changes{};
                    changes.push_back(MakeTracksChange(std::move(before), document.Song.Tracks));
                    document.Undo.Commit(L"Cut", std::move(changes));
                }
                return CommandDone();
            });
            VERIFY_IS_TRUE(result.IsDone());
            throw std::runtime_error("The result notification failed.");
        }
        catch (std::runtime_error const&)
        {
            failure = ClipboardCommandFailed(published, cut);
        }
        VERIFY_IS_TRUE(failure.Status == CommandStatus::Failed);
        VERIFY_ARE_EQUAL(std::wstring{ UnexpectedFailureMessageKey }, failure.MessageKey);
        VERIFY_ARE_EQUAL(cut ? size_t{ 1 } : size_t{ 2 }, document.Song.Tracks[0].Timeline.size());
        VERIFY_ARE_EQUAL(cut ? size_t{ 1 } : size_t{ 0 }, document.Journal.UndoEntryCount());
        if (cut) { VERIFY_IS_TRUE(document.Journal.Undo(document.Song, nullptr).Result.IsDone()); }
        VERIFY_IS_TRUE(document.Song.Tracks[0].Timeline == original);
        VERIFY_ARE_EQUAL(original[0].RuntimeId, document.Song.Tracks[0].Timeline[0].RuntimeId);

        auto const unpublished = ClipboardCommandFailed(false, cut);
        VERIFY_IS_TRUE(unpublished.Status == CommandStatus::Failed);
        VERIFY_ARE_EQUAL(std::wstring{ cut ? ClipboardCutFailedMessageKey : ClipboardCopyFailedMessageKey }, unpublished.MessageKey);
    }
}

void AppCommandTests::HistoryNamesFollowTheCapturedTarget()
{
    CommandHost host{};
    auto callbacks = host.Callbacks();
    callbacks.Name = [](ApplicationCommand operation, CommandContext const&)
    {
        return operation == ApplicationCommand::Undo ? L"Undo move clip" : L"Redo move clip";
    };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, std::move(callbacks) };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    bindings.SetShellCallbacks({
        .Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; },
        .Run = [](ApplicationCommandRequest, CommandCompletion complete) { complete(CommandDone()); },
        .Name = [](ApplicationCommand operation, CommandContext const&)
        {
            return operation == ApplicationCommand::Undo ? L"Undo typing" : L"Redo typing";
        },
    });
    auto text = host.Current;
    text.Focus = FocusedPart::Text;
    text.NativeTextTarget = std::make_shared<NativeTextCommandTarget>(NativeTextCommandTarget{ 11 });
    host.Current.Focus = FocusedPart::Text;
    auto song = WithSong();
    VERIFY_ARE_EQUAL(std::wstring{ L"Undo move clip" }, bindings.Name(L"edit.undo", song));
    VERIFY_ARE_EQUAL(std::wstring{ L"Redo move clip" }, bindings.Name(L"edit.redo", song));
    VERIFY_ARE_EQUAL(std::wstring{ L"Undo typing" }, bindings.Name(L"edit.undo", text));
    VERIFY_ARE_EQUAL(std::wstring{ L"Redo typing" }, bindings.Name(L"edit.redo", text));
}

void AppCommandTests::PasteChoicesKeepTheirReadersAndTargets()
{
    auto context = WithSong();
    context.Focus = FocusedPart::ClipEditor;
    context.Editor = EditorContext{ Open, L"k", L"a", 1 };
    auto edit = std::make_shared<EditCommandContext>();
    auto clipboard = std::make_shared<ClipboardAvailability>();
    edit->NotesEditable = edit->HasTrack = true;
    edit->Clipboard = clipboard;
    context.Editing = edit;

    clipboard->ClipOffered = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteClipFile, context).Enabled);
    clipboard->Ready = true;
    clipboard->ClipChords = true;
    clipboard->StandardMidiNotes = true;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteStandardMidiFile, context).Enabled);

    clipboard->ClipChords = false;
    clipboard->ClipTooLarge = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    clipboard->StandardMidiNotes = false;
    clipboard->TextMessages = true;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteMessages, context).Enabled);

    clipboard->ClipTooLarge = false;
    clipboard->ClipFailed = true;
    clipboard->StandardMidiNotes = true;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteStandardMidiFile, context).Enabled);
    clipboard->ClipFailed = false;
    clipboard->Hooktheory = true;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteHooktheory, context).Enabled);
    clipboard->HooktheoryNotes = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteHooktheory, context).Enabled);

    clipboard->Hooktheory = clipboard->StandardMidiNotes = edit->HasTrack = false;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteMessages, context).Enabled);
    clipboard->TextNotes = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteMessages, context).Enabled);
    edit->HasTrack = true;
    context.Focus = FocusedPart::Timeline;
    edit->HarmonyShown = edit->HarmonyActive = true;
    clipboard->ClipChords = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteClipFile, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteChords, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteStandardMidiFile, context).Enabled);
    clipboard->Changed = true;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteChords, context).Enabled);
    edit->SelectedChordCount = 1;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Delete, context).Enabled);
    edit->TimelinePointSelected = true;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Delete, context).Enabled);
}

void AppCommandTests::PatternPasteKeepsItsExistingFallback()
{
    auto context = WithSong();
    context.Focus = FocusedPart::PatternEditor;
    context.Editor = EditorContext{ Open, L"k", L"a", 1 };
    auto edit = std::make_shared<EditCommandContext>();
    auto clipboard = std::make_shared<ClipboardAvailability>();
    clipboard->Ready = clipboard->ClipNotes = true;
    edit->Clipboard = clipboard;
    edit->HasTrack = true;
    edit->PatternLaneId = L"lane";
    context.Editing = edit;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteClipFile, context).Enabled);

    edit->HasPatternCopy = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PastePatternSteps, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    edit->PatternIsMelodic = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    edit->PatternIsMelodic = false;
    edit->PatternCanAddLane = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    for (auto const focus : { FocusedPart::Other, FocusedPart::Timeline, FocusedPart::ClipEditor, FocusedPart::Text })
    {
        context.Focus = focus;
        VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    }
    context.Focus = FocusedPart::PatternEditor;
    auto const editor = context.Editor;
    context.Editor.reset();
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    context.Editor = editor;
    edit->HasPatternCopy = false;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    edit->HasPatternCopy = true;
    clipboard->Changed = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PastePatternSteps, context).Enabled);
    edit->PatternLaneId.clear();
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
}

void AppCommandTests::EventLaneCopyAndPasteUseTheirOwnCopy()
{
    auto context = WithSong();
    context.Focus = FocusedPart::PatternEditor;
    context.Editor = EditorContext{ Open, L"k", L"a", 1 };
    auto edit = std::make_shared<EditCommandContext>();
    auto clipboard = std::make_shared<ClipboardAvailability>();
    clipboard->Ready = true;
    edit->Clipboard = clipboard;
    edit->HasTrack = true;
    edit->PatternEventLaneId = L"cutoff";
    edit->PatternCanAddEventLane = true;
    context.Editing = edit;

    // An editor's selected event step can be copied with the shared Edit command.
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Copy, context).Enabled);

    // A note lane's copy never pastes into an event lane. With nothing of its own copied, Paste
    // falls back to the Windows clipboard, as it does for a pattern with no lane copy.
    edit->HasPatternCopy = true;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PastePatternSteps, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    clipboard->TextMessages = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    clipboard->TextMessages = false;

    // The event lane's own copy pastes whatever the Windows clipboard holds, and as a new lane
    // only while there's room for one.
    edit->HasPatternEventCopy = true;
    clipboard->Changed = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PastePatternSteps, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    edit->PatternCanAddEventLane = false;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::PastePatternSteps, context).Enabled);

    // The shared command carries the originating pane's event copy even after focus changes.
    edit->HasSelections = true;
    edit->PatternEventCopy = PatternEventLaneCopy{
        MakePatternEventLane(LaneTarget::Controller, 74, 3, 16), 16 };
    edit->PatternEventCopy->Lane.Id = L"copied-cutoff";
    SetEventStepOn(edit->PatternEventCopy->Lane, 2, true, 1234);
    edit->PatternStep = 7;
    CommandHost host{};
    host.Current.Focus = FocusedPart::ClipEditor;
    host.Current.Editor = EditorContext{ Open, L"other", L"b", 2 };
    auto callbacks = host.Callbacks();
    callbacks.Enablement = [](ApplicationCommand operation, CommandContext const& captured)
    {
        return EditCommandEnablement(operation, captured);
    };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, std::move(callbacks) };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    for (auto const source : { commandkit::Source::Key, commandkit::Source::Menu })
    {
        auto invocation = bindings.InvokeInContext(L"edit.paste", source, context);
        VERIFY_IS_TRUE(invocation->Result.has_value() && invocation->Result->IsDone());
        auto const& captured = host.Requests.back().Context;
        VERIFY_IS_TRUE(captured.Editor == context.Editor);
        VERIFY_ARE_EQUAL(std::wstring{ L"cutoff" }, captured.Editing->PatternEventLaneId);
        VERIFY_ARE_EQUAL(uint16_t{ 7 }, captured.Editing->PatternStep);
        VERIFY_IS_TRUE(captured.Editing->PatternEventCopy.has_value());
        VERIFY_ARE_EQUAL(std::wstring{ L"copied-cutoff" }, captured.Editing->PatternEventCopy->Lane.Id);
        VERIFY_ARE_EQUAL(uint32_t{ 1234 }, captured.Editing->PatternEventCopy->Lane.Steps.front().Value);
    }

    // Delete turns off the selected event step only when it's on.
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Delete, context).Enabled);
    edit->PatternStepOn = true;
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Delete, context).Enabled);

    // Typing in a box keeps its own keys.
    context.Focus = FocusedPart::Text;
    for (auto const operation : { ApplicationCommand::Copy, ApplicationCommand::Paste, ApplicationCommand::PastePatternSteps, ApplicationCommand::Delete })
    {
        VERIFY_IS_FALSE(EditCommandEnablement(operation, context).Enabled);
    }

    // An event lane's copy never pastes into a note lane.
    context.Focus = FocusedPart::PatternEditor;
    edit->PatternEventLaneId.clear();
    edit->PatternLaneId = L"kick";
    edit->PatternCanAddLane = true;
    edit->HasPatternCopy = false;
    clipboard->Changed = false;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PastePatternSteps, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::PasteAsNewPatternLane, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Paste, context).Enabled);
}

void AppCommandTests::CapturedEditsRejectChangedTargets()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto context = WithSong();
    context.Focus = FocusedPart::ClipEditor;
    context.Editor = EditorContext{ Open, L"k", L"a", song.Tracks[0].Timeline[0].RuntimeId };
    auto edit = std::make_shared<EditCommandContext>();
    edit->TrackId = L"a";
    edit->HasTrack = edit->NotesEditable = true;
    context.Editing = edit;
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, 3, context, true) == StaleReason::None);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open + 1, 3, context, true) == StaleReason::DocumentChanged);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, 4, context, true) == StaleReason::VersionChanged);

    song.Clips.front().Kind = ClipKind::Generator;
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, 3, context, true) == StaleReason::ObjectGone);
    song.Clips.front().Kind = ClipKind::Notes;
    song.Tracks[1].Timeline.push_back(song.Tracks[0].Timeline[0]);
    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin());
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, 3, context, true) == StaleReason::TrackChanged);
    context.Editor->TrackId = L"b";
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, 3, context, true) == StaleReason::None);
    song.Clips.clear();
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, 3, context, true) == StaleReason::ObjectGone);
}

void AppCommandTests::CapturedSelectionDoesNotDropMissingPlacements()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto context = WithSong();
    context.Selection.Placements = {
        { Open, song.Tracks[0].Timeline[0].RuntimeId },
        { Open, song.Tracks[1].Timeline[0].RuntimeId },
    };
    std::vector<ClipRef> selected{};
    VERIFY_IS_TRUE(ResolveEditPlacements(song, Open, context, selected) == StaleReason::None);
    VERIFY_ARE_EQUAL(size_t{ 2 }, selected.size());
    song.Tracks[1].Timeline.erase(song.Tracks[1].Timeline.begin());
    VERIFY_IS_TRUE(ResolveEditPlacements(song, Open, context, selected) == StaleReason::ObjectGone);
    VERIFY_IS_TRUE(selected.empty());
    VERIFY_IS_TRUE(ResolveEditPlacements(song, Open + 1, context, selected) == StaleReason::DocumentChanged);
    VERIFY_ARE_EQUAL(size_t{ 2 }, song.Tracks[0].Timeline.size());
}

void AppCommandTests::DeferredCommandsKeepTheirContextAndResult()
{
    CommandHost host{};
    CommandCompletion finish{};
    host.Current.Selection.TrackIds = { L"original-track" };
    host.Handler = [&finish](ApplicationCommandRequest, CommandCompletion complete) { finish = std::move(complete); };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    auto invocation = bindings.Invoke(L"file.open", commandkit::Source::Menu);
    VERIFY_IS_FALSE(invocation->Result.has_value());
    VERIFY_IS_FALSE(invocation->Run->Finished());
    auto const captured = host.Requests.back().Context;
    ++host.Current.Document;
    ++host.Current.DocumentVersion;
    host.Current.Selection.TrackIds = { L"another-track" };
    VERIFY_ARE_EQUAL(Open, captured.Document);
    VERIFY_ARE_EQUAL(std::wstring{ L"original-track" }, invocation->Request.Context.Selection.TrackIds.front());

    finish(CommandStale(StaleReason::DocumentChanged));
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(invocation->Result->Status));
    VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Failed), static_cast<int>(invocation->Run->State()));

    for (auto const& result : { CommandDone(), CommandCanceled(CanceledReason::Person),
        CommandNotAvailable(NoSongMessageKey), CommandFailed(UnexpectedFailureMessageKey, L"test failure") })
    {
        invocation = bindings.Invoke(L"file.open", commandkit::Source::Menu);
        VERIFY_IS_FALSE(invocation->Result.has_value());
        finish(result);
        VERIFY_ARE_EQUAL(static_cast<int>(result.Status), static_cast<int>(invocation->Result->Status));
        auto const expected = result.IsDone() ? commandkit::RunState::Done :
            result.Status == CommandStatus::Canceled ? commandkit::RunState::Canceled : commandkit::RunState::Failed;
        VERIFY_ARE_EQUAL(static_cast<int>(expected), static_cast<int>(invocation->Run->State()));
    }
}

void AppCommandTests::ClosingAndDroppingCompletePendingRuns()
{
    CommandHost host{};
    CommandCompletion finish{};
    host.Handler = [&finish](ApplicationCommandRequest, CommandCompletion complete) { finish = std::move(complete); };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    // A key dispatcher doesn't retain the returned run.
    auto run = registry.Start(L"file.open");
    std::weak_ptr<commandkit::CommandRun> alive = run;
    run.reset();
    VERIFY_IS_FALSE(alive.expired());
    finish = {};
    VERIFY_IS_TRUE(alive.expired());
    VERIFY_ARE_EQUAL(static_cast<int>(CanceledReason::Superseded), static_cast<int>(host.Results.back().WhyCanceled));

    auto dropped = bindings.Invoke(L"file.open", commandkit::Source::Menu);
    alive = dropped->Run;
    dropped.reset();
    VERIFY_IS_FALSE(alive.expired());
    finish(CommandDone());
    VERIFY_IS_TRUE(alive.expired());

    auto invocation = bindings.Invoke(L"file.open", commandkit::Source::Menu);
    VERIFY_IS_FALSE(invocation->Result.has_value());
    bindings.Close();
    VERIFY_ARE_EQUAL(static_cast<int>(CanceledReason::Closing), static_cast<int>(invocation->Result->WhyCanceled));
    VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Canceled), static_cast<int>(invocation->Run->State()));
    auto const reported = host.Results.size();
    finish(CommandDone());
    VERIFY_ARE_EQUAL(reported, host.Results.size());
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Canceled), static_cast<int>(invocation->Result->Status));
}

void AppCommandTests::CommandBindingDoesNotDuplicateSongHistory()
{
    PlacementIdSource ids{};
    AppDocument document{};
    document.Replace(Song(ids), {}, false);
    auto before = document.Song.Tracks;
    document.Song.Tracks[0].Timeline[0].Tick = Bar;
    ChangeList changes{};
    changes.push_back(MakeTracksChange(std::move(before), document.Song.Tracks));
    auto const handle = document.Undo.Commit(L"Move", std::move(changes));

    CommandHost host{};
    host.Current.Document = document.Id();
    host.Handler = [&document](ApplicationCommandRequest request, CommandCompletion complete)
    {
        complete(request.Operation == ApplicationCommand::Undo ?
            document.Journal.Undo(document.Song, nullptr).Result : document.Journal.Redo(document.Song, nullptr).Result);
    };
    ExtraUndo extra{};
    commandkit::CommandRegistry registry{};
    registry.SetUndo(&extra);
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    VERIFY_IS_TRUE(bindings.Invoke(L"edit.undo", commandkit::Source::Menu)->Result->IsDone());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, document.Song.Tracks[0].Timeline[0].Tick);
    VERIFY_ARE_EQUAL(handle, document.Undo.RedoHandle());
    VERIFY_IS_TRUE(bindings.Invoke(L"edit.redo", commandkit::Source::Menu)->Result->IsDone());
    VERIFY_ARE_EQUAL(Bar, document.Song.Tracks[0].Timeline[0].Tick);
    VERIFY_ARE_EQUAL(handle, document.Undo.UndoHandle());
    VERIFY_ARE_EQUAL(size_t{ 1 }, document.Journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 0 }, extra.Calls);
}

void AppCommandTests::RegistrationCollisionKeepsExistingCommands()
{
    CommandHost host{};
    size_t existingCalls{ 0 };
    commandkit::CommandRegistry registry{};
    commandkit::CommandInfo existing{};
    existing.id = L"file.new";
    existing.name = L"Existing";
    VERIFY_IS_TRUE(registry.Register(std::move(existing), [&existingCalls]() { ++existingCalls; }));
    auto const original = registry.Find(L"file.new");
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_FALSE(bindings.Register().IsDone());
    VERIFY_IS_TRUE(original == registry.Find(L"file.new"));
    VERIFY_IS_NULL(registry.Find(L"edit.undo"));
    VERIFY_ARE_EQUAL(static_cast<int>(commandkit::RunState::Done), static_cast<int>(registry.Start(L"file.new")->State()));
    VERIFY_ARE_EQUAL(size_t{ 1 }, existingCalls);
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::RegisteredKeysUseEnablementAndOverrides()
{
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    auto const conflicts = registry.FindConflicts();
    for (auto const id : { L"edit.undo", L"edit.redo", L"edit.cut", L"edit.copy", L"edit.paste" })
    {
        VERIFY_IS_FALSE(std::any_of(conflicts.begin(), conflicts.end(), [id](auto const& conflict)
        {
            return conflict.kind == commandkit::Conflict::Kind::Expected && conflict.commandId == id;
        }));
    }
    VERIFY_IS_TRUE(std::any_of(conflicts.begin(), conflicts.end(), [](auto const& conflict)
    {
        return conflict.kind == commandkit::Conflict::Kind::Expected && conflict.commandId == L"transport.playStop";
    }));

    VERIFY_IS_TRUE(registry.HandleKey({ 'Z', commandkit::Ctrl }, {}) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE(host.Requests.back().Operation == ApplicationCommand::Undo);

    host.Available = { false, L"UndoNothing" };
    VERIFY_IS_TRUE(registry.HandleKey({ 'Z', commandkit::Ctrl }, {}) == commandkit::KeyResult::NotHandled);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Requests.size());

    host.Available = {};
    registry.SetOverride(L"edit.undo", { commandkit::Shortcut{ { { 'U', commandkit::Ctrl } } } });
    VERIFY_IS_TRUE(registry.HandleKey({ 'Z', commandkit::Ctrl }, {}) == commandkit::KeyResult::NotHandled);
    VERIFY_IS_TRUE(registry.HandleKey({ 'U', commandkit::Ctrl }, {}) == commandkit::KeyResult::Handled);
    VERIFY_ARE_EQUAL(size_t{ 2 }, host.Requests.size());
    VERIFY_IS_TRUE(host.Requests.back().Operation == ApplicationCommand::Undo);
}

void AppCommandTests::DocumentedKeysUseOnlyEffectiveBindings()
{
    struct Binding
    {
        wchar_t const* Id;
        commandkit::KeyChord Key;
        ApplicationCommand Operation;
    };
    Binding const keys[]{
        { L"transport.goToStart", { 0x24, commandkit::None }, ApplicationCommand::GoToStart },
        { L"transport.goToSongEnd", { 0x23, commandkit::None }, ApplicationCommand::GoToSongEnd },
        { L"transport.stepBarBack", { 0x6d, commandkit::None }, ApplicationCommand::StepBarBack },
        { L"transport.stepBarForward", { 0x6b, commandkit::None }, ApplicationCommand::StepBarForward },
        { L"tempo.loop", { 0x6f, commandkit::None }, ApplicationCommand::SetLoop },
        { L"tempo.tapTempo", { 'T', commandkit::None }, ApplicationCommand::TapTempo },
        { L"transport.positionDisplay", { 'G', commandkit::Ctrl }, ApplicationCommand::ShowPositionEntry },
        { L"track.addTrack", { 'T', commandkit::Ctrl }, ApplicationCommand::AddTrack },
        { L"app.commandPalette", { 'P', commandkit::Ctrl | commandkit::Shift }, ApplicationCommand::ShowCommandPalette },
        { L"arrange.deleteSelection", { 0x2e, commandkit::None }, ApplicationCommand::DeleteArrangementSelection },
        { L"edit.duplicate", { 'D', commandkit::Ctrl }, ApplicationCommand::Duplicate },
        { L"clipboard.pasteAsNewPatternLane", { 'V', commandkit::Ctrl | commandkit::Shift }, ApplicationCommand::PasteAsNewPatternLane },
    };
    commandkit::KeyChord const replacement{ 'J', commandkit::Ctrl | commandkit::Alt };
    for (auto const& binding : keys)
    {
        CommandHost host{};
        host.Current.Editor = EditorContext{ Open, L"k", L"b", 3 };
        auto editing = std::make_shared<EditCommandContext>();
        editing->HasSelections = true;
        editing->Arrangement.TrackId = L"a";
        editing->PatternLaneId = L"lane";
        editing->HasPatternCopy = editing->PatternCanAddLane = true;
        if (binding.Operation == ApplicationCommand::PasteAsNewPatternLane)
        {
            host.Current.Focus = FocusedPart::PatternEditor;
        }
        host.Current.Editing = editing;
        commandkit::CommandRegistry registry{};
        auto callbacks = host.Callbacks();
        callbacks.Enablement = [&host](ApplicationCommand operation, CommandContext const& context)
        {
            return host.Available.Enabled && operation == ApplicationCommand::PasteAsNewPatternLane ?
                EditCommandEnablement(operation, context) : host.Available;
        };
        AppCommandBindings bindings{ registry, std::move(callbacks) };
        bindings.SetShellCallbacks({
            .Enablement = [&host](ApplicationCommand, CommandContext const&) { return host.Available; },
            .Run = [&host](ApplicationCommandRequest request, CommandCompletion complete)
            {
                host.Requests.push_back(std::move(request));
                complete(CommandDone());
            },
        });
        VERIFY_IS_TRUE(bindings.Register().IsDone());
        VERIFY_IS_TRUE(registry.HandleKey(binding.Key, {}) == commandkit::KeyResult::Handled);
        VERIFY_ARE_EQUAL(size_t{ 1 }, host.Requests.size());
        VERIFY_IS_TRUE(host.Requests.back().Operation == binding.Operation);
        VERIFY_IS_TRUE(host.Requests.back().Context.Editor == host.Current.Editor);
        VERIFY_ARE_EQUAL(std::wstring{ L"a" }, host.Requests.back().Context.Editing->Arrangement.TrackId);

        host.Available = { false, EditTargetMessageKey };
        VERIFY_IS_TRUE(registry.HandleKey(binding.Key, {}) == commandkit::KeyResult::NotHandled);
        VERIFY_ARE_EQUAL(size_t{ 1 }, host.Requests.size());
        host.Available = {};

        registry.SetOverride(binding.Id, { commandkit::Shortcut{ { replacement } } });
        VERIFY_IS_TRUE(registry.HandleKey(binding.Key, {}) == commandkit::KeyResult::NotHandled);
        VERIFY_IS_TRUE(registry.HandleKey(replacement, {}) == commandkit::KeyResult::Handled);
        VERIFY_ARE_EQUAL(size_t{ 2 }, host.Requests.size());
        VERIFY_IS_TRUE(host.Requests.back().Operation == binding.Operation);
        VERIFY_IS_TRUE(host.Requests.back().Context.Editor == host.Current.Editor);
        if (binding.Operation == ApplicationCommand::PasteAsNewPatternLane)
        {
            for (auto const focus : { FocusedPart::Other, FocusedPart::Timeline, FocusedPart::ClipEditor, FocusedPart::Text })
            {
                host.Current.Focus = focus;
                VERIFY_IS_TRUE(registry.HandleKey(replacement, {}) == commandkit::KeyResult::NotHandled);
                VERIFY_ARE_EQUAL(size_t{ 2 }, host.Requests.size());
            }
            host.Current.Focus = FocusedPart::PatternEditor;
        }

        registry.SetOverride(binding.Id, {});
        VERIFY_IS_TRUE(registry.HandleKey(binding.Key, {}) == commandkit::KeyResult::NotHandled);
        VERIFY_IS_TRUE(registry.HandleKey(replacement, {}) == commandkit::KeyResult::NotHandled);
        VERIFY_ARE_EQUAL(size_t{ 2 }, host.Requests.size());

        // Removing one command's keys leaves another command's default working.
        VERIFY_IS_TRUE(registry.HandleKey({ 'A', commandkit::Ctrl }, {}) == commandkit::KeyResult::Handled);
        VERIFY_ARE_EQUAL(size_t{ 3 }, host.Requests.size());
        VERIFY_IS_TRUE(host.Requests.back().Operation == ApplicationCommand::SelectAll);
    }
}

void AppCommandTests::TransportKeysAddCtrlHomeAndEndAndSpeedStartsUnbound()
{
    CommandHost host{};
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, host.Callbacks() };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    // Ctrl+Home and Ctrl+End run the same commands as Home and End, so there is one action behind each button, menu item and key.
    auto const goToStart = std::vector{ commandkit::Shortcut{ { { 0x24, commandkit::None } } }, commandkit::Shortcut{ { { 0x24, commandkit::Ctrl } } } };
    auto const goToEnd = std::vector{ commandkit::Shortcut{ { { 0x23, commandkit::None } } }, commandkit::Shortcut{ { { 0x23, commandkit::Ctrl } } } };
    VERIFY_IS_TRUE(registry.Effective(L"transport.goToStart") == goToStart);
    VERIFY_IS_TRUE(registry.Effective(L"transport.goToSongEnd") == goToEnd);

    for (auto const& [key, operation] : {
        std::pair{ commandkit::KeyChord{ 0x24, commandkit::None }, ApplicationCommand::GoToStart },
        { commandkit::KeyChord{ 0x24, commandkit::Ctrl }, ApplicationCommand::GoToStart },
        { commandkit::KeyChord{ 0x23, commandkit::None }, ApplicationCommand::GoToSongEnd },
        { commandkit::KeyChord{ 0x23, commandkit::Ctrl }, ApplicationCommand::GoToSongEnd } })
    {
        host.Requests.clear();
        VERIFY_IS_TRUE(registry.HandleKey(key, {}) == commandkit::KeyResult::Handled);
        VERIFY_ARE_EQUAL(size_t{ 1 }, host.Requests.size());
        VERIFY_IS_TRUE(host.Requests.back().Operation == operation);
    }

    // The previous and next bar keys keep their one default each.
    auto const barBack = std::vector{ commandkit::Shortcut{ { { 0x6d, commandkit::None } } } };
    auto const barForward = std::vector{ commandkit::Shortcut{ { { 0x6b, commandkit::None } } } };
    VERIFY_IS_TRUE(registry.Effective(L"transport.stepBarBack") == barBack);
    VERIFY_IS_TRUE(registry.Effective(L"transport.stepBarForward") == barForward);

    // The speed commands are registered for the transport and have no default key: the keys that suit them are taken.
    for (auto const& [id, operation] : {
        std::pair{ L"transport.speedSlower", ApplicationCommand::SpeedSlower },
        { L"transport.speedFaster", ApplicationCommand::SpeedFaster },
        { L"transport.speedNormal", ApplicationCommand::SpeedNormal } })
    {
        auto const& command = Command(id);
        VERIFY_IS_TRUE(command.Operation == operation);
        VERIFY_ARE_EQUAL(std::wstring{ L"CommandGroupTransport" }, std::wstring{ command.GroupKey });
        VERIFY_IS_TRUE(command.Scope == CommandScope::Document);
        VERIFY_IS_FALSE(command.EditsSong);
        VERIFY_ARE_EQUAL(uint32_t{ 0 }, static_cast<uint32_t>(command.DefaultKey.key));
        VERIFY_ARE_EQUAL(uint32_t{ 0 }, static_cast<uint32_t>(command.AlternateDefaultKey.key));
        VERIFY_IS_TRUE(registry.Effective(id).empty());

        host.Requests.clear();
        VERIFY_IS_TRUE(registry.Start(id)->State() == commandkit::RunState::Done);
        VERIFY_ARE_EQUAL(size_t{ 1 }, host.Requests.size());
        VERIFY_IS_TRUE(host.Requests.back().Operation == operation);
    }

    // Ctrl+Shift+S stays Save As.
    auto const saveAs = std::vector{ commandkit::Shortcut{ { { 'S', commandkit::Ctrl | commandkit::Shift } } } };
    VERIFY_IS_TRUE(registry.Effective(L"file.saveAs") == saveAs);
}

void AppCommandTests::ArrangementDeleteKeepsItsCapturedPriority()
{
    auto context = WithSong();
    context.Editor = EditorContext{ Open, L"k", L"a", 1 };
    context.Selection.Placements.push_back({ Open, 1 });
    auto edit = std::make_shared<EditCommandContext>();
    edit->HasSelections = edit->NotesEditable = true;
    edit->SelectedNoteCount = 1;
    edit->Arrangement = { .TrackId = L"a", .LaneOwnerId = L"a", .LaneId = L"volume",
        .LanePoint = 2, .TempoPoint = 1, .Chord = 0, .Key = 0, .Meter = 1 };
    context.Editing = edit;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Tempo);
    edit->Arrangement.TempoPoint = 0;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Tempo);
    edit->Arrangement.TempoPoint = SIZE_MAX;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Automation);
    edit->Arrangement.LanePoint = SIZE_MAX;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Harmony);
    edit->Arrangement.Chord = SIZE_MAX;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Harmony);
    edit->Arrangement.Key = SIZE_MAX;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Meter);
    edit->Arrangement.Meter = 0;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
    edit->Arrangement.Meter = SIZE_MAX;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Notes);
    edit->NotesEditable = false;
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Notes);
    edit->NotesEditable = true;
    edit->SelectedNotesEditor = context.Editor;
    context.Editor.reset();
    context.Focus = FocusedPart::Timeline;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Notes);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
    VERIFY_IS_NOT_NULL(SelectedNotesEditorOf(context));
    VERIFY_IS_TRUE(*SelectedNotesEditorOf(context) == *edit->SelectedNotesEditor);
    auto applied = context;
    applied.Editor = *SelectedNotesEditorOf(context);
    PlacementIdSource ids{};
    auto const song = Song(ids);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, applied.DocumentVersion, applied, true) == StaleReason::None);
    context.Editor = EditorContext{ Open, L"different", L"a", 1 };
    VERIFY_IS_NULL(SelectedNotesEditorOf(context));
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
    context.Editor.reset();
    edit->SelectedNotesEditor.reset();
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Notes);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
    edit->SelectedNoteCount = 0;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::Placements);
    VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);

    for (auto const focus : { FocusedPart::Other, FocusedPart::Timeline, FocusedPart::ClipEditor, FocusedPart::PatternEditor })
    {
        context.Focus = focus;
        VERIFY_IS_TRUE(EditCommandEnablement(ApplicationCommand::Duplicate, context).Enabled);
    }
    context.Focus = FocusedPart::Text;
    VERIFY_IS_TRUE(ArrangementDeleteTargetOf(context) == ArrangementDeleteTarget::None);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::Duplicate, context).Enabled);

    context.Focus = FocusedPart::Other;
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open, context.DocumentVersion + 1, context, false) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, Open + 1, context.DocumentVersion, context, false) == StaleReason::DocumentChanged);
    context.Selection.Placements.clear();
    VERIFY_IS_FALSE(EditCommandEnablement(ApplicationCommand::DeleteArrangementSelection, context).Enabled);
}

void AppCommandTests::HostFailuresBecomeFailedResults()
{
    CommandHost host{};
    bool failContext{ true };
    bool failEnablement{ false };
    size_t contextReads{ 0 };
    size_t failOnContextRead{ 0 };
    auto callbacks = host.Callbacks();
    callbacks.ReadContext = [&]()
    {
        ++contextReads;
        if (failContext || contextReads == failOnContextRead) { throw std::runtime_error("context failure"); }
        return host.Current;
    };
    callbacks.Enablement = [&](ApplicationCommand, CommandContext const&)
    {
        if (failEnablement) { throw std::runtime_error("enablement failure"); }
        return host.Available;
    };
    host.Handler = [](ApplicationCommandRequest, CommandCompletion) { throw std::runtime_error("handler failure"); };
    commandkit::CommandRegistry registry{};
    AppCommandBindings bindings{ registry, std::move(callbacks) };
    VERIFY_IS_TRUE(bindings.Register().IsDone());

    auto invocation = bindings.Invoke(L"file.open", commandkit::Source::Menu);
    VERIFY_IS_TRUE(invocation->Result->Status == CommandStatus::Failed);
    VERIFY_IS_FALSE(invocation->HandlerStarted);
    VERIFY_IS_TRUE(host.Requests.empty());

    failContext = false;
    invocation = bindings.Invoke(L"file.open", commandkit::Source::Menu);
    VERIFY_IS_TRUE(invocation->Result->Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(invocation->HandlerStarted);
    VERIFY_IS_TRUE(invocation->Run->State() == commandkit::RunState::Failed);
    VERIFY_ARE_EQUAL(size_t{ 2 }, host.Results.size());

    host.Requests.clear();
    host.Results.clear();
    failContext = true;
    auto native = registry.Start(L"file.open");
    VERIFY_IS_TRUE(native->State() == commandkit::RunState::Failed);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Results.size());
    VERIFY_IS_TRUE(host.Results.back().Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(host.Requests.empty());

    host.Results.clear();
    VERIFY_IS_TRUE(registry.HandleKey({ 'O', commandkit::Ctrl }, {}) == commandkit::KeyResult::NotHandled);
    VERIFY_IS_FALSE(host.Results.empty());
    VERIFY_IS_TRUE(std::all_of(host.Results.begin(), host.Results.end(),
        [](CommandResult const& result) { return result.Status == CommandStatus::Failed; }));
    VERIFY_IS_TRUE(host.Requests.empty());

    host.Results.clear();
    failContext = false;
    failOnContextRead = contextReads + 2;
    native = registry.Start(L"file.open");
    VERIFY_IS_TRUE(native->State() == commandkit::RunState::Failed);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Results.size());
    VERIFY_IS_TRUE(host.Results.back().Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(host.Requests.empty());

    host.Results.clear();
    failOnContextRead = 0;
    failEnablement = true;
    auto enabled = bindings.Enablement(L"file.open", host.Current);
    VERIFY_IS_FALSE(enabled.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ UnexpectedFailureMessageKey }, enabled.ReasonKey);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Results.size());
    VERIFY_IS_TRUE(host.Results.back().Status == CommandStatus::Failed);

    host.Results.clear();
    native = registry.Start(L"file.open");
    VERIFY_IS_TRUE(native->State() == commandkit::RunState::Failed);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Results.size());
    VERIFY_IS_TRUE(host.Results.back().Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(host.Requests.empty());
}

void AppCommandTests::CreatedResultsExcludeExistingAndMovedObjects()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const before = CaptureCommandObjectIds(song);
    auto moved = song.Tracks[0].Timeline.back();
    song.Tracks[0].Timeline.pop_back();
    song.Tracks[1].Timeline.push_back(moved);
    song.Tracks[0].Name = L"Renamed";

    auto added = song.Tracks[0];
    added.Id = L"new-track";
    added.Timeline[0].RuntimeId = ids.Next();
    auto const createdPlacement = added.Timeline[0].RuntimeId;
    song.Tracks.push_back(std::move(added));
    Clip clip{};
    clip.Id = L"new-clip";
    song.Clips.push_back(std::move(clip));
    Scene scene{};
    scene.Id = L"new-scene";
    song.Scenes.push_back(std::move(scene));

    auto const result = CommandDoneWithAdditions(L"Add", before, song);
    VERIFY_IS_TRUE(result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"Add" }, result.StepName);
    VERIFY_ARE_EQUAL(size_t{ 3 }, result.CreatedIds.size());
    VERIFY_IS_TRUE(std::find(result.CreatedIds.begin(), result.CreatedIds.end(), L"new-track") != result.CreatedIds.end());
    VERIFY_IS_TRUE(std::find(result.CreatedIds.begin(), result.CreatedIds.end(), L"new-clip") != result.CreatedIds.end());
    VERIFY_IS_TRUE(std::find(result.CreatedIds.begin(), result.CreatedIds.end(), L"new-scene") != result.CreatedIds.end());
    VERIFY_ARE_EQUAL(size_t{ 1 }, result.CreatedPlacements.size());
    VERIFY_ARE_EQUAL(createdPlacement, result.CreatedPlacements.front());
}
