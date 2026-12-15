// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerShortcutsTests.h"
#include "SequencerShortcuts.h"
#include "AppCommand.h"
#include "AppCommandBindings.h"
#include "..\..\..\user-tools\app-components\windowing\src\shortcuts\ShortcutsPolicy.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    // app-components\windowing\src\view\DockCommands.cpp:774-783, 980, 1038.
    // Model-only snapshot of all 12 keyed provider commands; no DockManager or XAML is created.
    constexpr std::pair<wchar_t const*, wchar_t const*> DockingDefaults[]{
        { L"window.nextGroup", L"F6" },
        { L"window.previousGroup", L"Shift+F6" },
        { L"window.switcher", L"Ctrl+Tab" },
        { L"window.switcherBack", L"Ctrl+Shift+Tab" },
        { L"window.nextTab", L"Ctrl+Page Down" },
        { L"window.previousTab", L"Ctrl+Page Up" },
        { L"window.moveTabRight", L"Ctrl+Shift+Page Down" },
        { L"window.moveTabLeft", L"Ctrl+Shift+Page Up" },
        { L"window.paneMenu", L"Alt+Minus" },
        { L"window.groupMenu", L"Shift+Alt+Minus" },
        { L"window.closePane", L"Ctrl+F4" },
        { L"window.fill", L"Shift+Alt+Enter" },
    };

    std::wstring EchoKey(_In_ std::wstring_view key)
    {
        return std::wstring{ key };
    }

    commandkit::Shortcut Keys(_In_ std::wstring_view text)
    {
        auto parsed = commandkit::ParseShortcut(text);
        VERIFY_IS_TRUE(parsed.has_value());
        return parsed.value_or(commandkit::Shortcut{});
    }

    commandkit::KeyChord Chord(_In_ std::wstring_view text)
    {
        auto const shortcut = Keys(text);
        VERIFY_ARE_EQUAL(size_t{ 1 }, shortcut.chords.size());
        return shortcut.chords.empty() ? commandkit::KeyChord{} : shortcut.chords.front();
    }

    void Add(_Inout_ commandkit::CommandRegistry& registry, _In_ std::wstring const& id,
        _In_ std::wstring_view keys, _In_ std::wstring scope = {})
    {
        commandkit::CommandInfo info{};
        info.id = id;
        info.name = id;
        info.scope = std::move(scope);
        if (!keys.empty())
        {
            info.defaults.push_back(Keys(keys));
        }
        VERIFY_IS_TRUE(registry.Register(std::move(info)));
    }

    CommandInfo Mapped(_In_ std::wstring_view id, _In_ std::wstring_view key)
    {
        CommandInfo command{};
        command.Id = id;
        if (!key.empty())
        {
            command.DefaultKey = Chord(key);
        }
        return command;
    }

    _Ret_maybenull_ ShortcutParityFinding const* FindingFor(_In_ std::vector<ShortcutParityFinding> const& findings, _In_ std::wstring_view id)
    {
        for (auto const& finding : findings)
        {
            if (finding.CommandId == id)
            {
                return &finding;
            }
        }
        return nullptr;
    }

    size_t Count(_In_ std::vector<ShortcutNote> const& notes, _In_ ShortcutNoteKind kind)
    {
        size_t count{ 0 };
        for (auto const& note : notes)
        {
            if (note.Kind == kind)
            {
                ++count;
            }
        }
        return count;
    }

    bool HasTakesDocumentedKey(_In_ std::vector<ShortcutNote> const& notes, _In_ ShortcutPlace place, _In_ std::wstring_view otherId)
    {
        for (auto const& note : notes)
        {
            if (note.Kind == ShortcutNoteKind::TakesDocumentedKey && note.Place == place && note.OtherCommandId == otherId)
            {
                return true;
            }
        }
        return false;
    }

    std::vector<FocusedPart> PartsKeeping(_In_ std::vector<ShortcutNote> const& notes)
    {
        std::vector<FocusedPart> parts{};
        for (auto const& note : notes)
        {
            if (note.Kind == ShortcutNoteKind::PartKeepsKey)
            {
                parts.push_back(note.Part);
            }
        }
        return parts;
    }

    // The app's commands, with stand-ins for the docking commands at their default keys
    // (app-components\windowing\src\view\DockCommands.cpp), in one registry as in the window. Ran
    // and Docking list what key presses ran.
    class StatusBarCommands
    {
    public:
        StatusBarCommands()
        {
            auto const run = [this](ApplicationCommandRequest request, CommandCompletion complete)
            {
                Ran.push_back(request.Operation);
                complete(CommandDone());
            };
            ApplicationCommandHost host{};
            host.ReadContext = [] { return CommandContext{}; };
            host.Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; };
            host.Run = run;
            host.Text = EchoKey;
            host.Report = [](std::wstring_view, CommandResult const&) {};
            m_bindings = std::make_unique<AppCommandBindings>(Registry, std::move(host));
            VERIFY_IS_TRUE(m_bindings->Register().IsDone());
            m_bindings->SetShellCallbacks({
                .Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; },
                .Run = run,
            });
            for (auto const& [id, keys] : {
                std::pair{ L"window.nextGroup", L"F6" }, { L"window.previousGroup", L"Shift+F6" },
                { L"window.switcher", L"Ctrl+Tab" }, { L"window.switcherBack", L"Ctrl+Shift+Tab" },
                { L"window.nextTab", L"Ctrl+Page Down" }, { L"window.closePane", L"Ctrl+F4" } })
            {
                commandkit::CommandInfo info{};
                info.id = id;
                info.name = id;
                info.defaults.push_back(Keys(keys));
                VERIFY_IS_TRUE(Registry.Register(std::move(info), std::function<void()>{ [this, id = std::wstring{ id }] { Docking.push_back(id); } }));
            }
        }

        StatusBarCommands(StatusBarCommands const&) = delete;
        StatusBarCommands& operator=(StatusBarCommands const&) = delete;

        commandkit::CommandRegistry Registry{};
        std::vector<ApplicationCommand> Ran{};
        std::vector<std::wstring> Docking{};

    private:
        std::unique_ptr<AppCommandBindings> m_bindings{};
    };

    // A folder of its own under the temp folder, removed afterward.
    class TempFolder
    {
    public:
        TempFolder()
        {
            auto const tick = std::chrono::steady_clock::now().time_since_epoch().count();
            m_path = std::filesystem::temp_directory_path() / (L"SequencerShortcutsTests-" + std::to_wstring(tick));
            std::filesystem::create_directories(m_path);
        }

        ~TempFolder()
        {
            std::error_code error{};
            std::filesystem::remove_all(m_path, error);
        }

        TempFolder(_In_ TempFolder const&) = delete;
        TempFolder& operator=(_In_ TempFolder const&) = delete;

        std::filesystem::path const& Path() const noexcept { return m_path; }

    private:
        std::filesystem::path m_path{};
    };

    void WriteBytes(_In_ std::filesystem::path const& path, _In_ std::string const& bytes)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        VERIFY_IS_TRUE(static_cast<bool>(file));
    }

    std::string ReadBytes(_In_ std::filesystem::path const& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    }
}

void SequencerShortcutsTests::DocumentedKeysParseAndAreUnique()
{
    auto const documented = DocumentedShortcuts();
    VERIFY_IS_FALSE(documented.empty());

    for (size_t index = 0; index < documented.size(); ++index)
    {
        auto const& entry = documented[index];

        // Saved form: parsing it and writing it back gives the same text.
        auto const parsed = commandkit::ParseShortcut(entry.Keys);
        VERIFY_IS_TRUE(parsed.has_value(), std::wstring{ entry.Keys }.c_str());
        if (parsed)
        {
            VERIFY_ARE_EQUAL(size_t{ 1 }, parsed->chords.size());
            VERIFY_ARE_EQUAL(std::wstring{ entry.Keys }, commandkit::ToText(*parsed));
        }

        VERIFY_IS_TRUE(*ShortcutPlaceResourceKey(entry.Place) != L'\0');
        VERIFY_IS_TRUE(ShortcutPlaceFocus(entry.Place, entry.Kind).has_value());

        for (size_t other = index + 1; other < documented.size(); ++other)
        {
            VERIFY_IS_FALSE(documented[other].Keys == entry.Keys && documented[other].Place == entry.Place, std::wstring{ entry.Keys }.c_str());
        }
    }
}

void SequencerShortcutsTests::ParityMatchesTheMappedDefaults()
{
    auto const findings = CheckShortcutParity();
    for (auto const& finding : findings)
    {
        VERIFY_ARE_NOT_EQUAL(static_cast<int>(ShortcutParity::DifferentKey), static_cast<int>(finding.Kind), finding.CommandId.c_str());
        VERIFY_ARE_NOT_EQUAL(static_cast<int>(ShortcutParity::NotDocumented), static_cast<int>(finding.Kind), finding.CommandId.c_str());
    }

    // Every mapped default key is one the documentation gives that command.
    for (auto const& command : MappedCommands())
    {
        for (auto const key : { command.DefaultKey, command.AlternateDefaultKey })
        {
            if (key.key == 0) { continue; }

            auto const registered = commandkit::ToText(key);
            auto const finding = std::find_if(findings.begin(), findings.end(), [&](auto const& entry)
            {
                return entry.CommandId == command.Id && entry.Registered == registered;
            });
            VERIFY_IS_TRUE(finding != findings.end(), std::wstring{ command.Id }.c_str());
            if (finding != findings.end())
            {
                VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::Matches), static_cast<int>(finding->Kind), finding->CommandId.c_str());
            }
        }
    }
}

void SequencerShortcutsTests::WindowKeysMatchTheDockingDefaults()
{
    std::vector<std::pair<std::wstring, std::wstring>> documented{};
    for (auto const& entry : DocumentedShortcuts())
    {
        if (entry.Kind != ShortcutKind::Docking) { continue; }
        VERIFY_IS_TRUE(entry.Place == ShortcutPlace::Window, std::wstring{ entry.Keys }.c_str());
        documented.emplace_back(entry.CommandId, entry.Keys);
    }

    // Both ways: every keyed docking command once, with its default key, and nothing else.
    VERIFY_ARE_EQUAL(std::size(DockingDefaults), documented.size());
    for (auto const& [id, keys] : DockingDefaults)
    {
        auto const matches = std::count(documented.begin(), documented.end(), std::pair{ std::wstring{ id }, std::wstring{ keys } });
        VERIFY_ARE_EQUAL(static_cast<decltype(matches)>(1), matches, id);
    }

    // They aren't Sequencer's commands, so parity leaves them out.
    auto const findings = CheckShortcutParity();
    auto const mapped = MappedCommands();
    for (auto const& [id, keys] : DockingDefaults)
    {
        VERIFY_IS_TRUE(std::none_of(mapped.begin(), mapped.end(), [&](auto const& command) { return command.Id == id; }), id);
        VERIFY_IS_TRUE(std::none_of(findings.begin(), findings.end(), [&](auto const& finding) { return finding.CommandId == id; }), id);
    }

    // Registered, the registry's own conflicts cover them. Without them, another command taking
    // the key is told the window uses it.
    commandkit::CommandRegistry empty{};
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(ShortcutNotes(empty, L"test.command", Keys(L"F6")), ShortcutNoteKind::TakesDocumentedKey));
    commandkit::CommandRegistry docking{};
    for (auto const& [id, keys] : DockingDefaults) { Add(docking, id, keys); }
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(ShortcutNotes(docking, L"test.command", Keys(L"F6")), ShortcutNoteKind::TakesDocumentedKey));
    VERIFY_IS_TRUE(FindSequencerConflicts(docking).empty());
}

void SequencerShortcutsTests::ParityFindsEveryKindOfMismatch()
{
    std::vector<CommandInfo> const mapped{
        Mapped(L"transport.playStop", L"Space"),
        Mapped(L"transport.goToStart", L"End"),
        Mapped(L"transport.goToSongEnd", L""),
        Mapped(L"arrange.setRazor", L"R"),
        Mapped(L"pattern.accentRow", L"A"),
        Mapped(L"arrange.openClipInEditor", L""),
        Mapped(L"test.extra", L"F12"),
    };

    auto const findings = CheckShortcutParity(mapped);

    auto finding = FindingFor(findings, L"transport.playStop");
    VERIFY_IS_NOT_NULL(finding);
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::Matches), static_cast<int>(finding->Kind));

    finding = FindingFor(findings, L"transport.goToStart");
    VERIFY_IS_NOT_NULL(finding);
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::DifferentKey), static_cast<int>(finding->Kind));
    VERIFY_ARE_EQUAL(std::wstring{ L"Home" }, finding->Documented);
    VERIFY_ARE_EQUAL(std::wstring{ L"End" }, finding->Registered);

    finding = FindingFor(findings, L"transport.goToSongEnd");
    VERIFY_IS_NOT_NULL(finding);
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::MissingDefault), static_cast<int>(finding->Kind));
    VERIFY_IS_TRUE(finding->Registered.empty());

    // Documented for the window, and not mapped.
    finding = FindingFor(findings, L"transport.stepBarBack");
    VERIFY_IS_NOT_NULL(finding);
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::Pending), static_cast<int>(finding->Kind));
    VERIFY_ARE_EQUAL(std::wstring{ L"Num -" }, finding->Documented);

    // A part's own key: a default is checked against it, but none is required.
    finding = FindingFor(findings, L"arrange.setRazor");
    VERIFY_IS_NOT_NULL(finding);
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::DifferentKey), static_cast<int>(finding->Kind));

    finding = FindingFor(findings, L"pattern.accentRow");
    VERIFY_IS_NOT_NULL(finding);
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::Matches), static_cast<int>(finding->Kind));

    VERIFY_IS_NULL(FindingFor(findings, L"arrange.openClipInEditor"));
    VERIFY_IS_NULL(FindingFor(findings, L"arrange.moveKeyboardClipRow"));

    finding = FindingFor(findings, L"test.extra");
    VERIFY_IS_NOT_NULL(finding);
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::NotDocumented), static_cast<int>(finding->Kind));
    VERIFY_ARE_EQUAL(std::wstring{ L"F12" }, finding->Registered);
    VERIFY_IS_TRUE(finding->Documented.empty());

    // The not-documented findings come after the documented ones.
    VERIFY_ARE_EQUAL(std::wstring{ L"test.extra" }, findings.back().CommandId);

    // Without alternate defaults, there is one finding for each id.
    for (size_t index = 0; index < findings.size(); ++index)
    {
        for (size_t other = index + 1; other < findings.size(); ++other)
        {
            VERIFY_ARE_NOT_EQUAL(findings[index].CommandId, findings[other].CommandId);
        }
    }
    auto redo = Mapped(L"edit.redo", L"Ctrl+Y");
    redo.AlternateDefaultKey = { 'Q', commandkit::Ctrl | commandkit::Shift };
    auto const alternate = CheckShortcutParity(std::span<CommandInfo const>{ &redo, 1 });
    auto const missing = std::find_if(alternate.begin(), alternate.end(), [](auto const& entry)
    {
        return entry.CommandId == L"edit.redo" && entry.Registered == L"Ctrl+Shift+Q";
    });
    VERIFY_IS_TRUE(missing != alternate.end());
    if (missing != alternate.end())
    {
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::NotDocumented), static_cast<int>(missing->Kind));
    }
}

void SequencerShortcutsTests::NotesFollowTheKeyRouting()
{
    commandkit::CommandRegistry empty{};

    // F7 and F8 step the setlist first, so nothing else applies, except for the setlist's own commands.
    auto notes = ShortcutNotes(empty, L"test.command", Keys(L"F8"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, notes.size());
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutNoteKind::Footswitch), static_cast<int>(notes.front().Kind));
    VERIFY_IS_TRUE(IsShortcutConflict(notes.front().Kind));

    VERIFY_IS_TRUE(ShortcutNotes(empty, L"stage.setlistNext", Keys(L"F8")).empty());
    VERIFY_IS_TRUE(ShortcutNotes(empty, L"stage.setlistPrevious", Keys(L"F7")).empty());
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(ShortcutNotes(empty, L"stage.setlistNext", Keys(L"F7")), ShortcutNoteKind::Footswitch));

    // With Ctrl it isn't a footswitch key, and the Stage view leaves it out.
    notes = ShortcutNotes(empty, L"test.command", Keys(L"Ctrl+F8"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, notes.size());
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutNoteKind::LeftOutInStageView), static_cast<int>(notes.front().Kind));
    VERIFY_IS_FALSE(IsShortcutConflict(notes.front().Kind));

    // Delete: the parts that keep it, in order, and the two documented window uses of it.
    notes = ShortcutNotes(empty, L"test.command", Keys(L"Delete"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(notes, ShortcutNoteKind::LeftOutInStageView));
    VERIFY_IS_TRUE(PartsKeeping(notes) == (std::vector<FocusedPart>{
        FocusedPart::OwnKeys, FocusedPart::Launcher, FocusedPart::ClipEditor, FocusedPart::PatternEditor }));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(notes, ShortcutNoteKind::TakesDocumentedKey));
    VERIFY_IS_TRUE(HasTakesDocumentedKey(notes, ShortcutPlace::TrackView, L"arrange.deleteSelection"));
    VERIFY_IS_TRUE(HasTakesDocumentedKey(notes, ShortcutPlace::KeyAndChords, L"arrange.deleteSelection"));
    VERIFY_ARE_EQUAL(size_t{ 7 }, notes.size());
    for (auto const& note : notes)
    {
        if (note.Kind == ShortcutNoteKind::PartKeepsKey)
        {
            VERIFY_IS_TRUE(*FocusedPartResourceKey(note.Part) != L'\0');
        }
    }

    // The documented command itself, or once it's registered, isn't a note: the registry's own
    // conflicts cover it.
    notes = ShortcutNotes(empty, L"arrange.deleteSelection", Keys(L"Delete"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(notes, ShortcutNoteKind::TakesDocumentedKey));

    commandkit::CommandRegistry registered{};
    Add(registered, L"arrange.deleteSelection", L"Delete");
    notes = ShortcutNotes(registered, L"test.command", Keys(L"Delete"));
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(notes, ShortcutNoteKind::TakesDocumentedKey));
    VERIFY_ARE_EQUAL(size_t{ 4 }, PartsKeeping(notes).size());

    // V: a letter the clip and pattern editors use for their tools. A part's key is a note even
    // when its command is registered, because the registry doesn't know the part has it.
    commandkit::CommandRegistry tools{};
    Add(tools, L"notes.useRollTool", L"");
    notes = ShortcutNotes(tools, L"test.command", Keys(L"V"));
    VERIFY_ARE_EQUAL(size_t{ 1 }, Count(notes, ShortcutNoteKind::LeftOutInStageView));
    VERIFY_IS_TRUE(PartsKeeping(notes) == (std::vector<FocusedPart>{ FocusedPart::OwnKeys }));
    VERIFY_ARE_EQUAL(size_t{ 2 }, Count(notes, ShortcutNoteKind::TakesDocumentedKey));
    VERIFY_IS_TRUE(HasTakesDocumentedKey(notes, ShortcutPlace::ClipEditor, L"notes.useRollTool"));
    VERIFY_IS_TRUE(HasTakesDocumentedKey(notes, ShortcutPlace::PatternEditor, L"pattern.usePatternTool"));
    for (auto const& note : notes)
    {
        if (note.Kind == ShortcutNoteKind::TakesDocumentedKey)
        {
            VERIFY_ARE_EQUAL(std::wstring{ L"V" }, note.Keys);
        }
    }

    // Shift+V is another chord, so V's documented uses don't apply.
    VERIFY_ARE_EQUAL(size_t{ 0 }, Count(ShortcutNotes(empty, L"test.command", Keys(L"Shift+V")), ShortcutNoteKind::TakesDocumentedKey));

    // No key, no notes.
    VERIFY_IS_TRUE(ShortcutNotes(empty, L"test.command", commandkit::Shortcut{}).empty());

    for (auto const kind : { ShortcutNoteKind::Footswitch, ShortcutNoteKind::LeftOutInStageView, ShortcutNoteKind::PartKeepsKey, ShortcutNoteKind::TakesDocumentedKey })
    {
        VERIFY_IS_TRUE(*ShortcutNoteResourceKey(kind) != L'\0');
    }
    VERIFY_IS_TRUE(*FocusedPartResourceKey(FocusedPart::Other) == L'\0');
    VERIFY_IS_TRUE(*FocusedPartResourceKey(FocusedPart::Text) == L'\0');
}

void SequencerShortcutsTests::ConflictsKeepOnlyTheConflictNotes()
{
    commandkit::CommandRegistry registry{};
    Add(registry, L"test.footswitch", L"F8");
    Add(registry, L"test.letter", L"V");
    Add(registry, L"test.quiet", L"Ctrl+Shift+Q");
    Add(registry, L"stage.setlistNext", L"F8");

    auto const conflicts = FindSequencerConflicts(registry);
    VERIFY_ARE_EQUAL(size_t{ 3 }, conflicts.size());
    if (conflicts.size() == 3)
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"test.footswitch" }, conflicts[0].CommandId);
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutNoteKind::Footswitch), static_cast<int>(conflicts[0].Note.Kind));
        VERIFY_IS_TRUE(conflicts[0].Shortcut == Keys(L"F8"));

        VERIFY_ARE_EQUAL(std::wstring{ L"test.letter" }, conflicts[1].CommandId);
        VERIFY_ARE_EQUAL(std::wstring{ L"test.letter" }, conflicts[2].CommandId);
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutNoteKind::TakesDocumentedKey), static_cast<int>(conflicts[1].Note.Kind));
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutNoteKind::TakesDocumentedKey), static_cast<int>(conflicts[2].Note.Kind));
    }

    // An override is what counts, not the default.
    registry.SetOverride(L"test.letter", {});
    VERIFY_ARE_EQUAL(size_t{ 1 }, FindSequencerConflicts(registry).size());
}

void SequencerShortcutsTests::ViewKeepsTheSetlistKeysAndRefusesConflicts()
{
    // The commands F7 and F8 run can't change; every other command can.
    VERIFY_IS_FALSE(CanChangeSequencerShortcut(L"stage.setlistNext"));
    VERIFY_IS_FALSE(CanChangeSequencerShortcut(L"stage.setlistPrevious"));
    VERIFY_IS_TRUE(CanChangeSequencerShortcut(L"transport.playStop"));
    VERIFY_IS_TRUE(CanChangeSequencerShortcut(L"stage.stageView"));
    VERIFY_IS_TRUE(CanChangeSequencerShortcut(L"test.command"));
    VERIFY_IS_TRUE(CanChangeSequencerShortcut(L""));

    commandkit::CommandRegistry empty{};

    // Only unmodified F7 and F8 step the setlist.
    for (auto const keys : { L"F8", L"F7" })
    {
        auto const note = ShortcutRefusalNote(empty, L"test.command", Keys(keys));
        VERIFY_IS_TRUE(note.has_value(), keys);
        if (note)
        {
            VERIFY_ARE_EQUAL(static_cast<int>(ShortcutNoteKind::Footswitch), static_cast<int>(note->Kind));
        }
    }

    // Information never refuses: Ctrl+F8 is only left out of the Stage view, and Delete, once its
    // documented command is registered, is only kept by the parts that use it.
    VERIFY_IS_FALSE(ShortcutRefusalNote(empty, L"test.command", Keys(L"Ctrl+F8")).has_value());
    for (auto const keys : { L"Shift+F8", L"Alt+F7", L"Win+F8" })
    {
        VERIFY_ARE_EQUAL(size_t{ 0 }, Count(ShortcutNotes(empty, L"test.command", Keys(keys)), ShortcutNoteKind::Footswitch));
        VERIFY_IS_FALSE(ShortcutRefusalNote(empty, L"test.command", Keys(keys)).has_value());
    }
    commandkit::CommandRegistry registered{};
    Add(registered, L"arrange.deleteSelection", L"Delete");
    VERIFY_IS_FALSE(ShortcutNotes(registered, L"test.command", Keys(L"Delete")).empty());
    VERIFY_IS_FALSE(ShortcutRefusalNote(registered, L"test.command", Keys(L"Delete")).has_value());
    VERIFY_IS_FALSE(ShortcutRefusalNote(empty, L"test.command", Keys(L"Ctrl+Shift+Q")).has_value());

    // A key a part of the window documents for itself is refused, with the note that says where.
    auto const taken = ShortcutRefusalNote(empty, L"test.command", Keys(L"V"));
    VERIFY_IS_TRUE(taken.has_value());
    if (taken)
    {
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutNoteKind::TakesDocumentedKey), static_cast<int>(taken->Kind));
        VERIFY_ARE_EQUAL(std::wstring{ L"V" }, taken->Keys);
        VERIFY_IS_FALSE(taken->OtherCommandId.empty());
    }

    // A documented key is its own command's.
    VERIFY_IS_FALSE(ShortcutRefusalNote(empty, L"stage.setlistNext", Keys(L"F8")).has_value());
}

void SequencerShortcutsTests::AssignmentTakesExactKeysFromOverlappingCommands()
{
    commandkit::CommandRegistry registry{};
    Add(registry, L"test.assigned", L"", L"pane:arrangement");
    Add(registry, L"test.default", L"Ctrl+Q");
    Add(registry, L"test.separate", L"Ctrl+Q", L"pane:mixer");
    Add(registry, L"test.prefix", L"Ctrl+Q, Ctrl+R");

    auto const refusal = commandkit::ui::AddShortcut({}, registry, L"test.assigned", Keys(L"Ctrl+Q"));
    VERIFY_ARE_EQUAL(static_cast<int>(commandkit::ui::ShortcutRefusal::Kind::None), static_cast<int>(refusal.kind));
    VERIFY_IS_TRUE(registry.Effective(L"test.assigned") == std::vector{ Keys(L"Ctrl+Q") });
    VERIFY_IS_TRUE(registry.Effective(L"test.default").empty());
    VERIFY_IS_TRUE(registry.IsOverridden(L"test.default"));
    VERIFY_IS_TRUE(registry.Effective(L"test.separate") == std::vector{ Keys(L"Ctrl+Q") });
    VERIFY_IS_FALSE(registry.IsOverridden(L"test.separate"));
    VERIFY_IS_TRUE(registry.Effective(L"test.prefix") == std::vector{ Keys(L"Ctrl+Q, Ctrl+R") });
    // The shared assignment path marks a prefix-only conflict as overridden without removing it.
    VERIFY_IS_TRUE(registry.IsOverridden(L"test.prefix"));
    auto const conflicts = registry.FindConflicts();
    VERIFY_IS_TRUE(std::any_of(conflicts.begin(), conflicts.end(), [](auto const& conflict)
    {
        return conflict.kind == commandkit::Conflict::Kind::App &&
            conflict.commandId == L"test.assigned" && conflict.otherCommandId == L"test.prefix";
    }));
}

void SequencerShortcutsTests::LoadedOverridesTakeExactDefaults()
{
    TempFolder folder{};
    commandkit::CommandRegistry registry{};
    Add(registry, L"test.first", L"");
    Add(registry, L"test.second", L"");
    commandkit::CommandInfo defaults{};
    defaults.id = L"test.defaults";
    defaults.name = defaults.id;
    defaults.defaults = { Keys(L"Ctrl+Q"), Keys(L"Ctrl+W"), Keys(L"Ctrl+R") };
    VERIFY_IS_TRUE(registry.Register(std::move(defaults)));
    registry.SetOverride(L"test.first", { Keys(L"Ctrl+Q") });
    registry.SetOverride(L"test.second", { Keys(L"Ctrl+W") });
    auto const file = ShortcutsFileIn(folder.Path());
    VERIFY_IS_TRUE(registry.SaveOverridesFile(file));
    registry.ClearAllOverrides();

    SequencerShortcutStore store{ registry, file };
    VERIFY_IS_TRUE(store.Load());
    VERIFY_IS_TRUE(registry.Effective(L"test.first") == std::vector{ Keys(L"Ctrl+Q") });
    VERIFY_IS_TRUE(registry.Effective(L"test.second") == std::vector{ Keys(L"Ctrl+W") });
    VERIFY_IS_TRUE(registry.Effective(L"test.defaults") == std::vector{ Keys(L"Ctrl+R") });
    VERIFY_IS_TRUE(registry.IsOverridden(L"test.defaults"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, store.OverrideFindings().size());
    for (auto const& finding : store.OverrideFindings())
    {
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutOverrideFindingKind::DefaultRemoved), static_cast<int>(finding.Kind));
        VERIFY_ARE_EQUAL(std::wstring{ L"test.defaults" }, finding.OtherCommandId);
    }

    VERIFY_IS_TRUE(store.Save());
    registry.ClearAllOverrides();
    VERIFY_IS_TRUE(store.Load());
    VERIFY_IS_TRUE(registry.Effective(L"test.defaults") == std::vector{ Keys(L"Ctrl+R") });
    VERIFY_IS_TRUE(store.OverrideFindings().empty());
}

void SequencerShortcutsTests::LoadedOverridesKeepUserAndPrefixConflicts()
{
    TempFolder folder{};
    commandkit::CommandRegistry registry{};
    Add(registry, L"test.first", L"");
    Add(registry, L"test.second", L"");
    Add(registry, L"test.prefix", L"Ctrl+K, Ctrl+C");
    registry.SetOverride(L"test.first", { Keys(L"Ctrl+Q"), Keys(L"Ctrl+K") });
    registry.SetOverride(L"test.second", { Keys(L"Ctrl+Q") });
    auto const file = ShortcutsFileIn(folder.Path());
    VERIFY_IS_TRUE(registry.SaveOverridesFile(file));
    registry.ClearAllOverrides();

    SequencerShortcutStore store{ registry, file };
    VERIFY_IS_TRUE(store.Load());
    std::vector<commandkit::Shortcut> const first{ Keys(L"Ctrl+Q"), Keys(L"Ctrl+K") };
    VERIFY_IS_TRUE(registry.Effective(L"test.first") == first);
    VERIFY_IS_TRUE(registry.Effective(L"test.second") == std::vector{ Keys(L"Ctrl+Q") });
    VERIFY_IS_TRUE(registry.Effective(L"test.prefix") == std::vector{ Keys(L"Ctrl+K, Ctrl+C") });
    VERIFY_IS_FALSE(registry.IsOverridden(L"test.prefix"));
    auto const& findings = store.OverrideFindings();
    VERIFY_IS_TRUE(std::any_of(findings.begin(), findings.end(), [](auto const& finding)
    {
        return finding.Kind == ShortcutOverrideFindingKind::UserConflict &&
            finding.CommandId == L"test.first" && finding.OtherCommandId == L"test.second";
    }));
    VERIFY_IS_TRUE(std::any_of(findings.begin(), findings.end(), [](auto const& finding)
    {
        return finding.Kind == ShortcutOverrideFindingKind::PrefixConflict &&
            finding.CommandId == L"test.first" && finding.OtherCommandId == L"test.prefix";
    }));
    auto const conflicts = registry.FindConflicts();
    for (auto const other : { L"test.second", L"test.prefix" })
    {
        VERIFY_IS_TRUE(std::any_of(conflicts.begin(), conflicts.end(), [other](auto const& conflict)
        {
            return conflict.kind == commandkit::Conflict::Kind::App &&
                conflict.commandId == L"test.first" && conflict.otherCommandId == other;
        }));
    }
}

void SequencerShortcutsTests::StockSequencerAndDockingDefaultsDoNotConflict()
{
    commandkit::CommandRegistry registry{};
    ApplicationCommandHost host{};
    host.ReadContext = [] { return CommandContext{}; };
    host.Enablement = [](ApplicationCommand, CommandContext const&) { return CommandEnablement{}; };
    host.Run = [](ApplicationCommandRequest, CommandCompletion) { VERIFY_FAIL(L"No command should run."); };
    host.Text = EchoKey;
    host.Report = [](std::wstring_view, CommandResult const&) { VERIFY_FAIL(L"No command should report."); };
    AppCommandBindings bindings{ registry, std::move(host) };
    VERIFY_IS_TRUE(bindings.Register().IsDone());
    auto const sequencerCount = registry.Commands().size();
    for (auto const& [id, keys] : {
        std::pair{ L"file.new", L"Ctrl+N" }, { L"file.open", L"Ctrl+O" },
        { L"file.save", L"Ctrl+S" }, { L"file.saveAs", L"Ctrl+Shift+S" },
        { L"edit.undo", L"Ctrl+Z" }, { L"edit.cut", L"Ctrl+X" },
        { L"edit.copy", L"Ctrl+C" }, { L"edit.paste", L"Ctrl+V" },
        { L"edit.selectAll", L"Ctrl+A" }, { L"arrange.deleteSelection", L"Delete" },
        { L"eventlist.eventList", L"Ctrl+E" }, { L"stage.stageView", L"F11" },
        { L"settings.open", L"Ctrl+Comma" }, { L"app.onlineHelp", L"F1" },
        { L"app.commandPalette", L"Ctrl+Shift+P" },
        { L"transport.playStop", L"Space" }, { L"transport.stop", L"Num 0" },
        { L"transport.stepBarBack", L"Num -" }, { L"transport.stepBarForward", L"Num +" },
        { L"record.record", L"Num *" }, { L"tempo.loop", L"Num /" } })
    {
        VERIFY_IS_TRUE(registry.Effective(id) == std::vector{ Keys(keys) }, id);
        if (std::wstring_view{ id } == L"edit.selectAll")
        {
            VERIFY_IS_FALSE(ShortcutRefusalNote(registry, id, Keys(keys)).has_value(), id);
        }
    }
    std::vector<commandkit::Shortcut> const redo{ Keys(L"Ctrl+Y"), Keys(L"Ctrl+Shift+Z") };
    VERIFY_IS_TRUE(registry.Effective(L"edit.redo") == redo);
    // Home and End also have a Ctrl form, so the buttons' keys and a laptop keyboard's both work.
    std::vector<commandkit::Shortcut> const start{ Keys(L"Home"), Keys(L"Ctrl+Home") };
    std::vector<commandkit::Shortcut> const end{ Keys(L"End"), Keys(L"Ctrl+End") };
    VERIFY_IS_TRUE(registry.Effective(L"transport.goToStart") == start);
    VERIFY_IS_TRUE(registry.Effective(L"transport.goToSongEnd") == end);
    // The speed commands have no stock key.
    for (auto const id : { L"transport.speedSlower", L"transport.speedFaster", L"transport.speedNormal" })
    {
        VERIFY_IS_TRUE(registry.Effective(id).empty(), id);
    }
    // Alt+F4 remains native active-window close, not an app-wide exit from a floating pane.
    VERIFY_IS_TRUE(registry.Effective(L"file.closeWindow").empty());

    VERIFY_ARE_EQUAL(size_t{ 12 }, std::size(DockingDefaults));
    for (auto const& [id, keys] : DockingDefaults) { Add(registry, id, keys); }
    auto const registered = registry.Commands();
    VERIFY_ARE_EQUAL(sequencerCount + std::size(DockingDefaults), registered.size());
    VERIFY_ARE_EQUAL(std::wstring{ DockingDefaults[0].first }, registered.at(sequencerCount)->id);
    for (auto const& conflict : registry.FindConflicts())
    {
        VERIFY_IS_TRUE(conflict.commandId != L"app.commandPalette" &&
            conflict.otherCommandId != L"app.commandPalette", conflict.reason.c_str());
        if (conflict.kind != commandkit::Conflict::Kind::App) { continue; }
        bool const firstDocking = conflict.commandId.starts_with(L"window.");
        bool const secondDocking = conflict.otherCommandId.starts_with(L"window.");
        VERIFY_IS_TRUE(firstDocking == secondDocking, conflict.reason.c_str());
    }
    KeyChord const paletteKey{ 'P', true, true, false, false };
    for (auto const area : { FocusArea::Main, FocusArea::EventList, FocusArea::StagePane })
    {
        for (auto const part : { FocusedPart::Other, FocusedPart::Text, FocusedPart::OwnKeys,
            FocusedPart::PageKeys, FocusedPart::Timeline, FocusedPart::Launcher,
            FocusedPart::ClipEditor, FocusedPart::PatternEditor, FocusedPart::TrackFlag })
        {
            auto const expected = area == FocusArea::StagePane ? KeyRoute::StageLeavesOut :
                part == FocusedPart::Text ? KeyRoute::FocusedPart : KeyRoute::Shortcut;
            VERIFY_IS_TRUE(RouteKey({ area, part, true }, paletteKey) == expected);
        }
    }
    registry.SetOverride(L"edit.redo", { Keys(L"Ctrl+Shift+Q") });
    auto const saved = registry.OverridesToJson();
    registry.ClearAllOverrides();
    VERIFY_IS_TRUE(registry.LoadOverrides(saved));
    VERIFY_IS_TRUE(registry.Effective(L"edit.redo") == std::vector{ Keys(L"Ctrl+Shift+Q") });
}

void SequencerShortcutsTests::StatusBarKeysMatchTheWholePendingShortcut()
{
    StatusBarCommands commands{};
    auto& registry = commands.Registry;
    // Two shortcuts with the same second key, one for the app and one for docking.
    registry.SetOverride(L"eventlist.eventList", { Keys(L"Ctrl+K, Ctrl+E") });
    registry.SetOverride(L"window.closePane", { Keys(L"Ctrl+J, Ctrl+E") });
    auto const ctrlK = Chord(L"Ctrl+K");
    auto const ctrlJ = Chord(L"Ctrl+J");
    auto const ctrlE = Chord(L"Ctrl+E");

    // A first key only starts a shortcut, so neither one is blocked.
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, ctrlK) == StatusBarKeyUse::Registry);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, ctrlJ) == StatusBarKeyUse::Registry);

    // Ctrl+K, Ctrl+E in the status bar opens the Event List.
    VERIFY_IS_TRUE(registry.HandleKey(ctrlK, {}) == commandkit::KeyResult::Waiting);
    VERIFY_IS_TRUE(StatusBarKey(registry, ctrlK, ctrlE) == StatusBarKeyUse::Registry);
    VERIFY_IS_TRUE(registry.HandleKey(ctrlE, {}) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE(commands.Ran == std::vector{ ApplicationCommand::ShowEventList });

    // Ctrl+J in a pane, then Ctrl+E in the status bar: Close Pane is blocked, and the window
    // cancels the wait, so the pane that had focus stays open.
    VERIFY_IS_TRUE(registry.HandleKey(ctrlJ, { L"pane:pane.arrangement" }) == commandkit::KeyResult::Waiting);
    VERIFY_IS_TRUE(StatusBarKey(registry, ctrlJ, ctrlE) == StatusBarKeyUse::Blocked);
    registry.CancelPending();
    VERIFY_IS_TRUE(registry.PendingText().empty());
    VERIFY_IS_TRUE(registry.HandleKey(ctrlE, {}) == commandkit::KeyResult::NotHandled);
    VERIFY_IS_TRUE(commands.Docking.empty());
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Ran.size());

    // From a pane, the same two keys close it.
    VERIFY_IS_TRUE(registry.HandleKey(ctrlJ, { L"pane:pane.arrangement" }) == commandkit::KeyResult::Waiting);
    VERIFY_IS_TRUE(registry.HandleKey(ctrlE, { L"pane:pane.arrangement" }) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE(commands.Docking == std::vector<std::wstring>{ L"window.closePane" });

    // When the window doesn't know the first key, any docking shortcut the key ends is blocked.
    VERIFY_IS_TRUE(registry.HandleKey(ctrlK, {}) == commandkit::KeyResult::Waiting);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, ctrlE) == StatusBarKeyUse::Blocked);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+Q")) == StatusBarKeyUse::Registry);
    registry.CancelPending();
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Ran.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, commands.Docking.size());
}

void SequencerShortcutsTests::StatusBarFocusKeysFollowTheirCommands()
{
    StatusBarCommands commands{};
    auto& registry = commands.Registry;
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"F6")) == StatusBarKeyUse::FirstStop);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Shift+F6")) == StatusBarKeyUse::LastStop);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+Tab")) == StatusBarKeyUse::Switcher);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+Shift+Tab")) == StatusBarKeyUse::SwitcherBack);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+F4")) == StatusBarKeyUse::Blocked);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+Page Down")) == StatusBarKeyUse::Blocked);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+Comma")) == StatusBarKeyUse::Registry);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Space")) == StatusBarKeyUse::Registry);

    // The commands' own keys count, not F6: here Ctrl+K, N moves focus and F6 is free.
    registry.SetOverride(L"window.nextGroup", { Keys(L"Ctrl+K, N") });
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"F6")) == StatusBarKeyUse::Registry);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+K")) == StatusBarKeyUse::Registry);
    VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), {}) == commandkit::KeyResult::Waiting);
    VERIFY_IS_TRUE(StatusBarKey(registry, Chord(L"Ctrl+K"), Chord(L"N")) == StatusBarKeyUse::FirstStop);
    VERIFY_IS_TRUE(StatusBarKey(registry, Chord(L"Ctrl+J"), Chord(L"N")) == StatusBarKeyUse::Registry);
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"N")) == StatusBarKeyUse::Blocked);
    registry.CancelPending();

    // Two docking commands on one key don't move focus.
    registry.SetOverride(L"window.closePane", { Keys(L"Shift+F6") });
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Shift+F6")) == StatusBarKeyUse::Blocked);

    // While the registry captures keys, nothing runs, so the key goes to it.
    registry.SetKeyCapture([](commandkit::KeyChord) {});
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+Tab")) == StatusBarKeyUse::Registry);
    registry.SetKeyCapture({});
    VERIFY_IS_TRUE(StatusBarKey(registry, std::nullopt, Chord(L"Ctrl+Tab")) == StatusBarKeyUse::Switcher);
    VERIFY_IS_TRUE(commands.Ran.empty());
    VERIFY_IS_TRUE(commands.Docking.empty());
}

namespace
{
    // The pane menu and the group menu at their default keys (DockCommands.cpp in the windowing
    // library, lines 782 and 783), running a stand-in that notes the command, like the other
    // docking stand-ins in StatusBarCommands.
    void AddPaneMenuCommands(_Inout_ StatusBarCommands& commands)
    {
        for (auto const& [id, keys] : { std::pair{ L"window.paneMenu", L"Alt+Minus" }, { L"window.groupMenu", L"Shift+Alt+Minus" } })
        {
            commandkit::CommandInfo info{};
            info.id = id;
            info.name = id;
            info.defaults.push_back(Keys(keys));
            VERIFY_IS_TRUE(commands.Registry.Register(std::move(info),
                std::function<void()>{ [&commands, id = std::wstring{ id }] { commands.Docking.push_back(id); } }));
        }
    }

    KeyChord RoutedChord(_In_ commandkit::KeyChord const& chord) noexcept
    {
        return KeyChord{ chord.key, (chord.modifiers & commandkit::Ctrl) != 0, (chord.modifiers & commandkit::Shift) != 0,
            (chord.modifiers & commandkit::Alt) != 0, (chord.modifiers & commandkit::Win) != 0 };
    }

    KeyRoute ShellRoute(_In_ commandkit::CommandRegistry const& registry, _In_ FocusedPart part,
        _In_ commandkit::KeyChord chord, _In_ FocusArea area = FocusArea::Main)
    {
        return RouteShellKey(registry, FocusState{ area, part, false }, chord);
    }
}

void SequencerShortcutsTests::PaneMenuKeysOpenTheirMenusFromABox()
{
    StatusBarCommands commands{};
    AddPaneMenuCommands(commands);
    auto& registry = commands.Registry;
    auto const paneMenu = Chord(L"Alt+Minus");
    auto const groupMenu = Chord(L"Shift+Alt+Minus");

    // A box takes every key, so these two never left it.
    VERIFY_IS_TRUE(RouteKey({ FocusArea::Main, FocusedPart::Text, false }, RoutedChord(paneMenu)) == KeyRoute::FocusedPart);
    VERIFY_IS_TRUE(RouteKey({ FocusArea::Main, FocusedPart::Text, false }, RoutedChord(groupMenu)) == KeyRoute::FocusedPart);

    // Now they go on to the registry, which runs the menu commands as it does outside a box.
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, paneMenu) == KeyRoute::Shortcut);
    VERIFY_IS_TRUE(registry.HandleKey(paneMenu, { L"pane:pane.script" }) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, groupMenu) == KeyRoute::Shortcut);
    VERIFY_IS_TRUE(registry.HandleKey(groupMenu, { L"pane:pane.script" }) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE((commands.Docking == std::vector<std::wstring>{ L"window.paneMenu", L"window.groupMenu" }));
    VERIFY_IS_TRUE(commands.Ran.empty());

    // The Event list's boxes work the same, and the Stage view still leaves out every key but its own.
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, paneMenu, FocusArea::EventList) == KeyRoute::Shortcut);
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, paneMenu, FocusArea::StagePane) == KeyRoute::StageLeavesOut);
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Other, paneMenu, FocusArea::StagePane) == KeyRoute::StageLeavesOut);
}

void SequencerShortcutsTests::BoxesAndPartsKeepEveryOtherKey()
{
    StatusBarCommands commands{};
    AddPaneMenuCommands(commands);
    auto& registry = commands.Registry;

    // Typing, editing, the app's keys and the other docking keys stay with a box. So do F7 and F8
    // with a modifier: only the plain keys are the footswitch.
    for (auto const keys : { L"A", L"Minus", L"Shift+Minus", L"Ctrl+Minus", L"Space", L"Delete", L"Home", L"Enter", L"Tab", L"Esc",
        L"Ctrl+Z", L"Ctrl+Shift+P", L"Alt+A", L"Alt+F4", L"Alt+Enter", L"F6", L"Ctrl+Tab", L"Ctrl+F4", L"Ctrl+Page Down",
        L"Shift+F7", L"Ctrl+F8", L"Alt+F7", L"Shift+Alt+F8" })
    {
        VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(keys)) == KeyRoute::FocusedPart, keys);
    }

    // The Ctrl and Alt keys together are AltGr on many keyboards. The Windows key isn't for typing, but
    // isn't the menu's either.
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(L"Ctrl+Alt+Minus")) == KeyRoute::FocusedPart);
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, commandkit::KeyChord{ VK_OEM_MINUS, commandkit::Alt | commandkit::Win }) ==
        KeyRoute::FocusedPart);

    // The footswitch steps the setlist from a box in every area, as before. With a modifier the
    // keys aren't the footswitch: the Stage view leaves them out and a box keeps them.
    for (auto const area : { FocusArea::Main, FocusArea::EventList, FocusArea::StagePane })
    {
        for (auto const keys : { L"F7", L"F8" })
        {
            VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(keys), area) == KeyRoute::SetlistStep, keys);
        }
        for (auto const keys : { L"Shift+F7", L"Ctrl+F8", L"Alt+F7", L"Shift+Alt+F8" })
        {
            auto const chord = Chord(keys);
            VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, chord, area) ==
                (area == FocusArea::StagePane ? KeyRoute::StageLeavesOut : KeyRoute::FocusedPart), keys);
            VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, chord, area) ==
                RouteKey({ area, FocusedPart::Text, false }, RoutedChord(chord)), keys);
        }
    }

    // Only a box changes. Every other part, and the Stage view and the Event list, route as RouteKey says.
    for (auto const area : { FocusArea::Main, FocusArea::EventList, FocusArea::StagePane })
    {
        for (auto const part : { FocusedPart::Other, FocusedPart::OwnKeys, FocusedPart::PageKeys, FocusedPart::Timeline,
            FocusedPart::Launcher, FocusedPart::ClipEditor, FocusedPart::PatternEditor, FocusedPart::StagePad, FocusedPart::TrackFlag })
        {
            for (auto const keys : { L"Alt+Minus", L"Shift+Alt+Minus", L"Space", L"Enter", L"Delete", L"Ctrl+Z", L"A", L"F7", L"F8",
                L"Shift+F7", L"Ctrl+F8", L"Alt+F7", L"Shift+Alt+F8" })
            {
                auto const chord = Chord(keys);
                VERIFY_IS_TRUE(ShellRoute(registry, part, chord, area) == RouteKey({ area, part, false }, RoutedChord(chord)), keys);
            }
        }
    }

    // The Event list keeps the keys it uses for itself, even from a menu command's key.
    registry.SetOverride(L"window.paneMenu", { Keys(L"Alt+Enter") });
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(L"Alt+Enter"), FocusArea::EventList) == KeyRoute::FocusedPart);
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(L"Alt+Enter"), FocusArea::Main) == KeyRoute::Shortcut);
}

void SequencerShortcutsTests::PaneMenuKeysFollowSavedChangesAndOtherCommands()
{
    StatusBarCommands commands{};
    AddPaneMenuCommands(commands);
    auto& registry = commands.Registry;
    auto const inBox = [&](std::wstring_view keys) { return ShellRoute(registry, FocusedPart::Text, Chord(keys)); };

    // A saved change moves the key: the new one leaves the box, and the old one stays in it.
    registry.SetOverride(L"window.paneMenu", { Keys(L"Alt+K") });
    VERIFY_IS_TRUE(inBox(L"Alt+K") == KeyRoute::Shortcut);
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::FocusedPart);
    VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Alt+K"), {}) == commandkit::KeyResult::Handled);
    VERIFY_IS_TRUE((commands.Docking == std::vector<std::wstring>{ L"window.paneMenu" }));
    registry.ClearOverride(L"window.paneMenu");
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::Shortcut);

    // A command with no shortcut leaves its old key to the box.
    registry.SetOverride(L"window.groupMenu", {});
    VERIFY_IS_TRUE(inBox(L"Shift+Alt+Minus") == KeyRoute::FocusedPart);
    registry.ClearOverride(L"window.groupMenu");
    VERIFY_IS_TRUE(inBox(L"Shift+Alt+Minus") == KeyRoute::Shortcut);

    // A key that types or edits stays with the box, even when a menu command has it. Outside a box
    // the same key still opens the menu.
    for (auto const keys : { L"M", L"Shift+M", L"Space", L"Ctrl+M", L"Ctrl+Alt+M" })
    {
        registry.SetOverride(L"window.paneMenu", { Keys(keys) });
        VERIFY_IS_TRUE(inBox(keys) == KeyRoute::FocusedPart, keys);
        VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Other, Chord(keys)) == KeyRoute::Shortcut, keys);
    }

    // A two-key shortcut works outside a box only.
    registry.SetOverride(L"window.paneMenu", { Keys(L"Alt+M, X") });
    VERIFY_IS_TRUE(inBox(L"Alt+M") == KeyRoute::FocusedPart);
    registry.ClearOverride(L"window.paneMenu");

    // Another command on the key keeps it in the box, in any scope and as the start of a two-key shortcut.
    Add(registry, L"test.scoped", L"Alt+Minus", L"pane:pane.arrangement");
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::FocusedPart);
    VERIFY_IS_TRUE(registry.Unregister(L"test.scoped"));
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::Shortcut);
    Add(registry, L"test.twoKeys", L"Alt+Minus, X");
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::FocusedPart);
    VERIFY_IS_TRUE(registry.Unregister(L"test.twoKeys"));
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::Shortcut);

    // While the registry captures keys or waits for a second key, the box keeps the key.
    registry.SetKeyCapture([](commandkit::KeyChord) {});
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::FocusedPart);
    registry.SetKeyCapture({});
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::Shortcut);
    registry.SetOverride(L"eventlist.eventList", { Keys(L"Ctrl+K, Ctrl+E") });
    VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), {}) == commandkit::KeyResult::Waiting);
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::FocusedPart);
    registry.CancelPending();
    VERIFY_IS_TRUE(inBox(L"Alt+Minus") == KeyRoute::Shortcut);

    // A menu command that works in one scope only isn't trusted to run from here.
    commandkit::CommandRegistry scoped{};
    Add(scoped, L"window.paneMenu", L"Alt+Minus", L"pane:pane.arrangement");
    VERIFY_IS_TRUE(ShellRoute(scoped, FocusedPart::Text, Chord(L"Alt+Minus")) == KeyRoute::FocusedPart);
}

void SequencerShortcutsTests::NativeBoxAltKeysStayWithTheBoxEvenWhenSaved()
{
    StatusBarCommands commands{};
    AddPaneMenuCommands(commands);
    auto& registry = commands.Registry;

    // The Alt keys a text box, a rich text box or a combo box uses itself: Backspace undoes, and
    // with Shift redoes; the number pad's digits and plus start typing a character by its code, and
    // the digits 0 to 9 and A to F finish a hexadecimal one; X turns a code into its character; Up
    // and Down open and close a combo box's list. A combo box is a box (FocusedPart::Text) too.
    commandkit::KeyChord const native[]{
        { VK_BACK, commandkit::Alt }, { VK_BACK, commandkit::Alt | commandkit::Shift },
        { VK_NUMPAD0, commandkit::Alt }, { VK_NUMPAD5, commandkit::Alt }, { VK_NUMPAD9, commandkit::Alt | commandkit::Shift },
        { VK_ADD, commandkit::Alt }, { VK_ADD, commandkit::Alt | commandkit::Shift },
        { '0', commandkit::Alt }, { '9', commandkit::Alt }, { 'A', commandkit::Alt }, { 'F', commandkit::Alt | commandkit::Shift },
        { 'X', commandkit::Alt },
        { VK_UP, commandkit::Alt }, { VK_DOWN, commandkit::Alt }, { VK_DOWN, commandkit::Alt | commandkit::Shift },
    };
    for (auto const id : { L"window.paneMenu", L"window.groupMenu" })
    {
        for (auto const& chord : native)
        {
            auto const shortcut = commandkit::Shortcut{ { chord } };
            auto const text = L"key " + std::to_wstring(chord.key) + L", modifiers " + std::to_wstring(chord.modifiers);
            registry.SetOverride(id, { shortcut });

            // The box keeps the key. The saved shortcut is untouched and still opens the menu outside a box.
            VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, chord) == KeyRoute::FocusedPart, text.c_str());
            VERIFY_IS_TRUE(registry.Effective(id) == std::vector{ shortcut }, text.c_str());
            VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Other, chord) == KeyRoute::Shortcut, text.c_str());
            VERIFY_IS_TRUE(registry.HandleKey(chord, {}) == commandkit::KeyResult::Handled, text.c_str());
        }
        registry.ClearOverride(id);
    }
    VERIFY_ARE_EQUAL(size_t{ std::size(native) } * 2, commands.Docking.size());

    // With the saved keys cleared, the defaults work in a box again, and so does a saved key no control uses.
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(L"Alt+Minus")) == KeyRoute::Shortcut);
    VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(L"Shift+Alt+Minus")) == KeyRoute::Shortcut);
    for (auto const keys : { L"Alt+K", L"Alt+M", L"Shift+Alt+P", L"Alt+F9" })
    {
        registry.SetOverride(L"window.paneMenu", { Keys(keys) });
        VERIFY_IS_TRUE(ShellRoute(registry, FocusedPart::Text, Chord(keys)) == KeyRoute::Shortcut, keys);
    }
}

void SequencerShortcutsTests::StoreRoundTripsAndResets()
{
    TempFolder folder{};
    auto const file = ShortcutsFileIn(folder.Path());
    VERIFY_IS_TRUE(file == folder.Path() / ShortcutsFolder / ShortcutsFileName);

    // A missing file is no change.
    {
        commandkit::CommandRegistry registry{};
        Add(registry, L"test.command", L"Ctrl+Q");
        SequencerShortcutStore store{ registry, file };
        VERIFY_IS_TRUE(store.Load());
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutFileProblem::None), static_cast<int>(store.Problem()));
        VERIFY_IS_FALSE(store.Unreadable());
        VERIFY_IS_FALSE(registry.IsOverridden(L"test.command"));

        // The folder is made when the file is first saved.
        registry.SetOverride(L"test.command", { Keys(L"Ctrl+W") });
        VERIFY_IS_TRUE(store.Save());
        VERIFY_ARE_EQUAL(static_cast<int>(ShortcutFileProblem::None), static_cast<int>(store.Problem()));
        VERIFY_IS_TRUE(std::filesystem::exists(file));
    }

    commandkit::CommandRegistry registry{};
    Add(registry, L"test.command", L"Ctrl+Q");
    Add(registry, L"test.other", L"Ctrl+Shift+Q");
    SequencerShortcutStore store{ registry, file };
    VERIFY_IS_TRUE(store.Load());
    VERIFY_IS_TRUE(registry.Effective(L"test.command") == (std::vector<commandkit::Shortcut>{ Keys(L"Ctrl+W") }));

    // Reset puts back the default and saves.
    VERIFY_IS_TRUE(store.Reset(L"test.command"));
    VERIFY_IS_FALSE(registry.IsOverridden(L"test.command"));
    VERIFY_IS_TRUE(registry.Effective(L"test.command") == (std::vector<commandkit::Shortcut>{ Keys(L"Ctrl+Q") }));
    {
        commandkit::CommandRegistry reread{};
        Add(reread, L"test.command", L"Ctrl+Q");
        SequencerShortcutStore check{ reread, file };
        VERIFY_IS_TRUE(check.Load());
        VERIFY_IS_FALSE(reread.IsOverridden(L"test.command"));
    }

    // No shortcut at all is an override too, and ResetAll clears every one.
    registry.SetOverride(L"test.command", {});
    registry.SetOverride(L"test.other", { Keys(L"Ctrl+Shift+W") });
    VERIFY_IS_TRUE(store.Save());
    {
        commandkit::CommandRegistry reread{};
        Add(reread, L"test.command", L"Ctrl+Q");
        SequencerShortcutStore check{ reread, file };
        VERIFY_IS_TRUE(check.Load());
        VERIFY_IS_TRUE(reread.IsOverridden(L"test.command"));
        VERIFY_IS_TRUE(reread.Effective(L"test.command").empty());
    }

    VERIFY_IS_TRUE(store.ResetAll());
    VERIFY_IS_FALSE(registry.IsOverridden(L"test.command"));
    VERIFY_IS_FALSE(registry.IsOverridden(L"test.other"));
    {
        commandkit::CommandRegistry reread{};
        Add(reread, L"test.other", L"Ctrl+Shift+Q");
        SequencerShortcutStore check{ reread, file };
        VERIFY_IS_TRUE(check.Load());
        VERIFY_IS_FALSE(reread.IsOverridden(L"test.other"));
    }
}

void SequencerShortcutsTests::StoreKeepsAnUnreadableFile()
{
    TempFolder folder{};
    auto const file = folder.Path() / ShortcutsFileName;
    std::string const unreadable{ "not the shortcuts file" };
    WriteBytes(file, unreadable);

    commandkit::CommandRegistry registry{};
    Add(registry, L"test.command", L"Ctrl+Q");
    SequencerShortcutStore store{ registry, file };

    // The defaults stay in use, and the file is left alone.
    VERIFY_IS_FALSE(store.Load());
    VERIFY_IS_TRUE(store.Unreadable());
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutFileProblem::Unreadable), static_cast<int>(store.Problem()));
    VERIFY_IS_TRUE(*ShortcutFileProblemResourceKey(store.Problem()) != L'\0');
    VERIFY_IS_FALSE(registry.IsOverridden(L"test.command"));
    VERIFY_IS_TRUE(unreadable == ReadBytes(file));

    auto const copy = store.UnreadableCopy();
    VERIFY_IS_TRUE(copy.parent_path() == file.parent_path());
    VERIFY_ARE_NOT_EQUAL(copy.filename().wstring(), file.filename().wstring());
    VERIFY_ARE_EQUAL(file.extension().wstring(), copy.extension().wstring());

    // If the copy can't be made, nothing is written. A folder where the copy goes stops it.
    std::filesystem::create_directories(copy);
    registry.SetOverride(L"test.command", { Keys(L"Ctrl+W") });
    VERIFY_IS_FALSE(store.Save());
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutFileProblem::CopyFailed), static_cast<int>(store.Problem()));
    VERIFY_IS_TRUE(static_cast<bool>(store.Error()));
    VERIFY_IS_TRUE(store.Unreadable());
    VERIFY_IS_TRUE(unreadable == ReadBytes(file));

    // Once it can, the file is copied aside, then replaced.
    std::filesystem::remove(copy);
    VERIFY_IS_TRUE(store.Save());
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutFileProblem::None), static_cast<int>(store.Problem()));
    VERIFY_IS_FALSE(static_cast<bool>(store.Error()));
    VERIFY_IS_FALSE(store.Unreadable());
    VERIFY_IS_TRUE(unreadable == ReadBytes(copy));

    commandkit::CommandRegistry reread{};
    Add(reread, L"test.command", L"Ctrl+Q");
    SequencerShortcutStore check{ reread, file };
    VERIFY_IS_TRUE(check.Load());
    VERIFY_IS_TRUE(reread.Effective(L"test.command") == (std::vector<commandkit::Shortcut>{ Keys(L"Ctrl+W") }));

    // A later save doesn't copy the readable file over the kept one.
    registry.SetOverride(L"test.command", { Keys(L"Ctrl+E") });
    VERIFY_IS_TRUE(store.Save());
    VERIFY_IS_TRUE(unreadable == ReadBytes(copy));
}

void SequencerShortcutsTests::StoreKeepsAFileItCantCheck()
{
    TempFolder folder{};
    auto const file = folder.Path() / ShortcutsFileName;
    auto const raw = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    DWORD closeError{ ERROR_SUCCESS };
    auto close = [&closeError](void* handle) noexcept
    {
        if (!CloseHandle(handle))
        {
            closeError = GetLastError();
        }
    };
    std::unique_ptr<void, decltype(close)> handle{ raw == INVALID_HANDLE_VALUE ? nullptr : raw, close };
    VERIFY_IS_NOT_NULL(handle.get());
    constexpr char bytes[]{ R"({"format":1,"overrides":{"test.command":["Ctrl+E"]}})" };
    DWORD written{};
    VERIFY_WIN32_BOOL_SUCCEEDED(WriteFile(handle.get(), bytes, static_cast<DWORD>(sizeof(bytes) - 1), &written, nullptr));
    VERIFY_ARE_EQUAL(static_cast<DWORD>(sizeof(bytes) - 1), written);

    // A held delete-pending file makes metadata access fail without changing permissions.
    FILE_DISPOSITION_INFO disposition{ TRUE };
    VERIFY_WIN32_BOOL_SUCCEEDED(SetFileInformationByHandle(handle.get(), FileDispositionInfo, &disposition, sizeof(disposition)));
    std::error_code statusError{};
    VERIFY_IS_FALSE(std::filesystem::exists(file, statusError));
    VERIFY_IS_TRUE(static_cast<bool>(statusError));

    commandkit::CommandRegistry registry{};
    Add(registry, L"test.command", L"Ctrl+Q");
    registry.SetOverride(L"test.command", { Keys(L"Ctrl+W") });
    SequencerShortcutStore store{ registry, file };
    VERIFY_IS_FALSE(store.Load());
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutFileProblem::Unreadable), static_cast<int>(store.Problem()));
    VERIFY_IS_TRUE(*ShortcutFileProblemResourceKey(store.Problem()) != L'\0');
    VERIFY_IS_FALSE(store.Detail().empty());
    VERIFY_IS_TRUE(store.Unreadable());
    VERIFY_IS_TRUE(registry.Effective(L"test.command") == (std::vector<commandkit::Shortcut>{ Keys(L"Ctrl+W") }));

    // A failed backup check must stop the save before any write.
    VERIFY_IS_FALSE(store.Save());
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutFileProblem::CopyFailed), static_cast<int>(store.Problem()));
    VERIFY_IS_TRUE(static_cast<bool>(store.Error()));
    VERIFY_IS_TRUE(store.Unreadable());
    VERIFY_IS_TRUE(registry.Effective(L"test.command") == (std::vector<commandkit::Shortcut>{ Keys(L"Ctrl+W") }));

    handle.reset();
    VERIFY_ARE_EQUAL(DWORD{ ERROR_SUCCESS }, closeError);
    VERIFY_IS_FALSE(std::filesystem::exists(file, statusError));
    VERIFY_IS_FALSE(static_cast<bool>(statusError));
}

void SequencerShortcutsTests::ShortcutsTabIsAllOrNothing()
{
    {
        settingskit::Catalog catalog{};
        VERIFY_IS_TRUE(AddSequencerShortcutsTab(catalog, EchoKey));

        auto const area = catalog.FindArea(settingsids::KeyboardArea);
        VERIFY_IS_NOT_NULL(area);
        if (area)
        {
            VERIFY_IS_FALSE(area->title.empty());
            VERIFY_IS_FALSE(area->glyph.empty());
        }

        auto const tab = catalog.FindTab(settingsids::ShortcutsTab);
        VERIFY_IS_NOT_NULL(tab);
        if (tab)
        {
            VERIFY_ARE_EQUAL(std::wstring{ settingsids::KeyboardArea }, tab->area);
            VERIFY_ARE_EQUAL(std::wstring{ settingsids::ShortcutsPage }, tab->custom);
            VERIFY_IS_FALSE(tab->title.empty());
        }

        // Only once.
        VERIFY_IS_FALSE(AddSequencerShortcutsTab(catalog, EchoKey));
        VERIFY_ARE_EQUAL(size_t{ 1 }, catalog.Areas().size());
    }

    // No text: nothing is added.
    {
        settingskit::Catalog catalog{};
        VERIFY_IS_FALSE(AddSequencerShortcutsTab(catalog, {}));
        VERIFY_IS_FALSE(AddSequencerShortcutsTab(catalog, [](std::wstring_view) { return std::wstring{}; }));
        VERIFY_IS_TRUE(catalog.Areas().empty());
        VERIFY_IS_NULL(catalog.FindTab(settingsids::ShortcutsTab));
    }

    // A tab title missing after the area's was found: still nothing.
    {
        settingskit::Catalog catalog{};
        auto const areaOnly = [](std::wstring_view key) { return key == L"SettingsAreaKeyboard" ? std::wstring{ key } : std::wstring{}; };
        VERIFY_IS_FALSE(AddSequencerShortcutsTab(catalog, areaOnly));
        VERIFY_IS_TRUE(catalog.Areas().empty());
    }

    // An area that's already there is reused.
    {
        settingskit::Catalog catalog{};
        VERIFY_IS_TRUE(catalog.AddArea(settingskit::Area{ settingsids::KeyboardArea, L"Keys", L"", L"\uE765" }));
        VERIFY_IS_TRUE(AddSequencerShortcutsTab(catalog, EchoKey));
        VERIFY_ARE_EQUAL(size_t{ 1 }, catalog.Areas().size());
        VERIFY_ARE_EQUAL(std::wstring{ L"Keys" }, catalog.Areas().front().title);
    }
}
