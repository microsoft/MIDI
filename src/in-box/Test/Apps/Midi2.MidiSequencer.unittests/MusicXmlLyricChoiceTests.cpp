// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MusicXmlLyricChoiceTests.h"

#include "MusicXmlLyricChoice.h"

#include <climits>
#include <cwctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    using LyricStatus = MusicXmlLyricStatus;
    using LyricRule = MusicXmlLyricRule;
    using LyricProblem = MusicXmlLyricProblem;
    using GuardReason = MusicXmlLyricGuard;
    using LanguageOrigin = MusicXmlLanguageOrigin;

    MusicXmlLyricTextRun TextRun(_In_ std::wstring text, _In_ std::optional<std::wstring> language = std::nullopt)
    {
        return { std::move(text), std::move(language) };
    }

    MusicXmlLyricLanguageDefault LanguageDefault(_In_ std::optional<std::wstring> number, _In_ std::optional<std::wstring> name, _In_ std::wstring language)
    {
        return { std::move(number), std::move(name), std::move(language) };
    }

    MusicXmlNoteLyrics ReadNote(_In_ std::vector<MusicXmlLyricSource> sources, _In_ MusicXmlLyricLanguages const& languages = {})
    {
        return ReadMusicXmlNoteLyrics(std::move(sources), languages);
    }

    std::wstring_view Trimmed(_In_ std::wstring_view text) noexcept
    {
        while (!text.empty() && std::iswspace(text.front()))
        {
            text.remove_prefix(1);
        }

        while (!text.empty() && std::iswspace(text.back()))
        {
            text.remove_suffix(1);
        }

        return text;
    }

    // The import's choice before repeats and languages were looked at (ReadLyric in
    // MusicXmlImport.cpp), on plain data: the line numbered for this time through, then line 1,
    // then the first line with no number.
    std::optional<size_t> LegacyChoice(_In_ std::vector<MusicXmlLyricSource> const& sources, _In_ int pass)
    {
        std::optional<size_t> first{};
        std::optional<size_t> verseOne{};
        auto const wanted = std::to_wstring(pass);

        for (size_t i = 0; i < sources.size(); ++i)
        {
            auto const number = sources[i].Number.has_value() ? Trimmed(*sources[i].Number) : std::wstring_view{};

            if (number == wanted)
            {
                return i;
            }

            first = !first.has_value() && number.empty() ? std::optional<size_t>{ i } : first;
            verseOne = !verseOne.has_value() && number == L"1" ? std::optional<size_t>{ i } : verseOne;
        }

        return verseOne.has_value() ? verseOne : first;
    }

    void VerifyChoice(
        _In_ MusicXmlLyricChoice const& choice,
        _In_ std::optional<size_t> chosen,
        _In_ LyricRule rule,
        _In_ std::vector<LyricStatus> const& status)
    {
        VERIFY_IS_TRUE(choice.Chosen == chosen);
        VERIFY_IS_TRUE(choice.Rule == rule);
        VERIFY_IS_TRUE(choice.Status == status);
    }

    struct ExpectedDiagnostic
    {
        LyricProblem Kind{ LyricProblem::Tie };
        std::vector<size_t> Sources{};
        GuardReason Guard{ GuardReason::None };
        std::vector<size_t> Scopes{};
    };

    void VerifyDiagnostics(_In_ std::vector<MusicXmlLyricDiagnostic> const& actual, _In_ std::vector<ExpectedDiagnostic> const& expected)
    {
        VERIFY_ARE_EQUAL(expected.size(), actual.size());

        for (size_t i = 0; i < expected.size() && i < actual.size(); ++i)
        {
            Log::Comment(String().Format(L"Diagnostic %zu", i));
            VERIFY_IS_TRUE(actual[i].Problem == expected[i].Kind);
            VERIFY_IS_TRUE(actual[i].Guard == expected[i].Guard);
            VERIFY_IS_TRUE(actual[i].Sources == expected[i].Sources);
            VERIFY_IS_TRUE(actual[i].Scopes == expected[i].Scopes);
        }
    }

    std::optional<size_t> ScopeIndex(
        _In_ MusicXmlLyricLanguages const& languages,
        _In_ LanguageOrigin kind,
        _In_ std::wstring const& number,
        _In_ std::wstring const& name)
    {
        for (size_t i = 0; i < languages.Scopes.size(); ++i)
        {
            auto const& scope = languages.Scopes[i];

            if (scope.Kind == kind && scope.Number == number && scope.Name == name)
            {
                return i;
            }
        }

        return std::nullopt;
    }

    void VerifyLanguage(
        _In_ MusicXmlRunLanguage const& language,
        _In_ LanguageOrigin origin,
        _In_ std::wstring const& tag,
        _In_ std::optional<size_t> scope)
    {
        VERIFY_IS_TRUE(language.Origin == origin);
        VERIFY_ARE_EQUAL(tag, language.Language);
        VERIFY_IS_TRUE(language.Scope == scope);
    }
}

void MusicXmlLyricChoiceTests::LegacyUnknownLanguageRepeats()
{
    // Every mix of up to three lines, numbered in these ways, sung up to four times through: with
    // no languages, with one language in either case, and with one language from a default.
    std::vector<std::optional<std::wstring>> const numbers{ std::nullopt, L"", L" ", L"1", L" 1 ", L"2", L"3", L"01" };

    size_t checked{ 0 };
    size_t wrong{ 0 };

    for (int languages = 0; languages < 3; ++languages)
    {
        auto const defaults = languages == 2 ?
            ReadMusicXmlLyricLanguages(std::vector<MusicXmlLyricLanguageDefault>{ LanguageDefault(std::nullopt, std::nullopt, L"en") }) :
            MusicXmlLyricLanguages{};

        for (size_t count = 0; count <= 3; ++count)
        {
            size_t mixes{ 1 };

            for (size_t i = 0; i < count; ++i)
            {
                mixes *= numbers.size();
            }

            for (size_t mix = 0; mix < mixes; ++mix)
            {
                std::vector<MusicXmlLyricSource> sources{};
                auto rest = mix;

                for (size_t i = 0; i < count; ++i)
                {
                    MusicXmlLyricSource source{};
                    source.Id = L"line-" + std::to_wstring(i);
                    source.Number = numbers[rest % numbers.size()];
                    source.Runs.push_back(TextRun(L"la", languages == 1 ? std::optional<std::wstring>{ i % 2 == 0 ? L"en" : L"EN" } : std::nullopt));
                    rest /= numbers.size();
                    sources.push_back(std::move(source));
                }

                auto const note = ReadMusicXmlNoteLyrics(sources, defaults);

                for (int pass = 1; pass <= 4; ++pass)
                {
                    auto const choice = ChooseMusicXmlLyric(note, pass);
                    auto const expected = LegacyChoice(sources, pass);
                    auto guarded{ false };

                    for (auto const& diagnostic : choice.Diagnostics)
                    {
                        guarded = guarded || diagnostic.Problem == LyricProblem::LanguageGuard;
                    }

                    auto const marked = expected.has_value() ? choice.Status[*expected] == LyricStatus::Chosen : choice.Rule == LyricRule::None;
                    ++checked;

                    if (choice.Chosen != expected || guarded || !marked || !note.Diagnostics.empty())
                    {
                        if (wrong++ < 10)
                        {
                            Log::Comment(String().Format(L"Languages %d, %zu lines, mix %zu, pass %d: chose %d, the import chose %d",
                                languages, count, mix, pass,
                                choice.Chosen.has_value() ? static_cast<int>(*choice.Chosen) : -1,
                                expected.has_value() ? static_cast<int>(*expected) : -1));
                        }
                    }
                }
            }
        }
    }

    Log::Comment(String().Format(L"%zu choices checked", checked));
    VERIFY_ARE_EQUAL(size_t{ 0 }, wrong);
}

void MusicXmlLyricChoiceTests::ExplicitRepeatDifferentLanguageWins()
{
    // Line 2 is in Spanish and says it's for the second time through, so it's sung then. Line C
    // would have been the guess for the second time, and is in line 1's language.
    std::vector<MusicXmlLyricSource> const sources
    {
        { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Hello", L"en") } },
        { .Id = L"B", .Number = L"2", .TimeOnly = L"2", .Runs = { TextRun(L"Hola", L"es") } },
        { .Id = L"C", .Number = L"2", .Runs = { TextRun(L"Hi", L"en") } },
    };

    auto const note = ReadNote(sources);
    VerifyDiagnostics(note.Diagnostics, {});

    auto const second = ChooseMusicXmlLyric(note, 2);
    VERIFY_ARE_EQUAL(2, second.Pass);
    VerifyChoice(second, 1, LyricRule::TimeOnly, { LyricStatus::NotChosen, LyricStatus::Chosen, LyricStatus::NotChosen });
    VerifyDiagnostics(second.Diagnostics, {});

    VerifyChoice(ChooseMusicXmlLyric(note, 1), 0, LyricRule::PassNumber, { LyricStatus::Chosen, LyricStatus::TimeOnlyExcludes, LyricStatus::NotChosen });
    VerifyChoice(ChooseMusicXmlLyric(note, 3), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::TimeOnlyExcludes, LyricStatus::NotChosen });

    // Every lyric is kept as written.
    VERIFY_ARE_EQUAL(size_t{ 3 }, note.Lyrics.size());
    auto const& spanish = note.Lyrics[1];
    VERIFY_ARE_EQUAL(std::wstring{ L"B" }, spanish.Source.Id);
    VERIFY_IS_TRUE(spanish.Source.TimeOnly == std::optional<std::wstring>{ L"2" });
    VERIFY_ARE_EQUAL(std::wstring{ L"Hola" }, spanish.Source.Runs[0].Text);
    VERIFY_IS_TRUE(spanish.TimeOnly.Times == std::vector<std::wstring>{ L"2" });
    VERIFY_IS_TRUE(spanish.Known == std::vector<std::wstring>{ L"es" });
    VerifyLanguage(spanish.Languages[0], LanguageOrigin::Text, L"es", std::nullopt);

    // A time-only that names the first time through beats line 1 then, too.
    auto const both = ReadNote(
    {
        { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Hello", L"en") } },
        { .Id = L"B", .Number = L"2", .TimeOnly = L"1, 2", .Runs = { TextRun(L"Hola", L"es") } },
    });

    VerifyChoice(ChooseMusicXmlLyric(both, 1), 1, LyricRule::TimeOnly, { LyricStatus::NotChosen, LyricStatus::Chosen });
}

void MusicXmlLyricChoiceTests::NonmatchingTimeOnlyNeverFallsBack()
{
    // Line 1 is only for the first time through. The second time, the unnumbered line is sung,
    // not line 1, which the import used to fall back to.
    std::vector<MusicXmlLyricSource> const firstOnly
    {
        { .Id = L"A", .Number = L"1", .TimeOnly = L"1" },
        { .Id = L"B" },
    };

    auto const note = ReadNote(firstOnly);
    auto const second = ChooseMusicXmlLyric(note, 2);
    VerifyChoice(second, 1, LyricRule::Unnumbered, { LyricStatus::TimeOnlyExcludes, LyricStatus::Chosen });
    VERIFY_IS_TRUE(second.Reference == std::optional<size_t>{ 1 });
    VerifyDiagnostics(second.Diagnostics, {});
    VERIFY_IS_TRUE(LegacyChoice(firstOnly, 2) == std::optional<size_t>{ 0 });

    VerifyChoice(ChooseMusicXmlLyric(note, 1), 0, LyricRule::TimeOnly, { LyricStatus::Chosen, LyricStatus::NotChosen });

    // Line 2 is only for the first time through, so the second time sings line 1.
    std::vector<MusicXmlLyricSource> const numbered
    {
        { .Id = L"A", .Number = L"1" },
        { .Id = L"B", .Number = L"2", .TimeOnly = L"1" },
    };

    VerifyChoice(ChooseMusicXmlLyric(ReadNote(numbered), 2), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::TimeOnlyExcludes });
    VERIFY_IS_TRUE(LegacyChoice(numbered, 2) == std::optional<size_t>{ 1 });

    // Nothing is for the third time through, so nothing is sung.
    std::vector<MusicXmlLyricSource> const none
    {
        { .Id = L"A", .Number = L"1", .TimeOnly = L"1,2" },
        { .Id = L"B", .Number = L"2", .TimeOnly = L"2" },
    };

    auto const third = ChooseMusicXmlLyric(ReadNote(none), 3);
    VerifyChoice(third, std::nullopt, LyricRule::None, { LyricStatus::TimeOnlyExcludes, LyricStatus::TimeOnlyExcludes });
    VERIFY_IS_FALSE(third.Reference.has_value());
    VerifyDiagnostics(third.Diagnostics, { { LyricProblem::NoLyricChosen, { 0, 1 } } });
    VERIFY_IS_TRUE(LegacyChoice(none, 3) == std::optional<size_t>{ 0 });
}

void MusicXmlLyricChoiceTests::MalformedTimeOnlyRetainedNotSelected()
{
    // Out of order, a space before the comma, empty, and zero. Each is kept and never sung.
    std::vector<MusicXmlLyricSource> const malformed
    {
        { .Id = L"A", .Number = L"1", .TimeOnly = L"2,1", .Runs = { TextRun(L"one") } },
        { .Id = L"B", .Number = L"2", .TimeOnly = L"1 ,2", .Runs = { TextRun(L"two") } },
        { .Id = L"C", .TimeOnly = L"", .Runs = { TextRun(L"three") } },
        { .Id = L"D", .Number = L"1", .TimeOnly = L"0", .Runs = { TextRun(L"four") } },
    };

    auto const note = ReadNote(malformed);

    VerifyDiagnostics(note.Diagnostics,
    {
        { LyricProblem::MalformedTimeOnly, { 0 } },
        { LyricProblem::MalformedTimeOnly, { 1 } },
        { LyricProblem::MalformedTimeOnly, { 2 } },
        { LyricProblem::MalformedTimeOnly, { 3 } },
    });

    VERIFY_ARE_EQUAL(malformed.size(), note.Lyrics.size());

    for (size_t i = 0; i < malformed.size() && i < note.Lyrics.size(); ++i)
    {
        auto const& kept = note.Lyrics[i];
        VERIFY_IS_TRUE(kept.TimeOnly.State == MusicXmlTimeOnlyState::Malformed);
        VERIFY_IS_TRUE(kept.TimeOnly.Times.empty());
        VERIFY_ARE_EQUAL(malformed[i].Id, kept.Source.Id);
        VERIFY_IS_TRUE(kept.Source.TimeOnly == malformed[i].TimeOnly);
        VERIFY_ARE_EQUAL(malformed[i].Runs[0].Text, kept.Source.Runs[0].Text);
    }

    for (int pass = 1; pass <= 3; ++pass)
    {
        auto const choice = ChooseMusicXmlLyric(note, pass);
        VerifyChoice(choice, std::nullopt, LyricRule::None, std::vector<LyricStatus>(malformed.size(), LyricStatus::TimeOnlyMalformed));
        VerifyDiagnostics(choice.Diagnostics, { { LyricProblem::NoLyricChosen, { 0, 1, 2, 3 } } });
    }

    // With a lyric that has no time-only, that one is sung, not line 1.
    auto withOpen = malformed;
    withOpen.push_back({ .Id = L"E", .Runs = { TextRun(L"five") } });

    auto const first = ChooseMusicXmlLyric(ReadNote(withOpen), 1);
    VerifyChoice(first, 4, LyricRule::Unnumbered,
        { LyricStatus::TimeOnlyMalformed, LyricStatus::TimeOnlyMalformed, LyricStatus::TimeOnlyMalformed, LyricStatus::TimeOnlyMalformed, LyricStatus::Chosen });
    VerifyDiagnostics(first.Diagnostics, {});
    VERIFY_IS_TRUE(LegacyChoice(withOpen, 1) == std::optional<size_t>{ 0 });
}

void MusicXmlLyricChoiceTests::TimeOnlyListsFollowTheSchema()
{
    struct Case
    {
        wchar_t const* Text;

        // Empty when the list can't be read.
        std::vector<std::wstring> Times;
    };

    std::vector<Case> const cases
    {
        { L"1", { L"1" } },
        { L"1,2", { L"1", L"2" } },
        { L"1, 2", { L"1", L"2" } },
        { L"  1,\t2\n", { L"1", L"2" } },
        { L"1,  2", { L"1", L"2" } },
        { L"3, 10", { L"3", L"10" } },
        { L"99999999999999999999", { L"99999999999999999999" } },
        { L"", {} },
        { L" ", {} },
        { L"0", {} },
        { L"01", {} },
        { L"1,,2", {} },
        { L"1 ,2", {} },
        { L"1 2", {} },
        { L"1,2,", {} },
        { L",1", {} },

        // The pattern allows these. MusicXML's description says ascending, which this app reads
        // as each time bigger than the one before.
        { L"2,1", {} },
        { L"1,1", {} },
        { L"10,9", {} },
        { L"a", {} },
        { L"1;2", {} },
        { L"-1", {} },
        { L"+1", {} },
        { L"\uFF11", {} },
    };

    for (auto const& test : cases)
    {
        Log::Comment(String().Format(L"\"%s\"", test.Text));

        auto const read = ReadMusicXmlTimeOnly(std::wstring{ test.Text });
        VERIFY_IS_TRUE(read.State == (test.Times.empty() ? MusicXmlTimeOnlyState::Malformed : MusicXmlTimeOnlyState::Valid));
        VERIFY_IS_TRUE(read.Times == test.Times);
        VERIFY_IS_FALSE(read.Includes(1) && test.Times.empty());
    }

    VERIFY_IS_TRUE(ReadMusicXmlTimeOnly(std::nullopt).State == MusicXmlTimeOnlyState::Absent);
    VERIFY_IS_FALSE(ReadMusicXmlTimeOnly(std::nullopt).Includes(1));

    auto const oddTimes = ReadMusicXmlTimeOnly(std::wstring{ L"1, 3" });
    VERIFY_IS_TRUE(oddTimes.Includes(1));
    VERIFY_IS_FALSE(oddTimes.Includes(2));
    VERIFY_IS_TRUE(oddTimes.Includes(3));
    VERIFY_IS_FALSE(oddTimes.Includes(4));
    VERIFY_IS_FALSE(oddTimes.Includes(0));
    VERIFY_IS_FALSE(oddTimes.Includes(-1));

    // Compared as numbers, not as text.
    auto const tens = ReadMusicXmlTimeOnly(std::wstring{ L"3, 10" });
    VERIFY_IS_TRUE(tens.Includes(3));
    VERIFY_IS_TRUE(tens.Includes(10));
    VERIFY_IS_FALSE(tens.Includes(1));

    VERIFY_IS_FALSE(ReadMusicXmlTimeOnly(std::wstring{ L"99999999999999999999" }).Includes(INT_MAX));
    VERIFY_IS_FALSE(ReadMusicXmlTimeOnly(std::wstring{ L"1,1" }).Includes(1));
}

void MusicXmlLyricChoiceTests::ImplicitTranslationDoesNotBecomeVerse()
{
    // Line 2 is line 1 in Spanish, not a second verse. The second time through sings line 1.
    std::vector<MusicXmlLyricSource> const translation
    {
        { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Love", L"en") } },
        { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Amor", L"es") } },
    };

    auto const note = ReadNote(translation);
    auto const second = ChooseMusicXmlLyric(note, 2);
    VerifyChoice(second, 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::LanguageGuard });
    VERIFY_IS_TRUE(second.Reference == std::optional<size_t>{ 0 });
    VerifyDiagnostics(second.Diagnostics, { { LyricProblem::LanguageGuard, { 1 }, GuardReason::DifferentLanguages } });
    VERIFY_IS_TRUE(LegacyChoice(translation, 2) == std::optional<size_t>{ 1 });

    auto const first = ChooseMusicXmlLyric(note, 1);
    VerifyChoice(first, 0, LyricRule::PassNumber, { LyricStatus::Chosen, LyricStatus::NotChosen });
    VerifyDiagnostics(first.Diagnostics, {});

    // The same language in other letters is the same language: a second verse.
    auto const sameLanguage = ReadNote(
    {
        { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Love", L"en") } },
        { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Hate", L"EN") } },
    });

    VerifyChoice(ChooseMusicXmlLyric(sameLanguage, 2), 1, LyricRule::PassNumber, { LyricStatus::NotChosen, LyricStatus::Chosen });

    // A region makes a different tag. Nothing decides that en and en-US mean the same.
    auto const region = ReadNote(
    {
        { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Hello", L"en") } },
        { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Howdy", L"en-US") } },
    });

    VerifyChoice(ChooseMusicXmlLyric(region, 2), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::LanguageGuard });

    // The language can come from a default.
    auto const fromDefault = ReadNote(
        {
            { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Love", L"en") } },
            { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Amor") } },
        },
        ReadMusicXmlLyricLanguages({ LanguageDefault(L"2", std::nullopt, L"es") }));

    VerifyLanguage(fromDefault.Lyrics[1].Languages[0], LanguageOrigin::Number, L"es", 0);
    VerifyChoice(ChooseMusicXmlLyric(fromDefault, 2), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::LanguageGuard });

    // A line in two languages has both. Its set isn't line 1's.
    auto const mixed = ReadNote(
    {
        { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Love", L"en") } },
        { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Love", L"en"), TextRun(L"amor", L"es") } },
    });

    VERIFY_IS_TRUE(mixed.Lyrics[1].Known == (std::vector<std::wstring>{ L"en", L"es" }));
    VerifyChoice(ChooseMusicXmlLyric(mixed, 2), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::LanguageGuard });

    // A line with no known language is sung as before.
    auto const unknown = ReadNote(
    {
        { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"Love", L"en") } },
        { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Amor") } },
    });

    VerifyChoice(ChooseMusicXmlLyric(unknown, 2), 1, LyricRule::PassNumber, { LyricStatus::NotChosen, LyricStatus::Chosen });

    // With no line 1 or unnumbered line to compare with, line 2 is sung as before.
    auto const alone = ChooseMusicXmlLyric(ReadNote({ { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Amor", L"es") } } }), 2);
    VerifyChoice(alone, 0, LyricRule::PassNumber, { LyricStatus::Chosen });
    VERIFY_IS_FALSE(alone.Reference.has_value());

    // With no line 1, the unnumbered line is the one compared with.
    auto const unnumbered = ChooseMusicXmlLyric(ReadNote(
    {
        { .Id = L"U", .Runs = { TextRun(L"Love", L"en") } },
        { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"Amor", L"es") } },
    }), 2);

    VerifyChoice(unnumbered, 0, LyricRule::Unnumbered, { LyricStatus::Chosen, LyricStatus::LanguageGuard });
    VERIFY_IS_TRUE(unnumbered.Reference == std::optional<size_t>{ 0 });
}

void MusicXmlLyricChoiceTests::ExplicitRepeatConflictSourceOrder()
{
    // A and B both say they're for the second time through. A comes first in the file.
    auto const note = ReadNote(
    {
        { .Id = L"A", .Number = L"3", .TimeOnly = L"2", .Runs = { TextRun(L"trois", L"fr") } },
        { .Id = L"B", .Number = L"2", .TimeOnly = L"1, 2", .Runs = { TextRun(L"two", L"en") } },
        { .Id = L"C", .Number = L"2", .Runs = { TextRun(L"deux", L"fr") } },
    });

    auto const second = ChooseMusicXmlLyric(note, 2);
    VERIFY_ARE_EQUAL(2, second.Pass);
    VerifyChoice(second, 0, LyricRule::TimeOnly, { LyricStatus::Chosen, LyricStatus::NotChosen, LyricStatus::NotChosen });
    VerifyDiagnostics(second.Diagnostics, { { LyricProblem::Tie, { 0, 1 } } });
    VERIFY_ARE_EQUAL(std::wstring{ L"A" }, note.Lyrics[second.Diagnostics[0].Sources[0]].Source.Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"B" }, note.Lyrics[second.Diagnostics[0].Sources[1]].Source.Id);

    auto const first = ChooseMusicXmlLyric(note, 1);
    VerifyChoice(first, 1, LyricRule::TimeOnly, { LyricStatus::TimeOnlyExcludes, LyricStatus::Chosen, LyricStatus::NotChosen });
    VerifyDiagnostics(first.Diagnostics, {});

    // Nothing is for the third time through, and C isn't line 3, 1 or unnumbered.
    auto const third = ChooseMusicXmlLyric(note, 3);
    VerifyChoice(third, std::nullopt, LyricRule::None, { LyricStatus::TimeOnlyExcludes, LyricStatus::TimeOnlyExcludes, LyricStatus::NotChosen });
    VerifyDiagnostics(third.Diagnostics, { { LyricProblem::NoLyricChosen, { 0, 1, 2 } } });

    // In the other order, B comes first and is sung.
    auto const swapped = ReadNote(
    {
        { .Id = L"B", .Number = L"2", .TimeOnly = L"1, 2", .Runs = { TextRun(L"two", L"en") } },
        { .Id = L"A", .Number = L"3", .TimeOnly = L"2", .Runs = { TextRun(L"trois", L"fr") } },
    });

    auto const swappedSecond = ChooseMusicXmlLyric(swapped, 2);
    VerifyChoice(swappedSecond, 0, LyricRule::TimeOnly, { LyricStatus::Chosen, LyricStatus::NotChosen });
    VerifyDiagnostics(swappedSecond.Diagnostics, { { LyricProblem::Tie, { 0, 1 } } });
    VERIFY_ARE_EQUAL(std::wstring{ L"B" }, swapped.Lyrics[0].Source.Id);
}

void MusicXmlLyricChoiceTests::ScopedDefaultsConflictAndMixedTextRuns()
{
    auto const languages = ReadMusicXmlLyricLanguages(
    {
        LanguageDefault(std::nullopt, std::nullopt, L"en"),
        LanguageDefault(L"1", std::nullopt, L"de"),
        LanguageDefault(std::nullopt, L"verse", L"fr"),
        LanguageDefault(L"1", L"verse", L"it"),
        LanguageDefault(L"2", std::nullopt, L"es"),
        LanguageDefault(L" 2 ", std::nullopt, L"PT"),
        LanguageDefault(L"5", std::nullopt, L"nl"),
        LanguageDefault(L"5", std::nullopt, L"NL"),
    });

    // Every entry is kept as written.
    VERIFY_ARE_EQUAL(size_t{ 8 }, languages.Defaults.size());
    VERIFY_ARE_EQUAL(std::wstring{ L" 2 " }, *languages.Defaults[5].Number);
    VERIFY_ARE_EQUAL(std::wstring{ L"PT" }, languages.Defaults[5].Language);
    VERIFY_ARE_EQUAL(size_t{ 6 }, languages.Scopes.size());

    auto const verseOne = ScopeIndex(languages, LanguageOrigin::NameAndNumber, L"1", L"verse");
    auto const one = ScopeIndex(languages, LanguageOrigin::Number, L"1", {});
    auto const two = ScopeIndex(languages, LanguageOrigin::Number, L"2", {});
    auto const five = ScopeIndex(languages, LanguageOrigin::Number, L"5", {});
    auto const verse = ScopeIndex(languages, LanguageOrigin::Name, {}, L"verse");
    auto const unscoped = ScopeIndex(languages, LanguageOrigin::Unscoped, {}, {});

    VERIFY_IS_TRUE(verseOne.has_value() && one.has_value() && two.has_value() && five.has_value() && verse.has_value() && unscoped.has_value());

    // Two entries for line 2 disagree. Two for line 5 agree, in any case.
    auto const& conflict = languages.Scopes[*two];
    VERIFY_IS_TRUE(conflict.Conflict);
    VERIFY_IS_TRUE(conflict.Language.empty());
    VERIFY_IS_TRUE(conflict.Defaults == (std::vector<size_t>{ 4, 5 }));

    auto const& agreed = languages.Scopes[*five];
    VERIFY_IS_FALSE(agreed.Conflict);
    VERIFY_ARE_EQUAL(std::wstring{ L"nl" }, agreed.Language);
    VERIFY_IS_TRUE(agreed.Defaults == (std::vector<size_t>{ 6, 7 }));

    auto const note = ReadNote(
        {
            { .Id = L"verse-1", .Number = L"1", .Name = L"verse", .Runs = { TextRun(L"a") } },
            { .Id = L"bridge-1", .Number = L"1", .Name = L"bridge", .Runs = { TextRun(L"b") } },
            { .Id = L"verse-3", .Number = L"3", .Name = L"verse", .Runs = { TextRun(L"c") } },
            { .Id = L"line-4", .Number = L"4", .Runs = { TextRun(L"d") } },
            { .Id = L"verse-2", .Number = L"2", .Name = L"verse", .Runs = { TextRun(L"e") } },
            { .Id = L"line-5", .Number = L"5", .Runs = { TextRun(L"f") } },
            { .Id = L"mixed", .Number = L"1", .Name = L" verse ", .Runs = { TextRun(L"Ai", L"ja"), TextRun(L"love") } },
            { .Id = L"no-language", .Number = L"4", .Runs = { TextRun(L"hm", L"") } },
            { .Id = L"tagged", .Number = L"4", .Runs = { TextRun(L"hey", L"  EN-us ") } },
        },
        languages);

    auto const& lyrics = note.Lyrics;
    VERIFY_ARE_EQUAL(size_t{ 9 }, lyrics.size());

    // The most specific entries win.
    VerifyLanguage(lyrics[0].Languages[0], LanguageOrigin::NameAndNumber, L"it", verseOne);
    VerifyLanguage(lyrics[1].Languages[0], LanguageOrigin::Number, L"de", one);
    VerifyLanguage(lyrics[2].Languages[0], LanguageOrigin::Name, L"fr", verse);
    VerifyLanguage(lyrics[3].Languages[0], LanguageOrigin::Unscoped, L"en", unscoped);
    VerifyLanguage(lyrics[5].Languages[0], LanguageOrigin::Number, L"nl", five);

    // A conflict stays a conflict: neither "verse" nor the unscoped entry stands in for it.
    VerifyLanguage(lyrics[4].Languages[0], LanguageOrigin::Conflict, {}, two);
    VERIFY_IS_TRUE(lyrics[4].Conflict);
    VERIFY_IS_TRUE(lyrics[4].Known.empty());

    // A run's own xml:lang beats any default. The run next to it still takes the default.
    VerifyLanguage(lyrics[6].Languages[0], LanguageOrigin::Text, L"ja", std::nullopt);
    VerifyLanguage(lyrics[6].Languages[1], LanguageOrigin::NameAndNumber, L"it", verseOne);
    VERIFY_IS_TRUE(lyrics[6].Known == (std::vector<std::wstring>{ L"it", L"ja" }));
    VERIFY_IS_FALSE(lyrics[6].Conflict);

    // An empty xml:lang says there's no language, and no default fills it in.
    VerifyLanguage(lyrics[7].Languages[0], LanguageOrigin::Text, {}, std::nullopt);
    VERIFY_IS_TRUE(lyrics[7].Known.empty());

    VerifyLanguage(lyrics[8].Languages[0], LanguageOrigin::Text, L"EN-us", std::nullopt);
    VERIFY_IS_TRUE(lyrics[8].Known == std::vector<std::wstring>{ L"en-us" });

    VerifyDiagnostics(note.Diagnostics, { { LyricProblem::LanguageConflict, { 4 }, GuardReason::None, { *two } } });

    // A line 2 with a conflict isn't taken as verse 2.
    auto const lineLanguages = ReadMusicXmlLyricLanguages(
    {
        LanguageDefault(L"1", std::nullopt, L"de"),
        LanguageDefault(L"2", std::nullopt, L"es"),
        LanguageDefault(L"2", std::nullopt, L"pt"),
    });

    auto const lineConflict = ReadNote(
        {
            { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"eins") } },
            { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"dos") } },
        },
        lineLanguages);

    VerifyDiagnostics(lineConflict.Diagnostics, { { LyricProblem::LanguageConflict, { 1 }, GuardReason::None, { *ScopeIndex(lineLanguages, LanguageOrigin::Number, L"2", {}) } } });

    auto const lineSecond = ChooseMusicXmlLyric(lineConflict, 2);
    VerifyChoice(lineSecond, 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::LanguageGuard });
    VerifyDiagnostics(lineSecond.Diagnostics, { { LyricProblem::LanguageGuard, { 1 }, GuardReason::LineConflict } });

    // A line 1 with a conflict stops the guess for line 2, and is still sung as line 1.
    auto const referenceConflict = ReadNote(
        {
            { .Id = L"A", .Number = L"1", .Runs = { TextRun(L"eins") } },
            { .Id = L"B", .Number = L"2", .Runs = { TextRun(L"zwei", L"de") } },
        },
        ReadMusicXmlLyricLanguages({ LanguageDefault(L"1", std::nullopt, L"de"), LanguageDefault(L"1", std::nullopt, L"fr") }));

    auto const referenceSecond = ChooseMusicXmlLyric(referenceConflict, 2);
    VerifyChoice(referenceSecond, 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::LanguageGuard });
    VerifyDiagnostics(referenceSecond.Diagnostics, { { LyricProblem::LanguageGuard, { 1 }, GuardReason::ReferenceConflict } });

    // The first time through, line 1 is checked as the numbered line too. Its conflict keeps it
    // from being chosen that way, and the fallback to line 1 chooses it.
    auto const referenceFirst = ChooseMusicXmlLyric(referenceConflict, 1);
    VerifyChoice(referenceFirst, 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::NotChosen });
    VerifyDiagnostics(referenceFirst.Diagnostics, { { LyricProblem::LanguageGuard, { 0 }, GuardReason::LineConflict } });

    // Two line 1s, the first time through. The first gets its language from entries that
    // disagree, and the second has its own. As numbered lines, the first fails on its own
    // conflict and the second on the first's. The fallback to line 1 takes both, tied, and
    // chooses the first.
    auto const lineOneLanguages = ReadMusicXmlLyricLanguages(
    {
        LanguageDefault(L"1", std::nullopt, L"de"),
        LanguageDefault(L"1", std::nullopt, L"fr"),
    });

    auto const lineOneScope = ScopeIndex(lineOneLanguages, LanguageOrigin::Number, L"1", {});
    VERIFY_IS_TRUE(lineOneScope.has_value());

    std::vector<MusicXmlLyricSource> const lineOnes
    {
        { .Id = L"defaulted", .Number = L" 1", .Name = L"verse", .Runs = { TextRun(L"eins") } },
        { .Id = L"tagged", .Number = L"1", .Runs = { TextRun(L"un", L"fr") } },
    };

    auto const twoLineOnes = ReadNote(lineOnes, lineOneLanguages);
    VerifyDiagnostics(twoLineOnes.Diagnostics, { { LyricProblem::LanguageConflict, { 0 }, GuardReason::None, { *lineOneScope } } });

    auto const& defaulted = twoLineOnes.Lyrics[0];
    VERIFY_ARE_EQUAL(std::wstring{ L"defaulted" }, defaulted.Source.Id);
    VERIFY_IS_TRUE(defaulted.Source.Number == std::optional<std::wstring>{ L" 1" });
    VERIFY_IS_TRUE(defaulted.Source.Name == std::optional<std::wstring>{ L"verse" });
    VERIFY_IS_FALSE(defaulted.Source.Runs[0].Language.has_value());
    VerifyLanguage(defaulted.Languages[0], LanguageOrigin::Conflict, {}, lineOneScope);
    VERIFY_IS_TRUE(defaulted.Conflict);
    VERIFY_IS_TRUE(defaulted.Known.empty());

    auto const& tagged = twoLineOnes.Lyrics[1];
    VERIFY_ARE_EQUAL(std::wstring{ L"tagged" }, tagged.Source.Id);
    VERIFY_IS_TRUE(tagged.Source.Runs[0].Language == std::optional<std::wstring>{ L"fr" });
    VerifyLanguage(tagged.Languages[0], LanguageOrigin::Text, L"fr", std::nullopt);
    VERIFY_IS_FALSE(tagged.Conflict);
    VERIFY_IS_TRUE(tagged.Known == std::vector<std::wstring>{ L"fr" });

    // Both entries are kept as written.
    VERIFY_IS_TRUE(lineOneLanguages.Scopes[*lineOneScope].Defaults == (std::vector<size_t>{ 0, 1 }));
    VERIFY_ARE_EQUAL(std::wstring{ L"fr" }, lineOneLanguages.Defaults[1].Language);

    auto const lineOneFirst = ChooseMusicXmlLyric(twoLineOnes, 1);
    VerifyChoice(lineOneFirst, 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::NotChosen });
    VERIFY_IS_TRUE(lineOneFirst.Reference == std::optional<size_t>{ 0 });
    VerifyDiagnostics(lineOneFirst.Diagnostics,
    {
        { LyricProblem::LanguageGuard, { 0 }, GuardReason::LineConflict },
        { LyricProblem::LanguageGuard, { 1 }, GuardReason::ReferenceConflict },
        { LyricProblem::Tie, { 0, 1 } },
    });

    VERIFY_ARE_EQUAL(std::wstring{ L"defaulted" }, twoLineOnes.Lyrics[lineOneFirst.Diagnostics[2].Sources[0]].Source.Id);
    VERIFY_ARE_EQUAL(std::wstring{ L"tagged" }, twoLineOnes.Lyrics[lineOneFirst.Diagnostics[2].Sources[1]].Source.Id);
    VERIFY_IS_TRUE(LegacyChoice(lineOnes, 1) == std::optional<size_t>{ 0 });

    // The second time through there's no line 2, so nothing is checked: the same tie, no guard.
    auto const lineOneSecond = ChooseMusicXmlLyric(twoLineOnes, 2);
    VerifyChoice(lineOneSecond, 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::NotChosen });
    VerifyDiagnostics(lineOneSecond.Diagnostics, { { LyricProblem::Tie, { 0, 1 } } });
    VERIFY_IS_TRUE(LegacyChoice(lineOnes, 2) == std::optional<size_t>{ 0 });
}

void MusicXmlLyricChoiceTests::NameDoesNotInventChorus()
{
    // A line named "chorus" is sung when its number says so, as any line would be: line 2 the
    // second time, and line 1 again the third and fourth.
    std::vector<MusicXmlLyricSource> const named
    {
        { .Id = L"verse", .Number = L"1", .Name = L"verse", .Runs = { TextRun(L"Verse") } },
        { .Id = L"chorus-2", .Number = L"2", .Name = L"chorus", .Runs = { TextRun(L"Chorus") } },
        { .Id = L"chorus", .Name = L"chorus", .Runs = { TextRun(L"Refrain") } },
    };

    auto const note = ReadNote(named);
    VerifyChoice(ChooseMusicXmlLyric(note, 1), 0, LyricRule::PassNumber, { LyricStatus::Chosen, LyricStatus::NotChosen, LyricStatus::NotChosen });
    VerifyChoice(ChooseMusicXmlLyric(note, 2), 1, LyricRule::PassNumber, { LyricStatus::NotChosen, LyricStatus::Chosen, LyricStatus::NotChosen });
    VerifyChoice(ChooseMusicXmlLyric(note, 3), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::NotChosen, LyricStatus::NotChosen });
    VerifyChoice(ChooseMusicXmlLyric(note, 4), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::NotChosen, LyricStatus::NotChosen });

    // Line 1 beats an unnumbered "chorus" every time, whatever line 1 is named.
    std::vector<MusicXmlLyricSource> const unnumberedChorus
    {
        { .Id = L"chorus", .Name = L"chorus", .Runs = { TextRun(L"Refrain") } },
        { .Id = L"line-1", .Number = L"1", .Name = L"chorus", .Runs = { TextRun(L"Words") } },
    };

    auto const both = ReadNote(unnumberedChorus);

    for (int pass = 1; pass <= 3; ++pass)
    {
        VERIFY_IS_TRUE(ChooseMusicXmlLyric(note, pass).Chosen == LegacyChoice(named, pass));
        VERIFY_IS_TRUE(ChooseMusicXmlLyric(both, pass).Chosen == std::optional<size_t>{ 1 });
        VERIFY_IS_TRUE(LegacyChoice(unnumberedChorus, pass) == std::optional<size_t>{ 1 });
    }

    // A name picks a default language, and does nothing else.
    auto const withLanguage = ReadNote(
        {
            { .Id = L"verse", .Number = L"1", .Name = L"verse", .Runs = { TextRun(L"Verse") } },
            { .Id = L"chorus-2", .Number = L"2", .Name = L"chorus", .Runs = { TextRun(L"Chorus") } },
        },
        ReadMusicXmlLyricLanguages({ LanguageDefault(std::nullopt, L"chorus", L"en") }));

    VerifyLanguage(withLanguage.Lyrics[0].Languages[0], LanguageOrigin::None, {}, std::nullopt);
    VerifyLanguage(withLanguage.Lyrics[1].Languages[0], LanguageOrigin::Name, L"en", 0);
    VerifyChoice(ChooseMusicXmlLyric(withLanguage, 2), 1, LyricRule::PassNumber, { LyricStatus::NotChosen, LyricStatus::Chosen });
    VerifyChoice(ChooseMusicXmlLyric(withLanguage, 3), 0, LyricRule::LineOne, { LyricStatus::Chosen, LyricStatus::NotChosen });
}
