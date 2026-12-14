// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the command palette's list: which commands match, in what order, with which keys,
// and what it says about commands that can't run.

#include "pch.h"

#include "CommandPalette.h"
#include "CommandRegistry.h"

#include <stdexcept>
#include <string>
#include <vector>

using namespace commandkit;

namespace
{
    Shortcut Keys(_In_ wchar_t const* text)
    {
        auto shortcut = ParseShortcut(text);
        VERIFY_IS_TRUE(shortcut.has_value());
        return shortcut.value_or(Shortcut{});
    }

    CommandInfo Command(_In_ wchar_t const* id, _In_ wchar_t const* name, _In_ wchar_t const* group, _In_ std::vector<Shortcut> defaults = {})
    {
        CommandInfo info;
        info.id = id;
        info.name = name;
        info.group = group;
        info.defaults = std::move(defaults);
        return info;
    }

    std::vector<std::wstring> Ids(_In_ std::vector<PaletteEntry> const& entries)
    {
        std::vector<std::wstring> ids{};
        for (auto const& entry : entries) { ids.push_back(entry.id); }
        return ids;
    }

    void VerifyIds(_In_ std::vector<PaletteEntry> const& entries, _In_ std::vector<std::wstring> const& expected)
    {
        auto const ids = Ids(entries);
        if (ids != expected)
        {
            std::wstring got{};
            for (auto const& id : ids) { got += id + L" "; }
            WEX::Logging::Log::Comment((L"Got: " + got).c_str());
        }
        VERIFY_IS_TRUE(ids == expected);
    }

    // A small File menu, registered in this order.
    void Register(_In_ CommandRegistry& registry, _In_ bool* canExport = nullptr)
    {
        VERIFY_IS_TRUE(registry.Register(Command(L"file.open", L"Open", L"File", { Keys(L"Ctrl+O") }), [] {}));
        VERIFY_IS_TRUE(registry.Register(Command(L"file.save", L"Save", L"File", { Keys(L"Ctrl+S") }), [] {}));
        VERIFY_IS_TRUE(registry.Register(Command(L"file.saveAs", L"Save as", L"File"), [] {}));
        VERIFY_IS_TRUE(registry.Register(Command(L"file.importMusicXml", L"Import MusicXML score", L"File"), [] {}));
        VERIFY_IS_TRUE(registry.Register(Command(L"file.exportMusicXml", L"Export MusicXML score", L"File"), [] {},
            [canExport] { return !canExport || *canExport; }));
        VERIFY_IS_TRUE(registry.Register(Command(L"transport.playStop", L"Play or stop", L"Transport", { Keys(L"Space") }), [] {}));
    }
}

class CommandPaletteTests : public WEX::TestClass<CommandPaletteTests>
{
public:
    TEST_CLASS(CommandPaletteTests);

    TEST_METHOD(NothingTypedListsEveryCommandInOrder)
    {
        CommandRegistry registry;
        Register(registry);
        VerifyIds(FindCommands(registry, L""), { L"file.open", L"file.save", L"file.saveAs", L"file.importMusicXml", L"file.exportMusicXml", L"transport.playStop" });
        VerifyIds(FindCommands(registry, L"   "), { L"file.open", L"file.save", L"file.saveAs", L"file.importMusicXml", L"file.exportMusicXml", L"transport.playStop" });
    }

    TEST_METHOD(NamesThatStartWithItComeFirst)
    {
        CommandRegistry registry;
        Register(registry);

        // "Save" and "Save as" start with it, ignoring case. Nothing else has it.
        VerifyIds(FindCommands(registry, L"SA"), { L"file.save", L"file.saveAs" });

        // A word of the name starts with it: both scores, in the order they were registered.
        VerifyIds(FindCommands(registry, L"music"), { L"file.importMusicXml", L"file.exportMusicXml" });

        // Every word starts a word of the name, in any order: only Export.
        VerifyIds(FindCommands(registry, L"score export"), { L"file.exportMusicXml" });

        // A name that starts with it beats one that only has it as a word.
        VerifyIds(FindCommands(registry, L"s"), { L"file.save", L"file.saveAs", L"file.importMusicXml", L"file.exportMusicXml", L"transport.playStop" });
    }

    TEST_METHOD(NameMatchesComeBeforeGroupIdAndKeyMatches)
    {
        CommandRegistry registry;
        Register(registry);

        // Inside a word of the name ("MusicXML") still beats only the group, id or keys.
        auto const xml = FindCommands(registry, L"xml");
        VerifyIds(xml, { L"file.importMusicXml", L"file.exportMusicXml" });

        // Only the group has it: every File command, in order.
        VerifyIds(FindCommands(registry, L"file"), { L"file.open", L"file.save", L"file.saveAs", L"file.importMusicXml", L"file.exportMusicXml" });

        // The keys and the id are searched too.
        VerifyIds(FindCommands(registry, L"space"), { L"transport.playStop" });
        VerifyIds(FindCommands(registry, L"playstop"), { L"transport.playStop" });

        // A word found nowhere leaves the command out.
        VerifyIds(FindCommands(registry, L"save zebra"), {});
    }

    TEST_METHOD(EntriesCarryTheFullNameGroupAndCurrentKeys)
    {
        CommandRegistry registry;
        Register(registry);

        auto entries = FindCommands(registry, L"save");
        VERIFY_ARE_EQUAL(size_t{ 2 }, entries.size());
        VERIFY_ARE_EQUAL(std::wstring(L"Save"), entries[0].name);
        VERIFY_ARE_EQUAL(std::wstring(L"File"), entries[0].group);
        VERIFY_ARE_EQUAL(DisplayText(Keys(L"Ctrl+S")), entries[0].keys);
        VERIFY_ARE_EQUAL(std::wstring{}, entries[1].keys);
        VERIFY_ARE_EQUAL(std::wstring{}, entries[0].whyNot);

        // The keys are the user's, not the defaults.
        registry.SetOverride(L"file.save", { Keys(L"F12"), Keys(L"Ctrl+S") });
        entries = FindCommands(registry, L"save");
        VERIFY_ARE_EQUAL(DisplayText(Keys(L"F12")) + L" or " + DisplayText(Keys(L"Ctrl+S")), entries[0].keys);
    }

    TEST_METHOD(CommandsThatCantRunSayWhyOrAreLeftOut)
    {
        CommandRegistry registry;
        bool canExport = false;
        Register(registry, &canExport);

        // The registry's own check, when the app gives none.
        auto entries = FindCommands(registry, L"export");
        VERIFY_ARE_EQUAL(size_t{ 1 }, entries.size());
        VERIFY_IS_FALSE(entries[0].whyNot.empty());

        PaletteQuery query{};
        query.onlyAvailable = true;
        VERIFY_ARE_EQUAL(size_t{ 0 }, FindCommands(registry, L"export", query).size());

        // The app's check wins: it knows the place the palette was opened from.
        query.onlyAvailable = false;
        query.whyNot = [](CommandInfo const& info) { return info.id == L"file.save" ? std::wstring(L"Nothing to save.") : std::wstring{}; };
        entries = FindCommands(registry, L"save", query);
        VERIFY_ARE_EQUAL(std::wstring(L"Nothing to save."), entries[0].whyNot);
        VERIFY_ARE_EQUAL(std::wstring{}, entries[1].whyNot);
        VERIFY_ARE_EQUAL(std::wstring{}, FindCommands(registry, L"export", query)[0].whyNot);

        // A check that fails lists the command as one that can't run.
        query.whyNot = [](CommandInfo const&) -> std::wstring { throw std::runtime_error("check failed"); };
        entries = FindCommands(registry, L"open", query);
        VERIFY_ARE_EQUAL(size_t{ 1 }, entries.size());
        VERIFY_IS_FALSE(entries[0].whyNot.empty());
    }

    TEST_METHOD(TheAppChoosesWhatIsListedAndHowMany)
    {
        CommandRegistry registry;
        Register(registry);

        PaletteQuery query{};
        query.include = [](CommandInfo const& info) { return info.group == L"File"; };
        VerifyIds(FindCommands(registry, L"", query), { L"file.open", L"file.save", L"file.saveAs", L"file.importMusicXml", L"file.exportMusicXml" });

        query.maximum = 2;
        VerifyIds(FindCommands(registry, L"", query), { L"file.open", L"file.save" });
    }
};
