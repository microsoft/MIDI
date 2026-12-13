// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MusicXmlLyricChoice.h"

#include <algorithm>
#include <cwctype>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace midisequencer
{
    namespace
    {
        bool IsXmlSpace(_In_ wchar_t c) noexcept
        {
            return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n';
        }

        bool IsDigit(_In_ wchar_t c) noexcept
        {
            return c >= L'0' && c <= L'9';
        }

        // The import's own trimming for lyric numbers, so a number matches as it always has.
        std::wstring_view TrimmedNumber(_In_ std::wstring_view text) noexcept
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

        std::wstring_view TrimmedXml(_In_ std::wstring_view text) noexcept
        {
            while (!text.empty() && IsXmlSpace(text.front()))
            {
                text.remove_prefix(1);
            }

            while (!text.empty() && IsXmlSpace(text.back()))
            {
                text.remove_suffix(1);
            }

            return text;
        }

        // XML Schema's collapse: each run of spaces becomes one space, none at either end.
        std::wstring Collapsed(_In_ std::wstring_view text)
        {
            std::wstring result{};
            result.reserve(text.size());

            auto space{ false };

            for (auto const c : TrimmedXml(text))
            {
                if (IsXmlSpace(c))
                {
                    space = true;
                    continue;
                }

                if (space)
                {
                    result.push_back(L' ');
                    space = false;
                }

                result.push_back(c);
            }

            return result;
        }

        std::wstring Folded(_In_ std::wstring_view tag)
        {
            std::wstring result{ tag };

            for (auto& c : result)
            {
                c = c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
            }

            return result;
        }

        std::wstring NumberOf(_In_ std::optional<std::wstring> const& number)
        {
            return number.has_value() ? std::wstring{ TrimmedNumber(*number) } : std::wstring{};
        }

        std::wstring NameOf(_In_ std::optional<std::wstring> const& name)
        {
            return name.has_value() ? Collapsed(*name) : std::wstring{};
        }

        // Decimal numbers without leading zeros, compared by value.
        bool TimeBefore(_In_ std::wstring const& left, _In_ std::wstring const& right) noexcept
        {
            return left.size() != right.size() ? left.size() < right.size() : left < right;
        }

        auto ScopeKey(_In_ MusicXmlLyricLanguageScope const& scope) noexcept
        {
            return std::tie(scope.Kind, scope.Number, scope.Name);
        }

        std::optional<size_t> FindScope(
            _In_ MusicXmlLyricLanguages const& languages,
            _In_ MusicXmlLanguageOrigin kind,
            _In_ std::wstring const& number,
            _In_ std::wstring const& name)
        {
            MusicXmlLyricLanguageScope wanted{};
            wanted.Kind = kind;
            wanted.Number = number;
            wanted.Name = name;

            auto const found = std::lower_bound(languages.Scopes.begin(), languages.Scopes.end(), wanted,
                [](MusicXmlLyricLanguageScope const& left, MusicXmlLyricLanguageScope const& right) { return ScopeKey(left) < ScopeKey(right); });

            if (found == languages.Scopes.end() || ScopeKey(*found) != ScopeKey(wanted))
            {
                return std::nullopt;
            }

            return static_cast<size_t>(found - languages.Scopes.begin());
        }

        // The most specific <lyric-language> entries for a lyric's number and name.
        std::optional<size_t> ScopeFor(_In_ MusicXmlLyricSource const& source, _In_ MusicXmlLyricLanguages const& languages)
        {
            auto const number = NumberOf(source.Number);
            auto const name = NameOf(source.Name);

            std::optional<size_t> scope{};

            if (!number.empty() && !name.empty())
            {
                scope = FindScope(languages, MusicXmlLanguageOrigin::NameAndNumber, number, name);
            }

            if (!scope.has_value() && !number.empty())
            {
                scope = FindScope(languages, MusicXmlLanguageOrigin::Number, number, {});
            }

            if (!scope.has_value() && !name.empty())
            {
                scope = FindScope(languages, MusicXmlLanguageOrigin::Name, {}, name);
            }

            return scope.has_value() ? scope : FindScope(languages, MusicXmlLanguageOrigin::Unscoped, {}, {});
        }

        MusicXmlLyricGuard Guard(_In_ MusicXmlNoteLyric const& line, _In_opt_ MusicXmlNoteLyric const* reference) noexcept
        {
            if (line.Conflict)
            {
                return MusicXmlLyricGuard::LineConflict;
            }

            if (reference == nullptr)
            {
                return MusicXmlLyricGuard::None;
            }

            if (reference->Conflict)
            {
                return MusicXmlLyricGuard::ReferenceConflict;
            }

            if (!line.Known.empty() && !reference->Known.empty() && line.Known != reference->Known)
            {
                return MusicXmlLyricGuard::DifferentLanguages;
            }

            return MusicXmlLyricGuard::None;
        }

        void Choose(_Inout_ MusicXmlLyricChoice& choice, _In_ std::vector<size_t> const& equals, _In_ MusicXmlLyricRule rule)
        {
            choice.Rule = rule;
            choice.Chosen = equals.front();

            // Each one could have been chosen, even a line the language check skipped as the
            // numbered line. Its diagnostic still says so.
            for (auto const index : equals)
            {
                choice.Status[index] = MusicXmlLyricStatus::NotChosen;
            }

            choice.Status[equals.front()] = MusicXmlLyricStatus::Chosen;

            if (equals.size() > 1)
            {
                MusicXmlLyricDiagnostic tie{};
                tie.Problem = MusicXmlLyricProblem::Tie;
                tie.Sources = equals;
                choice.Diagnostics.push_back(std::move(tie));
            }
        }
    }

    _Use_decl_annotations_
    MusicXmlLyricLanguages ReadMusicXmlLyricLanguages(std::vector<MusicXmlLyricLanguageDefault> defaults)
    {
        MusicXmlLyricLanguages result{};
        result.Defaults = std::move(defaults);

        for (size_t index = 0; index < result.Defaults.size(); ++index)
        {
            auto const& entry = result.Defaults[index];

            MusicXmlLyricLanguageScope scope{};
            scope.Number = NumberOf(entry.Number);
            scope.Name = NameOf(entry.Name);
            scope.Kind = !scope.Number.empty() && !scope.Name.empty() ? MusicXmlLanguageOrigin::NameAndNumber :
                !scope.Number.empty() ? MusicXmlLanguageOrigin::Number :
                !scope.Name.empty() ? MusicXmlLanguageOrigin::Name : MusicXmlLanguageOrigin::Unscoped;
            scope.Defaults.push_back(index);
            scope.Language = TrimmedXml(entry.Language);
            result.Scopes.push_back(std::move(scope));
        }

        // Entries with the same name and number join the first one, in file order.
        std::stable_sort(result.Scopes.begin(), result.Scopes.end(),
            [](MusicXmlLyricLanguageScope const& left, MusicXmlLyricLanguageScope const& right) { return ScopeKey(left) < ScopeKey(right); });

        std::vector<MusicXmlLyricLanguageScope> joined{};

        for (auto& scope : result.Scopes)
        {
            if (!joined.empty() && ScopeKey(joined.back()) == ScopeKey(scope))
            {
                auto& first = joined.back();
                first.Defaults.push_back(scope.Defaults.front());
                first.Conflict = first.Conflict || Folded(first.Language) != Folded(scope.Language);
                continue;
            }

            joined.push_back(std::move(scope));
        }

        for (auto& scope : joined)
        {
            if (scope.Conflict)
            {
                scope.Language.clear();
            }
        }

        result.Scopes = std::move(joined);
        return result;
    }

    _Use_decl_annotations_
    bool MusicXmlTimeOnly::Includes(int pass) const
    {
        if (State != MusicXmlTimeOnlyState::Valid || pass < 1)
        {
            return false;
        }

        return std::binary_search(Times.begin(), Times.end(), std::to_wstring(pass), TimeBefore);
    }

    _Use_decl_annotations_
    MusicXmlTimeOnly ReadMusicXmlTimeOnly(std::optional<std::wstring> const& raw)
    {
        MusicXmlTimeOnly result{};

        if (!raw.has_value())
        {
            return result;
        }

        result.State = MusicXmlTimeOnlyState::Malformed;

        // [1-9][0-9]*(, ?[1-9][0-9]*)*, after collapsing spaces.
        auto const text = Collapsed(*raw);
        std::vector<std::wstring> times{};
        size_t at{ 0 };

        while (true)
        {
            if (at >= text.size() || text[at] < L'1' || text[at] > L'9')
            {
                return result;
            }

            auto const start = at;

            while (at < text.size() && IsDigit(text[at]))
            {
                ++at;
            }

            times.emplace_back(text.substr(start, at - start));

            if (times.size() > 1 && !TimeBefore(times[times.size() - 2], times.back()))
            {
                return result;
            }

            if (at == text.size())
            {
                break;
            }

            if (text[at] != L',')
            {
                return result;
            }

            ++at;

            if (at < text.size() && text[at] == L' ')
            {
                ++at;
            }
        }

        result.State = MusicXmlTimeOnlyState::Valid;
        result.Times = std::move(times);
        return result;
    }

    _Use_decl_annotations_
    MusicXmlNoteLyrics ReadMusicXmlNoteLyrics(std::vector<MusicXmlLyricSource> sources, MusicXmlLyricLanguages const& languages)
    {
        MusicXmlNoteLyrics result{};
        result.Lyrics.reserve(sources.size());

        for (size_t index = 0; index < sources.size(); ++index)
        {
            MusicXmlNoteLyric lyric{};
            lyric.Source = std::move(sources[index]);
            lyric.TimeOnly = ReadMusicXmlTimeOnly(lyric.Source.TimeOnly);

            if (lyric.TimeOnly.State == MusicXmlTimeOnlyState::Malformed)
            {
                MusicXmlLyricDiagnostic malformed{};
                malformed.Problem = MusicXmlLyricProblem::MalformedTimeOnly;
                malformed.Sources.push_back(index);
                result.Diagnostics.push_back(std::move(malformed));
            }

            auto const scope = ScopeFor(lyric.Source, languages);
            std::set<std::wstring> known{};
            auto conflict{ false };

            lyric.Languages.reserve(lyric.Source.Runs.size());

            for (auto const& run : lyric.Source.Runs)
            {
                MusicXmlRunLanguage language{};

                if (run.Language.has_value())
                {
                    language.Origin = MusicXmlLanguageOrigin::Text;
                    language.Language = TrimmedXml(*run.Language);
                }
                else if (scope.has_value())
                {
                    auto const& found = languages.Scopes[*scope];
                    language.Origin = found.Conflict ? MusicXmlLanguageOrigin::Conflict : found.Kind;
                    language.Language = found.Language;
                    language.Scope = scope;
                    conflict = conflict || found.Conflict;
                }

                if (!language.Language.empty())
                {
                    known.insert(Folded(language.Language));
                }

                lyric.Languages.push_back(std::move(language));
            }

            lyric.Known.assign(known.begin(), known.end());
            lyric.Conflict = conflict;

            if (conflict)
            {
                MusicXmlLyricDiagnostic ambiguous{};
                ambiguous.Problem = MusicXmlLyricProblem::LanguageConflict;
                ambiguous.Sources.push_back(index);
                ambiguous.Scopes.push_back(*scope);
                result.Diagnostics.push_back(std::move(ambiguous));
            }

            result.Lyrics.push_back(std::move(lyric));
        }

        return result;
    }

    _Use_decl_annotations_
    MusicXmlLyricChoice ChooseMusicXmlLyric(MusicXmlNoteLyrics const& note, int pass)
    {
        auto const& lyrics = note.Lyrics;

        MusicXmlLyricChoice choice{};
        choice.Pass = pass;
        choice.Status.assign(lyrics.size(), MusicXmlLyricStatus::NotChosen);

        // Which lyrics can be sung this time through at all. A time-only that leaves this time
        // out, or can't be read, keeps its lyric out of everything after this.
        std::vector<size_t> timed{};
        std::vector<size_t> open{};

        for (size_t index = 0; index < lyrics.size(); ++index)
        {
            switch (lyrics[index].TimeOnly.State)
            {
            case MusicXmlTimeOnlyState::Valid:
                if (lyrics[index].TimeOnly.Includes(pass))
                {
                    timed.push_back(index);
                }
                else
                {
                    choice.Status[index] = MusicXmlLyricStatus::TimeOnlyExcludes;
                }
                break;

            case MusicXmlTimeOnlyState::Malformed:
                choice.Status[index] = MusicXmlLyricStatus::TimeOnlyMalformed;
                break;

            default:
                open.push_back(index);
                break;
            }
        }

        // A lyric the file says is for this time through, whatever its language.
        if (!timed.empty())
        {
            Choose(choice, timed, MusicXmlLyricRule::TimeOnly);
            return choice;
        }

        auto const wanted = std::to_wstring(pass);
        std::vector<std::wstring> numbers{};
        numbers.reserve(lyrics.size());

        for (auto const& lyric : lyrics)
        {
            numbers.push_back(NumberOf(lyric.Source.Number));
        }

        auto const firstWith = [&](std::wstring_view number) -> std::optional<size_t>
        {
            auto const found = std::find_if(open.begin(), open.end(), [&](size_t index) { return numbers[index] == number; });
            return found == open.end() ? std::nullopt : std::optional<size_t>{ *found };
        };

        // The line a numbered line's languages are checked against.
        choice.Reference = firstWith(L"1");
        choice.Reference = choice.Reference.has_value() ? choice.Reference : firstWith({});

        auto const* reference = choice.Reference.has_value() ? &lyrics[*choice.Reference] : nullptr;
        std::vector<size_t> numbered{};

        for (auto const index : open)
        {
            if (numbers[index] != wanted)
            {
                continue;
            }

            // Line 1 itself is checked too, so a line 1 with a language conflict isn't the
            // numbered line, though the fallback below can still choose it.
            auto const guard = Guard(lyrics[index], reference);

            if (guard == MusicXmlLyricGuard::None)
            {
                numbered.push_back(index);
                continue;
            }

            choice.Status[index] = MusicXmlLyricStatus::LanguageGuard;

            MusicXmlLyricDiagnostic skipped{};
            skipped.Problem = MusicXmlLyricProblem::LanguageGuard;
            skipped.Guard = guard;
            skipped.Sources.push_back(index);
            choice.Diagnostics.push_back(std::move(skipped));
        }

        if (!numbered.empty())
        {
            Choose(choice, numbered, MusicXmlLyricRule::PassNumber);
            return choice;
        }

        // Every lyric with no time-only, whether or not the language check skipped it above.
        auto const fallBack = [&](std::wstring_view number) -> std::vector<size_t>
        {
            std::vector<size_t> found{};

            for (auto const index : open)
            {
                if (numbers[index] == number)
                {
                    found.push_back(index);
                }
            }

            return found;
        };

        if (auto const lineOne = fallBack(L"1"); !lineOne.empty())
        {
            Choose(choice, lineOne, MusicXmlLyricRule::LineOne);
            return choice;
        }

        if (auto const unnumbered = fallBack({}); !unnumbered.empty())
        {
            Choose(choice, unnumbered, MusicXmlLyricRule::Unnumbered);
            return choice;
        }

        if (!lyrics.empty())
        {
            MusicXmlLyricDiagnostic none{};
            none.Problem = MusicXmlLyricProblem::NoLyricChosen;

            for (size_t index = 0; index < lyrics.size(); ++index)
            {
                none.Sources.push_back(index);
            }

            choice.Diagnostics.push_back(std::move(none));
        }

        return choice;
    }
}
