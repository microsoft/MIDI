// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include "CommandPalette.h"
#include "CommandKitText.h"
#include "CommandRegistry.h"
#include "Shortcuts.h"

namespace commandkit
{
    namespace
    {
        // Lowercase for matching, the same in every language.
        std::wstring Fold(_In_ std::wstring_view text)
        {
            if (text.empty())
            {
                return {};
            }
            auto const size = static_cast<int>(text.size());
            std::wstring out(text.size(), L'\0');
            auto const written = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, text.data(), size, out.data(), size, nullptr, nullptr, 0);
            if (written <= 0)
            {
                LOG_LAST_ERROR();
                return std::wstring{ text };
            }
            out.resize(static_cast<size_t>(written));
            return out;
        }

        std::vector<std::wstring> Words(_In_ std::wstring const& text)
        {
            std::vector<std::wstring> words{};
            std::wstring word{};
            for (auto const c : text)
            {
                if (iswspace(c))
                {
                    if (!word.empty()) { words.push_back(std::move(word)); }
                    word.clear();
                }
                else
                {
                    word.push_back(c);
                }
            }
            if (!word.empty()) { words.push_back(std::move(word)); }
            return words;
        }

        bool StartsAWord(_In_ std::wstring const& text, _In_ std::wstring const& word)
        {
            for (auto at = text.find(word); at != std::wstring::npos; at = text.find(word, at + 1))
            {
                if (at == 0 || !iswalnum(text[at - 1]))
                {
                    return true;
                }
            }
            return false;
        }

        std::wstring KeysText(_In_ CommandRegistry const& registry, _In_ std::wstring const& id)
        {
            std::wstring keys{};
            for (auto const& shortcut : registry.Effective(id))
            {
                auto const text = DisplayText(shortcut);
                keys = keys.empty() ? text : text::Format(L"ActionHintAlternatives", { keys, text });
            }
            return keys;
        }

        struct Ranked
        {
            int rank{};
            PaletteEntry entry{};
        };
    }

    _Use_decl_annotations_
    std::vector<PaletteEntry> FindCommands(CommandRegistry const& registry, std::wstring_view typed, PaletteQuery const& query)
    {
        auto const words = Words(Fold(typed));
        std::wstring whole{};
        for (auto const& word : words)
        {
            whole += whole.empty() ? word : L" " + word;
        }

        std::vector<Ranked> found{};
        for (auto const info : registry.Commands())
        {
            if (!info || info->hidden || (query.include && !query.include(*info)))
            {
                continue;
            }

            auto keys = KeysText(registry, info->id);
            int rank{};
            if (!words.empty())
            {
                auto const name = Fold(info->name);
                auto const elsewhere = Fold(info->group + L"\n" + info->id + L"\n" + info->lineName + L"\n" + keys + L"\n" + info->description);
                auto const inName = [&](std::wstring const& word) { return name.find(word) != std::wstring::npos; };
                auto const anywhere = [&](std::wstring const& word) { return inName(word) || elsewhere.find(word) != std::wstring::npos; };
                if (!std::all_of(words.begin(), words.end(), anywhere))
                {
                    continue;
                }

                if (name.starts_with(whole)) { rank = 0; }
                else if (std::all_of(words.begin(), words.end(), [&](std::wstring const& word) { return StartsAWord(name, word); })) { rank = 1; }
                else if (std::all_of(words.begin(), words.end(), inName)) { rank = 2; }
                else { rank = 3; }
            }

            std::wstring whyNot{};
            try
            {
                whyNot = query.whyNot ? query.whyNot(*info) : registry.WhyNot(info->id);
            }
            catch (...)
            {
                // A command whose check fails is listed as one that can't run, never as one that can.
                LOG_CAUGHT_EXCEPTION();
                whyNot = text::Format(L"CantRunNow", { info->name });
            }
            if (query.onlyAvailable && !whyNot.empty())
            {
                continue;
            }

            found.push_back({ rank, { info->id, info->name, info->group, std::move(keys), std::move(whyNot) } });
        }

        std::stable_sort(found.begin(), found.end(), [](Ranked const& a, Ranked const& b) { return a.rank < b.rank; });
        if (query.maximum != 0 && found.size() > query.maximum)
        {
            found.resize(query.maximum);
        }

        std::vector<PaletteEntry> entries{};
        entries.reserve(found.size());
        for (auto& ranked : found)
        {
            entries.push_back(std::move(ranked.entry));
        }
        return entries;
    }
}
