// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerShortcutsTests.h"
#include "SequencerShortcuts.h"
#include "AppCommand.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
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

    void Add(_Inout_ commandkit::CommandRegistry& registry, _In_ std::wstring const& id, _In_ std::wstring_view keys)
    {
        commandkit::CommandInfo info{};
        info.id = id;
        info.name = id;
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
        VERIFY_ARE_EQUAL(entry.Place == ShortcutPlace::EventList, !ShortcutPlaceFocus(entry.Place, entry.Kind).has_value());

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
        if (command.DefaultKey.key == 0)
        {
            continue;
        }

        auto const finding = FindingFor(findings, command.Id);
        VERIFY_IS_NOT_NULL(finding, std::wstring{ command.Id }.c_str());
        if (finding)
        {
            VERIFY_ARE_EQUAL(static_cast<int>(ShortcutParity::Matches), static_cast<int>(finding->Kind), finding->CommandId.c_str());
            VERIFY_ARE_EQUAL(commandkit::ToText(command.DefaultKey), finding->Registered);
        }
    }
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
    VERIFY_ARE_EQUAL(std::wstring{ L"Page Up" }, finding->Documented);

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

    // One finding for each id.
    for (size_t index = 0; index < findings.size(); ++index)
    {
        for (size_t other = index + 1; other < findings.size(); ++other)
        {
            VERIFY_ARE_NOT_EQUAL(findings[index].CommandId, findings[other].CommandId);
        }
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

    // F7 and F8 without Ctrl step the setlist first, so no other command can have them. Shift
    // doesn't change that: the routing ignores it.
    for (auto const keys : { L"F8", L"F7", L"Shift+F8" })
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
    auto file = folder.Path();
    while (file.native().size() <= 32767)
    {
        file /= std::wstring(200, L'a');
    }
    file /= ShortcutsFileName;

    // A path beyond the Windows limit makes the shared loader's status query fail.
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
