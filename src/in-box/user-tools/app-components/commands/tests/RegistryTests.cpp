// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the command registry: registering, groups, overrides and their file, every kind of
// conflict, and turning key presses into commands.

#include "pch.h"

#include "CommandRegistry.h"

#include <memory>

using namespace commandkit;

namespace
{
    Shortcut Keys(_In_ wchar_t const* text)
    {
        auto shortcut = ParseShortcut(text);
        VERIFY_IS_TRUE(shortcut.has_value());
        return shortcut.value_or(Shortcut{});
    }

    KeyChord Chord(_In_ wchar_t const* text)
    {
        return Keys(text).chords.at(0);
    }

    CommandInfo Command(_In_ wchar_t const* id, _In_ wchar_t const* name, _In_ std::vector<Shortcut> defaults, _In_ wchar_t const* scope = L"", _In_ wchar_t const* group = L"Test")
    {
        CommandInfo info;
        info.id = id;
        info.name = name;
        info.group = group;
        info.defaults = std::move(defaults);
        info.scope = scope;
        return info;
    }

    size_t Count(_In_ std::vector<Conflict> const& conflicts, _In_ Conflict::Kind kind, _In_ std::wstring const& commandId = {})
    {
        return static_cast<size_t>(std::count_if(conflicts.begin(), conflicts.end(), [&](Conflict const& c)
        {
            return c.kind == kind && (commandId.empty() || c.commandId == commandId);
        }));
    }

    void VerifyReason(_In_ std::vector<Conflict> const& conflicts, _In_ Conflict::Kind kind, _In_ wchar_t const* reason)
    {
        bool found = std::any_of(conflicts.begin(), conflicts.end(), [&](Conflict const& c) { return c.kind == kind && c.reason == reason; });

        if (!found)
        {
            for (auto const& c : conflicts)
            {
                WEX::Logging::Log::Comment(c.reason.c_str());
            }

            WEX::Logging::Log::Comment(WEX::Common::String().Format(L"missing: %s", reason));
        }

        VERIFY_IS_TRUE(found);
    }

    // A folder next to the test DLL for files the tests write.
    std::filesystem::path TestFolder()
    {
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&TestFolder), &module);
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(module, path, MAX_PATH);
        return std::filesystem::path(path).parent_path() / L"test-files";
    }
}

class RegistryTests : public WEX::TestClass<RegistryTests>
{
public:
    TEST_CLASS(RegistryTests);

    TEST_METHOD(CommandsRegisterOnceInOrder)
    {
        CommandRegistry registry;
        VERIFY_IS_TRUE(registry.Register(Command(L"b", L"B", {})));
        VERIFY_IS_TRUE(registry.Register(Command(L"a", L"A", {})));
        VERIFY_IS_FALSE(registry.Register(Command(L"a", L"Another A", {})));
        VERIFY_IS_FALSE(registry.Register(Command(L"", L"No id", {})));

        auto commands = registry.Commands();
        VERIFY_ARE_EQUAL(commands.size(), 2u);
        VERIFY_IS_TRUE(commands[0]->id == L"b");
        VERIFY_IS_TRUE(commands[1]->id == L"a");
        VERIFY_IS_TRUE(registry.Find(L"a")->name == L"A");
        VERIFY_IS_NULL(registry.Find(L"c"));
    }

    TEST_METHOD(GroupsListEveryPathWithItsParents)
    {
        CommandRegistry registry;
        registry.Register(Command(L"1", L"1", {}, L"", L"Window > Panes"));
        registry.Register(Command(L"2", L"2", {}, L"", L"Transport"));
        registry.Register(Command(L"3", L"3", {}, L"", L"Window > Layouts"));
        registry.Register(Command(L"4", L"4", {}, L"", L"Window>Panes"));
        registry.Register(Command(L"5", L"5", {}, L"", L""));
        registry.Register(Command(L"6", L"6", {}, L"", L"Window Extras"));

        std::vector<std::wstring> expected = { L"Transport", L"Window", L"Window > Layouts", L"Window > Panes", L"Window Extras" };
        VERIFY_IS_TRUE(registry.Groups() == expected);
    }

    TEST_METHOD(OverridesReplaceTheDefaults)
    {
        CommandRegistry registry;
        registry.Register(Command(L"save", L"Save", { Keys(L"Ctrl+S") }));

        VERIFY_IS_FALSE(registry.IsOverridden(L"save"));
        VERIFY_IS_TRUE(registry.Effective(L"save") == std::vector<Shortcut>{ Keys(L"Ctrl+S") });

        registry.SetOverride(L"save", { Keys(L"Ctrl+Shift+S"), Keys(L"F12") });
        VERIFY_IS_TRUE(registry.IsOverridden(L"save"));
        VERIFY_ARE_EQUAL(registry.Effective(L"save").size(), 2u);

        // No shortcut at all is an override too.
        registry.SetOverride(L"save", {});
        VERIFY_IS_TRUE(registry.IsOverridden(L"save"));
        VERIFY_IS_TRUE(registry.Effective(L"save").empty());

        registry.ClearOverride(L"save");
        VERIFY_IS_FALSE(registry.IsOverridden(L"save"));
        VERIFY_IS_TRUE(registry.Effective(L"save") == std::vector<Shortcut>{ Keys(L"Ctrl+S") });

        registry.SetOverride(L"save", {});
        registry.SetOverride(L"other", { Keys(L"F2") });
        registry.ClearAllOverrides();
        VERIFY_IS_FALSE(registry.IsOverridden(L"save"));
        VERIFY_IS_FALSE(registry.IsOverridden(L"other"));
    }

    TEST_METHOD(OverridesFileReadsBackTheSame)
    {
        CommandRegistry registry;
        registry.Register(Command(L"window.nextPane", L"Next pane", { Keys(L"F6") }));
        registry.Register(Command(L"app.save", L"Save", { Keys(L"Ctrl+S") }));
        registry.SetOverride(L"window.nextPane", { Keys(L"Ctrl+F6"), Keys(L"Ctrl+K, Ctrl+N") });
        registry.SetOverride(L"app.save", {});
        registry.SetOverride(L"future.command", { Keys(L"Ctrl+Num +") });

        auto json = registry.OverridesToJson();
        WEX::Logging::Log::Comment(json.c_str());

        CommandRegistry other;
        std::wstring error;
        VERIFY_IS_TRUE(other.LoadOverrides(json, &error));
        VERIFY_IS_TRUE(other.IsOverridden(L"app.save"));
        VERIFY_IS_TRUE(other.Effective(L"app.save").empty());
        VERIFY_IS_TRUE(other.Effective(L"window.nextPane") == registry.Effective(L"window.nextPane"));
        VERIFY_IS_TRUE(other.Effective(L"future.command") == std::vector<Shortcut>{ Keys(L"Ctrl+Num +") });
        VERIFY_IS_TRUE(other.OverridesToJson() == json);
    }

    TEST_METHOD(OverridesFileHasTheDocumentedShape)
    {
        CommandRegistry registry;
        VERIFY_IS_TRUE(registry.LoadOverrides(LR"({"format": 1, "overrides": {"window.nextPane": ["F6"], "app.save": []}})"));
        VERIFY_IS_TRUE(registry.Effective(L"window.nextPane") == std::vector<Shortcut>{ Keys(L"F6") });
        VERIFY_IS_TRUE(registry.IsOverridden(L"app.save"));

        std::wstring expected = L"{\n  \"format\": 1,\n  \"overrides\": {\n    \"app.save\": [],\n    \"window.nextPane\": [\"F6\"]\n  }\n}\n";
        VERIFY_IS_TRUE(registry.OverridesToJson() == expected);

        CommandRegistry empty;
        std::wstring error;
        VERIFY_IS_TRUE(empty.LoadOverrides(empty.OverridesToJson(), &error));
    }

    TEST_METHOD(OverridesApplyWhenTheCommandRegistersLater)
    {
        CommandRegistry registry;
        VERIFY_IS_TRUE(registry.LoadOverrides(LR"({"format": 1, "overrides": {"explorer.sort": ["Ctrl+Alt+S"]}})"));
        VERIFY_IS_NULL(registry.Find(L"explorer.sort"));

        int runs = 0;
        registry.Register(Command(L"explorer.sort", L"Sort", { Keys(L"S") }), [&] { runs++; });
        VERIFY_IS_TRUE(registry.Effective(L"explorer.sort") == std::vector<Shortcut>{ Keys(L"Ctrl+Alt+S") });
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+Alt+S"), {}) == KeyResult::Handled);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"S"), {}) == KeyResult::NotHandled);
        VERIFY_ARE_EQUAL(runs, 1);
    }

    TEST_METHOD(KeysThisVersionCantReadAreKeptAsTheyWere)
    {
        CommandRegistry registry;
        registry.Register(Command(L"app.save", L"Save", { Keys(L"Ctrl+S") }));
        VERIFY_IS_TRUE(registry.LoadOverrides(LR"({"format": 1, "overrides": {"app.save": ["Ctrl+Hyperspace", "F2"]}})"));

        VERIFY_IS_FALSE(registry.IsOverridden(L"app.save"));
        VERIFY_IS_TRUE(registry.Effective(L"app.save") == std::vector<Shortcut>{ Keys(L"Ctrl+S") });
        VERIFY_IS_TRUE(registry.OverridesToJson().find(L"\"app.save\": [\"Ctrl+Hyperspace\", \"F2\"]") != std::wstring::npos);

        registry.SetOverride(L"app.save", { Keys(L"F3") });
        VERIFY_IS_TRUE(registry.OverridesToJson().find(L"Hyperspace") == std::wstring::npos);
    }

    TEST_METHOD(BadOverridesFilesChangeNothing)
    {
        CommandRegistry registry;
        registry.SetOverride(L"keep", { Keys(L"F2") });

        wchar_t const* bad[] = {
            L"",
            L"not json",
            L"[]",
            LR"({"overrides": {}})",
            LR"({"format": 2, "overrides": {}})",
            LR"({"format": 1})",
            LR"({"format": 1, "overrides": []})",
            LR"({"format": 1, "overrides": {"a": "F2"}})",
            LR"({"format": 1, "overrides": {"a": [5]}})",
        };

        for (auto json : bad)
        {
            std::wstring error;
            VERIFY_IS_FALSE(registry.LoadOverrides(json, &error));
            VERIFY_IS_FALSE(error.empty());
            WEX::Logging::Log::Comment(error.c_str());
        }

        VERIFY_IS_TRUE(registry.Effective(L"keep") == std::vector<Shortcut>{ Keys(L"F2") });
    }

    TEST_METHOD(OverridesSaveToAFileAndLoadBack)
    {
        auto path = TestFolder() / L"overrides.json";
        std::error_code ec;
        std::filesystem::remove(path, ec);

        CommandRegistry registry;
        registry.SetOverride(L"window.nextPane", { Keys(L"Ctrl+K, Ctrl+M") });

        // No file yet: nothing to load, and nothing is lost.
        VERIFY_IS_TRUE(registry.LoadOverridesFile(path));
        VERIFY_IS_TRUE(registry.IsOverridden(L"window.nextPane"));

        VERIFY_IS_TRUE(registry.SaveOverridesFile(path));

        CommandRegistry other;
        VERIFY_IS_TRUE(other.LoadOverridesFile(path));
        VERIFY_IS_TRUE(other.Effective(L"window.nextPane") == std::vector<Shortcut>{ Keys(L"Ctrl+K, Ctrl+M") });

        std::filesystem::remove_all(TestFolder(), ec);
    }

    TEST_METHOD(AnOverridesFileThatCantBeCheckedChangesNothing)
    {
        auto const path = TestFolder().parent_path() / (L"uncheckable-overrides-" +
            std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".json");
        auto const raw = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE,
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
        std::unique_ptr<void, decltype(close)> file{ raw == INVALID_HANDLE_VALUE ? nullptr : raw, close };
        VERIFY_IS_NOT_NULL(file.get());
        constexpr char bytes[]{ R"({"format":1,"overrides":{"keep":["F3"]}})" };
        DWORD written{};
        VERIFY_WIN32_BOOL_SUCCEEDED(WriteFile(file.get(), bytes, static_cast<DWORD>(sizeof(bytes) - 1), &written, nullptr));
        VERIFY_ARE_EQUAL(static_cast<DWORD>(sizeof(bytes) - 1), written);

        // A held delete-pending file makes metadata access fail without changing permissions.
        FILE_DISPOSITION_INFO disposition{ TRUE };
        VERIFY_WIN32_BOOL_SUCCEEDED(SetFileInformationByHandle(file.get(), FileDispositionInfo, &disposition, sizeof(disposition)));

        std::error_code check;
        VERIFY_IS_FALSE(std::filesystem::exists(path, check));
        VERIFY_IS_TRUE(static_cast<bool>(check));

        CommandRegistry registry;
        registry.SetOverride(L"keep", { Keys(L"F2") });

        std::wstring error;
        VERIFY_IS_FALSE(registry.LoadOverridesFile(path, &error));
        VERIFY_IS_FALSE(error.empty());
        VERIFY_IS_TRUE(registry.Effective(L"keep") == std::vector<Shortcut>{ Keys(L"F2") });

        file.reset();
        VERIFY_ARE_EQUAL(DWORD{ ERROR_SUCCESS }, closeError);
        VERIFY_IS_FALSE(std::filesystem::exists(path, check));
        VERIFY_IS_FALSE(static_cast<bool>(check));
    }

    TEST_METHOD(SameKeysInTheAppConflict)
    {
        CommandRegistry registry;
        registry.Register(Command(L"pane.close", L"Close pane", { Keys(L"Ctrl+W") }));
        registry.Register(Command(L"app.close", L"Close project", { Keys(L"Ctrl+W") }));
        registry.Register(Command(L"app.open", L"Open", { Keys(L"Ctrl+O") }));

        auto conflicts = registry.FindConflicts();
        VERIFY_ARE_EQUAL(conflicts.size(), 2u);
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"pane.close"), 1u);
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"app.close"), 1u);
        VerifyReason(conflicts, Conflict::Kind::App, L"Close pane also uses Ctrl+W");
        VerifyReason(conflicts, Conflict::Kind::App, L"Close project also uses Ctrl+W");
        VERIFY_IS_TRUE(conflicts[0].otherCommandId == L"app.close");

        // Changing one of them clears it.
        registry.SetOverride(L"app.close", { Keys(L"Ctrl+Shift+W") });
        VERIFY_IS_TRUE(registry.FindConflicts().empty());
    }

    TEST_METHOD(ScopesOverlapOnlyWhenBothCanApplyAtOnce)
    {
        CommandRegistry registry;
        registry.Register(Command(L"tracks.mute", L"Mute track", { Keys(L"M") }, L"pane:tracks"));
        registry.Register(Command(L"explorer.move", L"Move item", { Keys(L"M") }, L"pane:explorer"));
        VERIFY_IS_TRUE(registry.FindConflicts().empty());

        registry.Register(Command(L"tracks.mark", L"Add marker", { Keys(L"M") }, L"pane:tracks"));
        auto conflicts = registry.FindConflicts();
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App), 2u);
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"explorer.move"), 0u);

        // A command for everywhere overlaps every pane.
        registry.Register(Command(L"app.metronome", L"Metronome", { Keys(L"M") }));
        conflicts = registry.FindConflicts();
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"app.metronome"), 3u);
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"explorer.move"), 1u);

        VERIFY_ARE_EQUAL(registry.ConflictsFor(Keys(L"M"), L"pane:editor").size(), 1u);
        VERIFY_ARE_EQUAL(registry.ConflictsFor(Keys(L"M"), L"").size(), 4u);
        VERIFY_ARE_EQUAL(registry.ConflictsFor(Keys(L"M"), L"pane:explorer", L"explorer.move").size(), 1u);
    }

    TEST_METHOD(OneChordThatStartsAnotherCommandsTwoChordsConflicts)
    {
        CommandRegistry registry;
        registry.Register(Command(L"edit.cut", L"Cut line", { Keys(L"Ctrl+K") }));
        registry.Register(Command(L"edit.comment", L"Comment", { Keys(L"Ctrl+K, Ctrl+C") }));
        registry.Register(Command(L"edit.uncomment", L"Uncomment", { Keys(L"Ctrl+K, Ctrl+U") }));

        auto conflicts = registry.FindConflicts();
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"edit.cut"), 2u);
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"edit.comment"), 1u);
        VERIFY_ARE_EQUAL(Count(conflicts, Conflict::Kind::App, L"edit.uncomment"), 1u);
        VerifyReason(conflicts, Conflict::Kind::App, L"Comment uses Ctrl+K, Ctrl+C, which starts with Ctrl+K");
        VerifyReason(conflicts, Conflict::Kind::App, L"Cut line uses Ctrl+K, so Ctrl+K, Ctrl+C can't be used");

        // Two-chord shortcuts that only share their first chord are fine.
        registry.SetOverride(L"edit.cut", { Keys(L"Ctrl+L") });
        VERIFY_IS_TRUE(registry.FindConflicts().empty());
    }

    TEST_METHOD(KeysWindowsKeepsConflict)
    {
        CommandRegistry registry;
        auto windows = [&](wchar_t const* keys) { return Count(registry.ConflictsFor(Keys(keys), L""), Conflict::Kind::Windows); };

        VERIFY_ARE_EQUAL(windows(L"Win+E"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Win+Left"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Alt+Tab"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Shift+Alt+Tab"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Alt+Tab"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Alt+Esc"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Alt+F4"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Alt+Space"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Esc"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Shift+Esc"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Alt+Delete"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Print Screen"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Shift+Print Screen"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Caps Lock"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Caps Lock"), 1u);
        VERIFY_ARE_EQUAL(windows(L"Alt+Tab, A"), 1u);

        VERIFY_ARE_EQUAL(windows(L"Insert"), 0u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+Tab"), 0u);
        VERIFY_ARE_EQUAL(windows(L"Alt+F5"), 0u);
        VERIFY_ARE_EQUAL(windows(L"Ctrl+K, Alt+Tab"), 0u);

        VerifyReason(registry.ConflictsFor(Keys(L"Alt+Tab"), L""), Conflict::Kind::Windows, L"Windows uses Alt+Tab to switch apps");

        registry.Register(Command(L"bad", L"Bad", { Keys(L"Win+E") }));
        auto conflicts = registry.FindConflicts();
        VERIFY_ARE_EQUAL(conflicts.size(), 1u);
        VERIFY_IS_TRUE(conflicts[0].kind == Conflict::Kind::Windows && conflicts[0].commandId == L"bad");
    }

    TEST_METHOD(KeysEveryAppKeepsConflictUnlessTheCommandIsTheStandardOne)
    {
        CommandRegistry registry;
        auto expected = [&](wchar_t const* keys) { return Count(registry.ConflictsFor(Keys(keys), L""), Conflict::Kind::Expected); };

        for (auto keys : { L"Ctrl+C", L"Ctrl+X", L"Ctrl+V", L"Ctrl+Z", L"Ctrl+Y", L"Ctrl+A", L"Tab", L"Shift+Tab", L"Esc", L"Enter", L"Space", L"F1", L"F6", L"Shift+F6", L"F10", L"Shift+F10", L"Apps", L"Ctrl+F4", L"Ctrl+C, Ctrl+K" })
        {
            VERIFY_ARE_EQUAL(expected(keys), 1u);
        }

        VERIFY_ARE_EQUAL(expected(L"Ctrl+Shift+C"), 0u);
        VERIFY_ARE_EQUAL(expected(L"Ctrl+K, Ctrl+C"), 0u);
        VerifyReason(registry.ConflictsFor(Keys(L"Ctrl+C"), L""), Conflict::Kind::Expected, L"Every Windows app uses Ctrl+C for Copy");

        auto copy = Command(L"edit.copy", L"Copy", { Keys(L"Ctrl+C") });
        copy.standard = true;
        registry.Register(copy);
        registry.Register(Command(L"app.metronome", L"Metronome", { Keys(L"F6") }));

        auto conflicts = registry.FindConflicts();
        VERIFY_ARE_EQUAL(conflicts.size(), 1u);
        VERIFY_IS_TRUE(conflicts[0].commandId == L"app.metronome");
        VERIFY_IS_TRUE(conflicts[0].reason == L"Every Windows app uses F6 for moving to the next pane");

        VERIFY_ARE_EQUAL(Count(registry.ConflictsFor(Keys(L"Ctrl+Z"), L"", L"edit.copy"), Conflict::Kind::Expected), 0u);
        VERIFY_ARE_EQUAL(Count(registry.ConflictsFor(Keys(L"Ctrl+Z"), L"", L"app.metronome"), Conflict::Kind::Expected), 1u);
    }

    TEST_METHOD(OneChordShortcutsRun)
    {
        CommandRegistry registry;
        int saves = 0;
        registry.Register(Command(L"app.save", L"Save", { Keys(L"Ctrl+S"), Keys(L"F12") }), [&] { saves++; });

        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+S"), {}) == KeyResult::Handled);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"F12"), { L"pane:tracks" }) == KeyResult::Handled);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+Shift+S"), {}) == KeyResult::NotHandled);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"S"), {}) == KeyResult::NotHandled);
        VERIFY_ARE_EQUAL(saves, 2);
        VERIFY_IS_TRUE(registry.PendingText().empty());
    }

    TEST_METHOD(ScopeAliasesLetSeveralPanesShareCommands)
    {
        CommandRegistry registry;
        int copies = 0;
        registry.Register(Command(L"graph.copy", L"Copy nodes", { Keys(L"M") }, L"graph:editor"), [&] { copies++; });
        registry.Register(Command(L"tracks.mute", L"Mute track", { Keys(L"M") }, L"pane:tracks"));

        // Without an alias, no pane reaches the command.
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"M"), { L"pane:graphs" }) == KeyResult::NotHandled);

        registry.AddScopeAlias(L"pane:graphs", L"graph:editor");
        registry.AddScopeAlias(L"pane:patterns", L"graph:editor");
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"M"), { L"pane:graphs" }) == KeyResult::Handled);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"M"), { L"pane:patterns" }) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(copies, 2);
        VERIFY_IS_TRUE(registry.FindConflicts().empty());

        // A command in a pane meets the shared commands there.
        registry.Register(Command(L"patterns.mute", L"Mute pattern", { Keys(L"M") }, L"pane:patterns"));
        VERIFY_ARE_EQUAL(Count(registry.FindConflicts(), Conflict::Kind::App), 2u);

        registry.RemoveScopeAlias(L"pane:patterns", L"graph:editor");
        VERIFY_IS_TRUE(registry.FindConflicts().empty());
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"M"), { L"pane:graphs" }) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(copies, 3);
    }

    TEST_METHOD(TwoChordShortcutsWaitForTheSecondKey)
    {
        CommandRegistry registry;
        int comments = 0;
        int saves = 0;
        registry.Register(Command(L"edit.comment", L"Comment", { Keys(L"Ctrl+K, Ctrl+C") }), [&] { comments++; });
        registry.Register(Command(L"app.save", L"Save", { Keys(L"Ctrl+S") }), [&] { saves++; });

        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), {}) == KeyResult::Waiting);
        VERIFY_IS_TRUE(registry.PendingText() == L"Ctrl+K was pressed. Waiting for the second key.");

        // Pressing Ctrl again on its own on the way to the second chord changes nothing.
        VERIFY_IS_TRUE(registry.HandleKey(KeyChord{ VK_CONTROL, Ctrl }, {}) == KeyResult::Waiting);
        VERIFY_IS_TRUE(registry.HandleKey(KeyChord{ VK_LCONTROL, Ctrl }, {}) == KeyResult::Waiting);

        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+C"), {}) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(comments, 1);
        VERIFY_IS_TRUE(registry.PendingText().empty());

        // A second key that doesn't finish a shortcut cancels, and isn't used for anything else.
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), {}) == KeyResult::Waiting);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+S"), {}) == KeyResult::NotHandled);
        VERIFY_ARE_EQUAL(saves, 0);
        VERIFY_IS_TRUE(registry.PendingText().empty());
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+S"), {}) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(saves, 1);

        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), {}) == KeyResult::Waiting);
        registry.CancelPending();
        VERIFY_IS_TRUE(registry.PendingText().empty());
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+C"), {}) == KeyResult::NotHandled);
        VERIFY_ARE_EQUAL(comments, 1);

        VERIFY_IS_TRUE(registry.HandleKey(KeyChord{ VK_SHIFT, Shift }, {}) == KeyResult::NotHandled);
    }

    TEST_METHOD(OneChordWinsOverATwoChordStartInTheSameScope)
    {
        CommandRegistry registry;
        int cuts = 0;
        registry.Register(Command(L"edit.comment", L"Comment", { Keys(L"Ctrl+K, Ctrl+C") }), [] {});
        registry.Register(Command(L"edit.cut", L"Cut line", { Keys(L"Ctrl+K") }), [&] { cuts++; });

        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), {}) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(cuts, 1);
    }

    TEST_METHOD(TheInnermostScopeWins)
    {
        CommandRegistry registry;
        std::vector<std::wstring> ran;
        registry.Register(Command(L"app.metronome", L"Metronome", { Keys(L"M") }), [&] { ran.push_back(L"app"); });
        registry.Register(Command(L"tracks.mute", L"Mute track", { Keys(L"M") }, L"pane:tracks"), [&] { ran.push_back(L"tracks"); });
        registry.Register(Command(L"clip.mute", L"Mute clip", { Keys(L"M") }, L"clip"), [&] { ran.push_back(L"clip"); });
        registry.Register(Command(L"tracks.zoom", L"Zoom", { Keys(L"Ctrl+K, Z") }, L"pane:tracks"), [&] { ran.push_back(L"zoom"); });

        registry.HandleKey(Chord(L"M"), { L"clip", L"pane:tracks" });
        registry.HandleKey(Chord(L"M"), { L"pane:tracks" });
        registry.HandleKey(Chord(L"M"), { L"pane:explorer" });
        registry.HandleKey(Chord(L"M"), {});

        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), { L"pane:explorer" }) == KeyResult::NotHandled);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), { L"clip", L"pane:tracks" }) == KeyResult::Waiting);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Z"), { L"clip", L"pane:tracks" }) == KeyResult::Handled);

        std::vector<std::wstring> expected = { L"clip", L"tracks", L"app", L"app", L"zoom" };
        VERIFY_IS_TRUE(ran == expected);
    }

    TEST_METHOD(CommandsThatCantRunAreSkipped)
    {
        CommandRegistry registry;
        bool canMute = false;
        std::vector<std::wstring> ran;
        registry.Register(Command(L"app.metronome", L"Metronome", { Keys(L"M") }), [&] { ran.push_back(L"app"); });
        registry.Register(Command(L"tracks.mute", L"Mute track", { Keys(L"M") }, L"pane:tracks"), [&] { ran.push_back(L"tracks"); }, [&] { return canMute; });
        registry.Register(Command(L"tracks.nothing", L"Not wired up", { Keys(L"N") }, L"pane:tracks"));

        registry.HandleKey(Chord(L"M"), { L"pane:tracks" });
        canMute = true;
        registry.HandleKey(Chord(L"M"), { L"pane:tracks" });
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"N"), { L"pane:tracks" }) == KeyResult::NotHandled);

        std::vector<std::wstring> expected = { L"app", L"tracks" };
        VERIFY_IS_TRUE(ran == expected);
    }

    TEST_METHOD(ACaptureTakesKeysInsteadOfCommands)
    {
        CommandRegistry registry;
        int saves = 0;
        registry.Register(Command(L"app.save", L"Save", { Keys(L"Ctrl+S") }), [&] { saves++; });
        registry.Register(Command(L"edit.comment", L"Comment", { Keys(L"Ctrl+K, Ctrl+C") }), [] {});

        // A pending first chord is dropped when a capture starts.
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+K"), {}) == KeyResult::Waiting);

        std::vector<KeyChord> captured;
        registry.SetKeyCapture([&](KeyChord chord)
        {
            captured.push_back(chord);

            if (chord.key == VK_ESCAPE)
            {
                registry.SetKeyCapture({}); // ending the capture from inside it is fine
            }
        });

        VERIFY_IS_TRUE(registry.Capturing());
        VERIFY_IS_TRUE(registry.PendingText().empty());
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+S"), {}) == KeyResult::Handled);
        VERIFY_IS_TRUE(registry.HandleKey(KeyChord{ VK_CONTROL, Ctrl }, {}) == KeyResult::NotHandled);
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Esc"), {}) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(saves, 0);
        VERIFY_ARE_EQUAL(captured.size(), 2u);
        VERIFY_IS_TRUE(captured[0] == Chord(L"Ctrl+S"));

        VERIFY_IS_FALSE(registry.Capturing());
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+S"), {}) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(saves, 1);
    }

    TEST_METHOD(UnregisterKeepsOverridesAndRunsAlive)
    {
        CommandRegistry registry;
        int changes = 0;
        auto token = registry.AddCommandsListener([&] { changes++; });
        int runs = 0;
        registry.Register(Command(L"toolbar.button.octave", L"Octave up", {}), [&] { runs++; });
        VERIFY_ARE_EQUAL(changes, 1);
        registry.SetOverride(L"toolbar.button.octave", { Keys(L"Ctrl+1") });

        // A command can take itself out while it runs (a button's Remove, run from its own key).
        CommandInfo removeSelf = Command(L"toolbar.removeSelf", L"Remove self", {});
        registry.Register(removeSelf, [&](Context& c) -> Task
        {
            registry.Unregister(L"toolbar.removeSelf");
            c.Say(L"Removed.");
            co_return {};
        });
        VERIFY_ARE_EQUAL(changes, 2);

        auto run = registry.Start(L"toolbar.removeSelf");
        VERIFY_IS_TRUE(run->State() == RunState::Done);
        VERIFY_ARE_EQUAL(run->Info().name, std::wstring(L"Remove self"));
        VERIFY_ARE_EQUAL(run->Message(), std::wstring(L"Removed."));
        VERIFY_IS_NULL(registry.Find(L"toolbar.removeSelf"));
        VERIFY_ARE_EQUAL(changes, 3);

        VERIFY_IS_TRUE(registry.Unregister(L"toolbar.button.octave"));
        VERIFY_IS_FALSE(registry.Unregister(L"toolbar.button.octave"));
        VERIFY_ARE_EQUAL(changes, 4);
        VERIFY_IS_NULL(registry.Find(L"toolbar.button.octave"));
        VERIFY_IS_NULL(registry.FindByName(L"OctaveUp"));
        VERIFY_IS_TRUE(registry.Commands().empty());
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+1"), {}) == KeyResult::NotHandled);

        // Registered again under a new name (a rename), it keeps its keys and its line name follows the name.
        registry.Register(Command(L"toolbar.button.octave", L"Octave down", {}), [&] { runs++; });
        VERIFY_IS_TRUE(registry.HandleKey(Chord(L"Ctrl+1"), {}) == KeyResult::Handled);
        VERIFY_ARE_EQUAL(runs, 1);
        VERIFY_ARE_EQUAL(registry.Find(L"toolbar.button.octave")->lineName, std::wstring(L"OctaveDown"));

        registry.RemoveListener(token);
        registry.Unregister(L"toolbar.button.octave");
        VERIFY_ARE_EQUAL(changes, 5);
    }
};
