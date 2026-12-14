// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "Params.h"
#include "CommandKitText.h"

namespace commandkit
{
    namespace
    {
        std::wstring NumberText(_In_ double v)
        {
            if (v == static_cast<double>(static_cast<int64_t>(v)))
            {
                return std::to_wstring(static_cast<int64_t>(v));
            }

            return Value(v).Describe();
        }

        std::wstring const& NameOf(_In_ ParamInfo const& param)
        {
            return param.name;
        }

        bool StartsWithNoCase(_In_ std::wstring_view text, _In_ std::wstring_view start)
        {
            return text.size() >= start.size() && SameName(text.substr(0, start.size()), start);
        }

        // Which of a parameter's choices text names by one of its names: the app's language's
        // (choiceNames) or the English app's (choiceEnglishNames). A whole name wins, the app's
        // language first; otherwise a start only one choice's names have, so a name in both lists
        // isn't a second match. A list that doesn't have one name for each choice isn't used.
        std::optional<size_t> MatchChoiceName(_In_ ParamInfo const& param, _In_ std::wstring_view text)
        {
            if (text.empty())
            {
                return std::nullopt;
            }

            std::vector<std::wstring> const* lists[] = { &param.choiceNames, &param.choiceEnglishNames };

            for (auto names : lists)
            {
                if (names->size() == param.choices.size())
                {
                    for (size_t i = 0; i < names->size(); i++)
                    {
                        if (SameName((*names)[i], text))
                        {
                            return i;
                        }
                    }
                }
            }

            std::optional<size_t> found;

            for (auto names : lists)
            {
                if (names->size() == param.choices.size())
                {
                    for (size_t i = 0; i < names->size(); i++)
                    {
                        if (StartsWithNoCase((*names)[i], text))
                        {
                            if (found && *found != i)
                            {
                                return std::nullopt; // more than one choice's names start this way
                            }

                            found = i;
                        }
                    }
                }
            }

            return found;
        }

        // Reads a whole number or a number from all of text, with the unit after it if there is one.
        std::optional<double> ReadNumber(_In_ std::wstring_view text, _In_ std::wstring const& unit, _In_ bool whole)
        {
            if (!unit.empty() && text.size() > unit.size() && SameName(text.substr(text.size() - unit.size()), unit))
            {
                text.remove_suffix(unit.size());
            }

            if (text.empty() || text.size() > 64)
            {
                return std::nullopt;
            }

            std::string narrow;

            for (auto c : text)
            {
                if (c > 127)
                {
                    return std::nullopt;
                }

                narrow += static_cast<char>(c);
            }

            if (narrow.front() == '+')
            {
                narrow.erase(0, 1);
            }

            auto first = narrow.data();
            auto last = narrow.data() + narrow.size();

            if (whole)
            {
                int64_t v = 0;
                auto [end, error] = std::from_chars(first, last, v);
                return error == std::errc{} && end == last ? std::optional<double>(static_cast<double>(v)) : std::nullopt;
            }

            double v = 0;
            auto [end, error] = std::from_chars(first, last, v);
            return error == std::errc{} && end == last && std::isfinite(v) ? std::optional<double>(v) : std::nullopt;
        }

        Value CheckRange(_In_ ParamInfo const& param, _In_ double v, _In_ bool whole, _Inout_ std::wstring& why)
        {
            if ((param.min && v < *param.min) || (param.max && v > *param.max))
            {
                if (param.min && param.max)
                {
                    why = text::Format(L"RangeFromTo", { NameOf(param), NumberText(*param.min), NumberText(*param.max) });
                }
                else if (param.min)
                {
                    why = text::Format(L"RangeAtLeast", { NameOf(param), NumberText(*param.min) });
                }
                else
                {
                    why = text::Format(L"RangeAtMost", { NameOf(param), NumberText(*param.max) });
                }

                return {};
            }

            return whole ? Value(static_cast<int64_t>(v)) : Value(v);
        }

        std::wstring ChoiceList(_In_ std::vector<std::wstring> const& choices)
        {
            std::wstring out;

            for (size_t i = 0; i < choices.size(); i++)
            {
                out = i == 0 ? choices[i] : text::Format(i + 1 == choices.size() ? L"ChoiceLast" : L"ChoiceMore", { out, choices[i] });
            }

            return out;
        }

        // A plain value written as the command line writes it, without quotes.
        std::wstring PlainText(_In_ Value const& v)
        {
            return v.GetKind() == Value::Kind::Text ? v.AsText() : v.Describe();
        }

        Value CoerceOne(_In_ ParamInfo const& param, _In_ Value const& answer, _Inout_ std::wstring& why)
        {
            auto kind = answer.GetKind();
            auto const& name = NameOf(param);

            switch (param.kind)
            {
            case ParamKind::Any:
                return answer;

            case ParamKind::Bool:
                if (kind == Value::Kind::Bool)
                {
                    return answer;
                }

                if (kind == Value::Kind::Int && (answer.AsInt() == 0 || answer.AsInt() == 1))
                {
                    return Value(answer.AsInt() == 1);
                }

                if (kind == Value::Kind::Text)
                {
                    for (auto yes : { L"Yes", L"True", L"On", L"1" })
                    {
                        if (SameName(answer.AsText(), yes))
                        {
                            return Value(true);
                        }
                    }

                    for (auto no : { L"No", L"False", L"Off", L"0" })
                    {
                        if (SameName(answer.AsText(), no))
                        {
                            return Value(false);
                        }
                    }
                }

                why = text::Format(L"IsYesOrNo", { name });
                return {};

            case ParamKind::Int:
            case ParamKind::Number:
            {
                bool whole = param.kind == ParamKind::Int;
                std::optional<double> v;

                if (kind == Value::Kind::Int || kind == Value::Kind::Number)
                {
                    v = answer.AsNumber();

                    if (whole && *v != static_cast<double>(static_cast<int64_t>(*v)))
                    {
                        v.reset();
                    }
                }
                else if (kind == Value::Kind::Text)
                {
                    v = ReadNumber(answer.AsText(), param.unit, whole);
                }

                if (!v)
                {
                    why = text::Format(whole ? L"IsWholeNumber" : L"IsNumber", { name });
                    return {};
                }

                return CheckRange(param, *v, whole, why);
            }

            case ParamKind::Text:
                if (kind == Value::Kind::Text || kind == Value::Kind::Int || kind == Value::Kind::Number || kind == Value::Kind::Bool)
                {
                    return Value(PlainText(answer));
                }

                why = text::Format(L"IsText", { name });
                return {};

            case ParamKind::Choice:
                if (kind == Value::Kind::Text || kind == Value::Kind::Int || kind == Value::Kind::Number)
                {
                    if (auto choice = MatchChoice(param, PlainText(answer)))
                    {
                        return Value(*choice);
                    }
                }

                why = text::Format(L"IsKind", { name, ChoiceList(param.choices) });
                return {};

            case ParamKind::Ref:
                if (kind == Value::Kind::Ref)
                {
                    if (!param.refKind.empty() && answer.AsRef().kind != param.refKind)
                    {
                        why = text::Format(L"IsRefKindNot", { name, param.refKind, answer.AsRef().kind });
                        return {};
                    }

                    return answer;
                }

                if (kind == Value::Kind::Text || kind == Value::Kind::Int)
                {
                    if (auto choice = MatchChoice(param, PlainText(answer)))
                    {
                        return Value(*choice);
                    }

                    // The app's resolve hook names things; without one the command gets the text.
                    return Value(PlainText(answer));
                }

                why = text::Format(L"IsRefKind", { name, param.refKind.empty() ? text::Get(L"KindThing") : param.refKind });
                return {};

            case ParamKind::Time:
            case ParamKind::File:
            case ParamKind::Folder:
                if (kind == Value::Kind::Text || kind == Value::Kind::Int || kind == Value::Kind::Number)
                {
                    auto text = PlainText(answer);

                    if (!text.empty())
                    {
                        return Value(text);
                    }
                }

                why = text::Format(L"IsKind", { name, KindText(param) });
                return {};
            }

            why = text::Format(L"CantTakeThat", { name });
            return {};
        }
    }

    _Use_decl_annotations_
    std::wstring KindText(ParamInfo const& param)
    {
        std::wstring out;

        switch (param.kind)
        {
        case ParamKind::Bool: out = text::Get(L"KindYesOrNo"); break;
        case ParamKind::Int: out = text::Get(L"KindWholeNumber"); break;
        case ParamKind::Number: out = text::Get(L"KindNumber"); break;
        case ParamKind::Text: out = text::Get(L"KindText"); break;
        case ParamKind::Choice: out = text::Format(L"KindOneOf", { ChoiceList(param.choices) }); break;
        case ParamKind::Ref: out = param.refKind.empty() ? text::Get(L"KindThing") : param.refKind; break;
        case ParamKind::Time: out = text::Get(L"KindTime"); break;
        case ParamKind::File: out = text::Get(L"KindFile"); break;
        case ParamKind::Folder: out = text::Get(L"KindFolder"); break;
        case ParamKind::Any: out = text::Get(L"KindAnything"); break;
        }

        if ((param.kind == ParamKind::Int || param.kind == ParamKind::Number) && param.min && param.max)
        {
            out = text::Format(L"KindRange", { out, NumberText(*param.min), NumberText(*param.max) });
        }

        return param.list ? text::Format(L"KindList", { out }) : out;
    }

    _Use_decl_annotations_
    std::optional<std::wstring> MatchChoice(std::vector<std::wstring> const& choices, std::wstring_view text)
    {
        if (text.empty())
        {
            return std::nullopt;
        }

        std::optional<std::wstring> found;

        for (auto const& choice : choices)
        {
            if (SameName(choice, text))
            {
                return choice;
            }

            if (StartsWithNoCase(choice, text))
            {
                if (found)
                {
                    return std::nullopt; // more than one choice starts this way
                }

                found = choice;
            }
        }

        return found;
    }

    _Use_decl_annotations_
    std::optional<std::wstring> MatchChoice(ParamInfo const& param, std::wstring_view text)
    {
        bool englishOnly = !text.empty() && text.front() == L'_';

        if (englishOnly)
        {
            text.remove_prefix(1);
        }

        if (param.choiceEnglishNames.empty())
        {
            // Without English names: a whole English word wins; a start of one only if it doesn't
            // also start a translated name.
            if (auto english = MatchChoice(param.choices, text))
            {
                if (englishOnly || param.choiceNames.empty() || SameName(*english, text) || !MatchChoice(param.choiceNames, text))
                {
                    return english;
                }
            }

            if (englishOnly || param.choiceNames.size() != param.choices.size())
            {
                return std::nullopt;
            }

            if (auto local = MatchChoice(param.choiceNames, text))
            {
                for (size_t i = 0; i < param.choiceNames.size(); i++)
                {
                    if (param.choiceNames[i] == *local)
                    {
                        return param.choices[i];
                    }
                }
            }

            return std::nullopt;
        }

        // With English names: a whole English word wins; a start of one only if it doesn't also
        // start a name.
        if (auto english = MatchChoice(param.choices, text))
        {
            if (englishOnly || SameName(*english, text) || !MatchChoiceName(param, text))
            {
                return english;
            }
        }

        if (englishOnly)
        {
            return std::nullopt;
        }

        if (auto index = MatchChoiceName(param, text))
        {
            return param.choices[*index];
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    std::wstring ChoiceName(ParamInfo const& param, std::wstring const& choice)
    {
        if (param.choiceNames.size() == param.choices.size())
        {
            for (size_t i = 0; i < param.choices.size(); i++)
            {
                if (SameName(param.choices[i], choice))
                {
                    return param.choiceNames[i];
                }
            }
        }

        return choice;
    }

    _Use_decl_annotations_
    Value Coerce(ParamInfo const& param, Value const& answer, std::wstring& why)
    {
        why.clear();

        if (answer.IsNothing())
        {
            why = text::Format(L"NeedsValue", { NameOf(param) });
            return {};
        }

        Value value;

        if (param.list)
        {
            List items;
            List const single{ answer };
            auto const& source = answer.GetKind() == Value::Kind::List ? answer.AsList() : single;

            for (auto const& item : source)
            {
                auto one = CoerceOne(param, item, why);

                if (one.IsNothing())
                {
                    return {};
                }

                items.push_back(std::move(one));
            }

            value = Value(std::move(items));
        }
        else
        {
            value = CoerceOne(param, answer, why);

            if (value.IsNothing())
            {
                return {};
            }
        }

        // A choice word ("Selected") is the command's to read; the app resolves everything else.
        bool isChoiceWord = param.kind == ParamKind::Ref && value.GetKind() == Value::Kind::Text && MatchChoice(param, value.AsText());

        if (param.resolve && !isChoiceWord)
        {
            auto resolved = param.resolve(value, why);

            if (resolved.IsNothing() && why.empty())
            {
                why = text::Format(L"UnknownThing", { NameOf(param), PlainText(value) });
            }

            return resolved;
        }

        return value;
    }
}
