// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "SettingsCatalog.h"
#include "SettingsText.h"

using commandkit::Value;

namespace settingskit
{
    namespace
    {
        std::wstring Trim(_In_ std::wstring_view text)
        {
            size_t start = 0;
            size_t end = text.size();

            while (start < end && std::iswspace(text[start]))
            {
                start++;
            }

            while (end > start && std::iswspace(text[end - 1]))
            {
                end--;
            }

            return std::wstring(text.substr(start, end - start));
        }

        // "Editing > Grid > Grid size" as its parts, trimmed.
        std::vector<std::wstring> SplitPath(_In_ std::wstring_view text)
        {
            std::vector<std::wstring> parts;
            size_t start = 0;

            while (true)
            {
                auto at = text.find(L'>', start);
                parts.push_back(Trim(text.substr(start, at == std::wstring_view::npos ? std::wstring_view::npos : at - start)));

                if (at == std::wstring_view::npos)
                {
                    break;
                }

                start = at + 1;
            }

            return parts;
        }

        bool SamePath(_In_ std::wstring_view a, _In_ std::wstring_view b)
        {
            auto pa = SplitPath(a);
            auto pb = SplitPath(b);

            if (pa.size() != pb.size())
            {
                return false;
            }

            for (size_t i = 0; i < pa.size(); i++)
            {
                if (!commandkit::SameName(pa[i], pb[i]))
                {
                    return false;
                }
            }

            return true;
        }

        std::wstring FormatNumber(_In_ double value)
        {
            if (std::abs(value - std::round(value)) < 1e-9)
            {
                return std::to_wstring(static_cast<int64_t>(std::llround(value)));
            }

            auto text = std::format(L"{:.2f}", value);

            while (!text.empty() && text.back() == L'0')
            {
                text.pop_back();
            }

            if (!text.empty() && text.back() == L'.')
            {
                text.pop_back();
            }

            return text;
        }
    }

    _Use_decl_annotations_
    size_t FindIgnoringCase(std::wstring_view haystack, std::wstring_view needle) noexcept
    {
        if (needle.empty() || needle.size() > haystack.size())
        {
            return std::wstring_view::npos;
        }

        for (size_t i = 0; i + needle.size() <= haystack.size(); i++)
        {
            bool same = true;

            for (size_t j = 0; j < needle.size(); j++)
            {
                if (std::towlower(haystack[i + j]) != std::towlower(needle[j]))
                {
                    same = false;
                    break;
                }
            }

            if (same)
            {
                return i;
            }
        }

        return std::wstring_view::npos;
    }

    _Use_decl_annotations_
    bool Catalog::AddArea(Area area)
    {
        if (area.id.empty() || FindArea(area.id) || (!area.parent.empty() && !FindArea(area.parent)))
        {
            return false;
        }

        m_areas.push_back(std::move(area));
        return true;
    }

    _Use_decl_annotations_
    bool Catalog::AddTab(Tab tab)
    {
        if (tab.id.empty() || FindTab(tab.id) || !FindArea(tab.area))
        {
            return false;
        }

        m_tabs.push_back(std::move(tab));
        return true;
    }

    _Use_decl_annotations_
    bool Catalog::AddSetting(Setting setting)
    {
        if (setting.id.empty() || Find(setting.id) || !FindTab(setting.tab))
        {
            return false;
        }

        m_settings.push_back(std::move(setting));
        return true;
    }

    _Use_decl_annotations_
    std::vector<Area const*> Catalog::Children(std::wstring_view parent) const
    {
        std::vector<Area const*> out;

        for (auto const& area : m_areas)
        {
            if (area.parent == parent)
            {
                out.push_back(&area);
            }
        }

        return out;
    }

    _Use_decl_annotations_
    std::vector<Tab const*> Catalog::TabsOf(std::wstring_view area) const
    {
        std::vector<Tab const*> out;

        for (auto const& tab : m_tabs)
        {
            if (tab.area == area)
            {
                out.push_back(&tab);
            }
        }

        return out;
    }

    _Use_decl_annotations_
    std::vector<Setting const*> Catalog::SettingsOf(std::wstring_view tab) const
    {
        std::vector<Setting const*> out;

        for (auto const& setting : m_settings)
        {
            if (setting.tab == tab)
            {
                out.push_back(&setting);
            }
        }

        return out;
    }

    std::vector<Setting const*> Catalog::All() const
    {
        std::vector<Setting const*> out;

        for (auto const& setting : m_settings)
        {
            out.push_back(&setting);
        }

        return out;
    }

    _Use_decl_annotations_
    Area const* Catalog::FindArea(std::wstring_view id) const
    {
        for (auto const& area : m_areas)
        {
            if (commandkit::SameName(area.id, id))
            {
                return &area;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    Tab const* Catalog::FindTab(std::wstring_view id) const
    {
        for (auto const& tab : m_tabs)
        {
            if (commandkit::SameName(tab.id, id))
            {
                return &tab;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    Setting const* Catalog::Find(std::wstring_view id) const
    {
        for (auto const& setting : m_settings)
        {
            if (commandkit::SameName(setting.id, id))
            {
                return &setting;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::wstring Catalog::PathOf(Tab const& tab) const
    {
        std::wstring path;
        auto area = FindArea(tab.area);

        if (area && !area->parent.empty())
        {
            if (auto parent = FindArea(area->parent))
            {
                path = parent->title + L" > ";
            }
        }

        if (area)
        {
            path += area->title + L" > ";
        }

        // An area's only tab named like the area itself isn't repeated.
        if (area && commandkit::SameName(area->title, tab.title))
        {
            return path.substr(0, path.size() - 3);
        }

        return path + tab.title;
    }

    _Use_decl_annotations_
    std::wstring Catalog::PathOf(Setting const& setting) const
    {
        auto tab = FindTab(setting.tab);
        return tab ? PathOf(*tab) + L" > " + setting.label : setting.label;
    }

    _Use_decl_annotations_
    Setting const* Catalog::FindByPath(std::wstring_view text) const
    {
        auto trimmed = Trim(text);

        if (auto byId = Find(trimmed))
        {
            return byId;
        }

        for (auto const& setting : m_settings)
        {
            if (SamePath(PathOf(setting), trimmed))
            {
                return &setting;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    Tab const* Catalog::FindTabByPath(std::wstring_view text) const
    {
        auto trimmed = Trim(text);

        if (auto byId = FindTab(trimmed))
        {
            return byId;
        }

        for (auto const& tab : m_tabs)
        {
            if (SamePath(PathOf(tab), trimmed))
            {
                return &tab;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::vector<SearchResult> Catalog::Search(std::wstring_view text) const
    {
        auto needle = Trim(text);
        std::vector<SearchResult> names, descriptions, keywords;

        if (needle.empty())
        {
            return {};
        }

        for (auto const& setting : m_settings)
        {
            if (auto at = FindIgnoringCase(setting.label, needle); at != std::wstring_view::npos)
            {
                names.push_back({ &setting, SearchResult::Match::Name, setting.label, at, needle.size() });
                continue;
            }

            if (auto at = FindIgnoringCase(setting.description, needle); at != std::wstring_view::npos)
            {
                descriptions.push_back({ &setting, SearchResult::Match::Description, setting.description, at, needle.size() });
                continue;
            }

            bool found = false;

            for (auto const& word : setting.keywords)
            {
                if (auto at = FindIgnoringCase(word, needle); at != std::wstring_view::npos)
                {
                    keywords.push_back({ &setting, SearchResult::Match::Keyword, word, at, needle.size() });
                    found = true;
                    break;
                }
            }

            if (found)
            {
                continue;
            }

            for (auto const& choice : setting.choices)
            {
                if (auto at = FindIgnoringCase(choice.label, needle); at != std::wstring_view::npos)
                {
                    keywords.push_back({ &setting, SearchResult::Match::Choice, choice.label, at, needle.size() });
                    break;
                }
            }
        }

        names.insert(names.end(), descriptions.begin(), descriptions.end());
        names.insert(names.end(), keywords.begin(), keywords.end());
        return names;
    }

    _Use_decl_annotations_
    std::vector<PageResult> Catalog::SearchPages(std::wstring_view text) const
    {
        auto needle = Trim(text);
        std::vector<PageResult> pages;

        if (needle.empty())
        {
            return pages;
        }

        for (auto const& tab : m_tabs)
        {
            if (auto at = FindIgnoringCase(tab.title, needle); at != std::wstring_view::npos)
            {
                pages.push_back({ &tab, at, needle.size() });
            }
        }

        return pages;
    }

    _Use_decl_annotations_
    std::vector<Found> Catalog::SearchAll(std::wstring_view text) const
    {
        auto settings = Search(text);
        auto pages = SearchPages(text);
        std::vector<Found> found;
        found.reserve(settings.size() + pages.size());

        for (auto& setting : settings)
        {
            found.emplace_back(std::move(setting));
        }

        for (auto const& page : pages)
        {
            found.emplace_back(page);
        }

        return found;
    }

    _Use_decl_annotations_
    SearchTarget TargetOf(Found const& found)
    {
        if (auto page = std::get_if<PageResult>(&found))
        {
            return page->tab ? SearchTarget{ page->tab->id, {} } : SearchTarget{};
        }

        auto result = std::get_if<SearchResult>(&found);
        return result && result->setting ? SearchTarget{ result->setting->tab, result->setting->id } : SearchTarget{};
    }

    _Use_decl_annotations_
    size_t FindChoice(std::vector<Choice> const& choices, Value const& value)
    {
        for (size_t i = 0; i < choices.size(); i++)
        {
            auto const& choice = choices[i].value;

            if (choice == value || (choice.GetKind() != Value::Kind::Text && value.GetKind() != Value::Kind::Text && std::abs(choice.AsNumber() - value.AsNumber()) < 1e-9))
            {
                return i;
            }
        }

        return NoChoice;
    }

    _Use_decl_annotations_
    size_t FindFont(std::vector<std::wstring> const& families, std::wstring_view family)
    {
        if (family.empty())
        {
            return NoChoice;
        }

        for (size_t i = 0; i < families.size(); i++)
        {
            if (families[i] == family)
            {
                return i;
            }
        }

        for (size_t i = 0; i < families.size(); i++)
        {
            if (commandkit::SameName(families[i], family))
            {
                return i;
            }
        }

        return NoChoice;
    }

    _Use_decl_annotations_
    std::wstring Describe(Setting const& setting, Value const& value)
    {
        if (auto at = FindChoice(setting.choices, value); at != NoChoice)
        {
            return setting.choices[at].label;
        }

        switch (setting.kind)
        {
        case Kind::Switch:
            return text::Get(value.AsBool() ? L"On" : L"Off");
        case Kind::Number:
        {
            if (!setting.zeroLabel.empty() && std::abs(value.AsNumber()) < 1e-9)
            {
                return setting.zeroLabel;
            }

            auto number = FormatNumber(value.AsNumber());
            return setting.unit.empty() ? number : text::Format(L"NumberWithUnit", { number, setting.unit });
        }
        case Kind::Font:
            return value.AsText().empty() ? text::Get(L"DefaultFont") : value.AsText();
        case Kind::File:
            return value.AsText().empty() ? text::Get(L"NoFile") : value.AsText();
        case Kind::Folder:
            return value.AsText().empty() ? text::Get(L"DefaultFolder") : value.AsText();
        default:
            return value.AsText();
        }
    }

    _Use_decl_annotations_
    Value Coerce(Setting const& setting, Value const& value, std::wstring& why)
    {
        auto text = value.GetKind() == Value::Kind::Text ? Trim(value.AsText()) : std::wstring{};

        if (!setting.choices.empty())
        {
            for (auto const& choice : setting.choices)
            {
                if (choice.value == value)
                {
                    return choice.value;
                }

                bool numeric = choice.value.GetKind() == Value::Kind::Int || choice.value.GetKind() == Value::Kind::Number;

                if (numeric && (value.GetKind() == Value::Kind::Int || value.GetKind() == Value::Kind::Number) && std::abs(choice.value.AsNumber() - value.AsNumber()) < 1e-9)
                {
                    return choice.value;
                }

                if (!text.empty() && (commandkit::SameName(choice.label, text) || commandkit::SameName(choice.value.Describe(), text) ||
                    (choice.value.GetKind() == Value::Kind::Text && commandkit::SameName(choice.value.AsText(), text)) ||
                    commandkit::SameName(std::wstring_view(choice.label).substr(0, choice.label.find(L" (")), text)))
                {
                    return choice.value;
                }
            }

            std::wstring names;

            for (auto const& choice : setting.choices)
            {
                names = names.empty() ? choice.label : text::Format(L"ChoiceList", { names, choice.label });
            }

            why = text::Format(L"TakesOneOf", { setting.label, names });
            return {};
        }

        switch (setting.kind)
        {
        case Kind::Switch:
            if (value.GetKind() == Value::Kind::Bool)
            {
                return value;
            }

            // The words a command line or a script may use, in any language.
            for (auto yes : { L"yes", L"on", L"true", L"1", L"shown" })
            {
                if (commandkit::SameName(text, yes))
                {
                    return Value(true);
                }
            }

            for (auto no : { L"no", L"off", L"false", L"0", L"hidden" })
            {
                if (commandkit::SameName(text, no))
                {
                    return Value(false);
                }
            }

            why = text::Format(L"OnOrOff", { setting.label });
            return {};

        case Kind::Number:
        {
            double number = 0;

            if (value.GetKind() == Value::Kind::Int || value.GetKind() == Value::Kind::Number)
            {
                number = value.AsNumber();
            }
            else if (!setting.zeroLabel.empty() && commandkit::SameName(text, setting.zeroLabel))
            {
                number = 0;
            }
            else
            {
                auto digits = text;

                if (!setting.unit.empty() && digits.size() > setting.unit.size() &&
                    commandkit::SameName(std::wstring_view(digits).substr(digits.size() - setting.unit.size()), setting.unit))
                {
                    digits = Trim(std::wstring_view(digits).substr(0, digits.size() - setting.unit.size()));
                }

                wchar_t* end = nullptr;
                number = std::wcstod(digits.c_str(), &end);

                if (digits.empty() || end != digits.c_str() + digits.size())
                {
                    why = text::Format(L"NumberFromTo", { setting.label, FormatNumber(setting.min), FormatNumber(setting.max) });
                    return {};
                }
            }

            // A number where 0 means something (Default) takes 0, or min to max.
            bool zero = !setting.zeroLabel.empty() && std::abs(number) < 1e-9;

            if (!zero && (number < setting.min - 1e-9 || number > setting.max + 1e-9))
            {
                auto min = FormatNumber(setting.min);
                auto max = FormatNumber(setting.max);

                if (setting.zeroLabel.empty())
                {
                    why = setting.unit.empty() ? text::Format(L"GoesFromTo", { setting.label, min, max }) :
                        text::Format(L"GoesFromToUnit", { setting.label, min, max, setting.unit });
                }
                else
                {
                    why = setting.unit.empty() ? text::Format(L"ZeroOrFromTo", { setting.label, setting.zeroLabel, min, max }) :
                        text::Format(L"ZeroOrFromToUnit", { setting.label, setting.zeroLabel, min, max, setting.unit });
                }

                return {};
            }

            if (setting.step >= 1)
            {
                number = std::round(number / setting.step) * setting.step;
                return Value(static_cast<int64_t>(std::llround(number)));
            }

            return Value(number);
        }

        case Kind::Color:
        {
            auto hex = text;

            if (!hex.empty() && hex[0] == L'#')
            {
                hex.erase(0, 1);
            }

            if (hex.empty() && setting.defaultValue.AsText().empty())
            {
                return Value(std::wstring{});
            }

            bool ok = (hex.size() == 6 || hex.size() == 8) && std::all_of(hex.begin(), hex.end(), [](wchar_t c) { return std::iswxdigit(c) != 0; });

            if (!ok)
            {
                why = text::Format(L"ColorLike", { setting.label });
                return {};
            }

            if (hex.size() == 6)
            {
                hex = L"FF" + hex;
            }

            for (auto& c : hex)
            {
                c = static_cast<wchar_t>(std::towupper(c));
            }

            return Value(L"#" + hex);
        }

        default:
            if (value.GetKind() != Value::Kind::Text && !value.IsNothing())
            {
                return Value(value.Describe());
            }

            return Value(text);
        }
    }
}
