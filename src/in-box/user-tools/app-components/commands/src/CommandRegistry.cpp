// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The command registry: registering commands, overrides, and key dispatch. Conflict checks are
// in Conflicts.cpp and the overrides file in OverridesFile.cpp.

#include "pch.h"
#include "CommandRegistry.h"
#include "CommandKitText.h"

namespace commandkit
{
    namespace
    {
        std::wstring_view Trim(_In_ std::wstring_view text)
        {
            while (!text.empty() && text.front() == L' ')
            {
                text.remove_prefix(1);
            }

            while (!text.empty() && text.back() == L' ')
            {
                text.remove_suffix(1);
            }

            return text;
        }

        // "Window > Panes" becomes { "Window", "Panes" }.
        std::vector<std::wstring> SplitGroup(_In_ std::wstring_view path)
        {
            std::vector<std::wstring> parts;

            for (;;)
            {
                auto mark = path.find(L'>');
                auto part = Trim(path.substr(0, mark));

                if (!part.empty())
                {
                    parts.emplace_back(part);
                }

                if (mark == std::wstring_view::npos)
                {
                    return parts;
                }

                path.remove_prefix(mark + 1);
            }
        }

        std::wstring JoinGroup(_In_ std::vector<std::wstring> const& parts, _In_ size_t count)
        {
            std::wstring path;

            for (size_t i = 0; i < count; i++)
            {
                if (i > 0)
                {
                    path += L" > ";
                }

                path += parts[i];
            }

            return path;
        }

        // "Next pane group" becomes "NextPaneGroup": letters and digits only, each word capitalized.
        std::wstring MakeLineName(_In_ std::wstring_view name)
        {
            std::wstring out;
            bool startWord = true;

            for (auto c : name)
            {
                if (iswalnum(c))
                {
                    out += startWord ? static_cast<wchar_t>(towupper(c)) : c;
                    startWord = false;
                }
                else
                {
                    startWord = true;
                }
            }

            return out;
        }
    }

    _Use_decl_annotations_
    bool CommandRegistry::Register(CommandInfo info, std::function<void()> run, std::function<bool()> canRun)
    {
        auto entry = std::make_unique<Entry>();
        bool given = !info.lineName.empty();
        entry->info = std::move(info);
        entry->run = std::move(run);
        entry->canRun = std::move(canRun);
        return Add(std::move(entry), given);
    }

    _Use_decl_annotations_
    bool CommandRegistry::Register(CommandInfo info, CommandBody body, std::function<std::wstring()> whyNot)
    {
        auto entry = std::make_unique<Entry>();
        bool given = !info.lineName.empty();
        entry->info = std::move(info);
        entry->body = std::move(body);
        entry->whyNot = std::move(whyNot);
        return Add(std::move(entry), given);
    }

    _Use_decl_annotations_
    bool CommandRegistry::Add(std::unique_ptr<Entry> entry, bool lineNameGiven)
    {
        auto& info = entry->info;

        if (info.id.empty() || FindEntry(info.id))
        {
            return false;
        }

        auto taken = [&](std::wstring const& name)
        {
            return std::any_of(m_entries.begin(), m_entries.end(), [&](auto const& e)
            {
                return SameName(e->info.lineName, name) || SameName(e->info.id, name) || (!e->info.translatedLineName.empty() && SameName(e->info.translatedLineName, name));
            });
        };

        if (lineNameGiven)
        {
            if (taken(info.lineName))
            {
                return false;
            }
        }
        else
        {
            info.lineName = MakeLineName(info.name);

            if (info.lineName.empty() || taken(info.lineName))
            {
                info.lineName = info.id;
            }
        }

        m_entries.push_back(std::move(entry));
        NotifyCommands();
        return true;
    }

    _Use_decl_annotations_
    bool CommandRegistry::Unregister(std::wstring const& id)
    {
        auto found = std::find_if(m_entries.begin(), m_entries.end(), [&](auto const& e) { return e->info.id == id; });

        if (found == m_entries.end())
        {
            return false;
        }

        m_removed.push_back(std::move(*found));
        m_entries.erase(found);
        NotifyCommands();
        return true;
    }

    _Use_decl_annotations_
    int CommandRegistry::AddCommandsListener(std::function<void()> listener)
    {
        m_commandsListeners.emplace_back(m_nextToken, std::move(listener));
        return m_nextToken++;
    }

    void CommandRegistry::NotifyCommands()
    {
        // Copied first: a listener may add or remove listeners.
        auto listeners = m_commandsListeners;

        for (auto const& [token, listener] : listeners)
        {
            listener();
        }
    }

    _Use_decl_annotations_
    CommandRegistry::Entry const* CommandRegistry::FindEntry(std::wstring const& id) const
    {
        for (auto const& entry : m_entries)
        {
            if (entry->info.id == id)
            {
                return entry.get();
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    CommandInfo const* CommandRegistry::Find(std::wstring const& id) const
    {
        auto entry = FindEntry(id);
        return entry ? &entry->info : nullptr;
    }

    std::vector<CommandInfo const*> CommandRegistry::Commands() const
    {
        std::vector<CommandInfo const*> out;
        out.reserve(m_entries.size());

        for (auto const& entry : m_entries)
        {
            out.push_back(&entry->info);
        }

        return out;
    }

    std::vector<std::wstring> CommandRegistry::Groups() const
    {
        // Sorting the split paths, not the text, keeps each parent right before its children.
        std::vector<std::vector<std::wstring>> paths;

        for (auto const& entry : m_entries)
        {
            auto parts = SplitGroup(entry->info.group);

            for (size_t count = 1; count <= parts.size(); count++)
            {
                paths.emplace_back(parts.begin(), parts.begin() + static_cast<ptrdiff_t>(count));
            }
        }

        std::sort(paths.begin(), paths.end());
        paths.erase(std::unique(paths.begin(), paths.end()), paths.end());

        std::vector<std::wstring> out;
        out.reserve(paths.size());

        for (auto const& parts : paths)
        {
            out.push_back(JoinGroup(parts, parts.size()));
        }

        return out;
    }

    _Use_decl_annotations_
    void CommandRegistry::SetOverride(std::wstring const& id, std::vector<Shortcut> shortcuts)
    {
        m_unreadable.erase(id);
        m_overrides[id] = std::move(shortcuts);
        NotifyOverrides();
    }

    _Use_decl_annotations_
    void CommandRegistry::ClearOverride(std::wstring const& id)
    {
        m_unreadable.erase(id);
        m_overrides.erase(id);
        NotifyOverrides();
    }

    void CommandRegistry::ClearAllOverrides()
    {
        m_unreadable.clear();
        m_overrides.clear();
        NotifyOverrides();
    }

    _Use_decl_annotations_
    bool CommandRegistry::IsOverridden(std::wstring const& id) const
    {
        return m_overrides.contains(id);
    }

    _Use_decl_annotations_
    std::vector<Shortcut> const& CommandRegistry::EffectiveOf(Entry const& entry) const
    {
        auto found = m_overrides.find(entry.info.id);
        return found != m_overrides.end() ? found->second : entry.info.defaults;
    }

    _Use_decl_annotations_
    std::vector<Shortcut> CommandRegistry::Effective(std::wstring const& id) const
    {
        if (auto found = m_overrides.find(id); found != m_overrides.end())
        {
            return found->second;
        }

        auto entry = FindEntry(id);
        return entry ? entry->info.defaults : std::vector<Shortcut>{};
    }

    _Use_decl_annotations_
    bool CommandRegistry::CanRun(Entry const& entry) const
    {
        return (entry.run || entry.body) && WhyNotOf(entry).empty();
    }

    _Use_decl_annotations_
    bool CommandRegistry::CanRunForKey(Entry const& entry)
    {
        m_handlingKey = true;
        bool can = false;

        try
        {
            can = CanRun(entry);
        }
        catch (...)
        {
            m_handlingKey = false;
            throw;
        }

        m_handlingKey = false;
        return can;
    }

    _Use_decl_annotations_
    std::wstring CommandRegistry::WhyNotOf(Entry const& entry) const
    {
        if (!entry.run && !entry.body)
        {
            return text::Format(L"NotInThisApp", { entry.info.name });
        }

        if (entry.whyNot)
        {
            return entry.whyNot();
        }

        if (entry.canRun && !entry.canRun())
        {
            return text::Format(L"CantRunNow", { entry.info.name });
        }

        return {};
    }

    _Use_decl_annotations_
    std::wstring CommandRegistry::WhyNot(std::wstring const& id) const
    {
        auto entry = FindEntry(id);
        return entry ? WhyNotOf(*entry) : text::Format(L"NoSuchCommand", { id });
    }

    _Use_decl_annotations_
    std::shared_ptr<CommandRun> CommandRegistry::StartEntry(Entry const& entry, RunOptions options)
    {
        auto run = std::make_shared<CommandRun>(CommandRun::Tag{}, this, &entry.info, entry.body, std::move(options));
        auto why = WhyNotOf(entry);

        if (entry.body)
        {
            run->Begin(why);
        }
        else
        {
            run->BeginSimple(entry.run, why);
        }

        return run;
    }

    _Use_decl_annotations_
    std::shared_ptr<CommandRun> CommandRegistry::Start(std::wstring const& id, RunOptions options)
    {
        auto entry = FindEntry(id);
        return entry ? StartEntry(*entry, std::move(options)) : nullptr;
    }

    _Use_decl_annotations_
    std::shared_ptr<CommandRun> CommandRegistry::Report(std::wstring const& id, Record args, Source source, std::wstring message)
    {
        auto entry = FindEntry(id);

        if (!entry)
        {
            return nullptr;
        }

        RunOptions options;
        options.source = source;
        auto run = std::make_shared<CommandRun>(CommandRun::Tag{}, this, &entry->info, CommandBody{}, std::move(options));

        for (auto& [name, value] : args)
        {
            SetField(run->m_given, name, std::move(value));
        }

        run->Finish(RunState::Done, std::move(message));
        return run;
    }

    _Use_decl_annotations_
    std::shared_ptr<CommandRun> CommandRegistry::Ask(ParamInfo question, RunOptions options)
    {
        auto info = std::make_unique<CommandInfo>();
        info->id = AskCommandId;
        info->name = text::Get(L"QuestionName");
        info->lineName = L"Ask";
        info->recordable = false;
        auto name = question.name.empty() ? std::wstring(L"Answer") : question.name;
        question.name = name;
        info->params.push_back(std::move(question));

        CommandBody body = [name](Context& c) -> Task
        {
            co_return co_await c.Ask(name);
        };

        auto run = std::make_shared<CommandRun>(CommandRun::Tag{}, this, info.get(), body, std::move(options));
        run->m_ownedInfo = std::move(info);
        run->Begin({});
        return run;
    }

    _Use_decl_annotations_
    CommandInfo const* CommandRegistry::FindByName(std::wstring_view text, bool englishOnly) const
    {
        for (auto pass = 0; pass < 4; pass++)
        {
            if (englishOnly && pass >= 2)
            {
                break;
            }

            for (auto const& entry : m_entries)
            {
                auto const& info = entry->info;
                auto const& name = pass == 0 ? info.id : pass == 1 ? info.lineName : pass == 2 ? info.translatedLineName : info.name;

                if (!name.empty() && SameName(name, text))
                {
                    return &info;
                }
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    int CommandRegistry::AddRunListener(std::function<void(CommandRun const&)> listener)
    {
        m_runListeners.emplace_back(m_nextToken, std::move(listener));
        return m_nextToken++;
    }

    _Use_decl_annotations_
    int CommandRegistry::AddOverridesListener(std::function<void()> listener)
    {
        m_overridesListeners.emplace_back(m_nextToken, std::move(listener));
        return m_nextToken++;
    }

    _Use_decl_annotations_
    void CommandRegistry::RemoveListener(int token)
    {
        std::erase_if(m_runListeners, [&](auto const& l) { return l.first == token; });
        std::erase_if(m_overridesListeners, [&](auto const& l) { return l.first == token; });
        std::erase_if(m_commandsListeners, [&](auto const& l) { return l.first == token; });
    }

    _Use_decl_annotations_
    void CommandRegistry::RunFinished(CommandRun& run)
    {
        // Copied first: a listener may add or remove listeners.
        auto listeners = m_runListeners;

        for (auto const& [token, listener] : listeners)
        {
            listener(run);
        }
    }

    void CommandRegistry::NotifyOverrides()
    {
        auto listeners = m_overridesListeners;

        for (auto const& [token, listener] : listeners)
        {
            listener();
        }
    }

    _Use_decl_annotations_
    KeyResult CommandRegistry::HandleKey(KeyChord chord, std::vector<std::wstring> const& activeScopes)
    {
        if (IsModifierKey(chord.key))
        {
            return m_pending ? KeyResult::Waiting : KeyResult::NotHandled;
        }

        if (m_capture)
        {
            // Copied first: the capture may end itself (Enter or Esc) while it runs.
            auto capture = m_capture;
            capture(chord);
            return KeyResult::Handled;
        }

        std::vector<std::wstring const*> scopes;
        scopes.reserve(activeScopes.size() + 1);

        for (auto const& scope : activeScopes)
        {
            scopes.push_back(&scope);

            for (auto const& [from, alias] : m_scopeAliases)
            {
                if (from == scope)
                {
                    scopes.push_back(&alias);
                }
            }
        }

        std::wstring const everywhere;
        scopes.push_back(&everywhere);

        if (m_pending)
        {
            Shortcut wanted{ { *m_pending, chord } };
            m_pending.reset();

            for (auto scope : scopes)
            {
                for (auto const& entry : m_entries)
                {
                    if (entry->info.scope != *scope || !CanRunForKey(*entry))
                    {
                        continue;
                    }

                    for (auto const& shortcut : EffectiveOf(*entry))
                    {
                        if (shortcut == wanted)
                        {
                            StartEntry(*entry, RunOptions{ .source = Source::Key });
                            return KeyResult::Handled;
                        }
                    }
                }
            }

            return KeyResult::NotHandled;
        }

        for (auto scope : scopes)
        {
            bool starts = false;

            for (auto const& entry : m_entries)
            {
                if (entry->info.scope != *scope || !CanRunForKey(*entry))
                {
                    continue;
                }

                for (auto const& shortcut : EffectiveOf(*entry))
                {
                    if (shortcut.chords.size() == 1 && shortcut.chords[0] == chord)
                    {
                        StartEntry(*entry, RunOptions{ .source = Source::Key });
                        return KeyResult::Handled;
                    }

                    starts = starts || (shortcut.chords.size() == 2 && shortcut.chords[0] == chord);
                }
            }

            // A one-chord command in this scope wins over a two-chord one that starts the same.
            if (starts)
            {
                m_pending = chord;
                return KeyResult::Waiting;
            }
        }

        return KeyResult::NotHandled;
    }

    std::wstring CommandRegistry::PendingText() const
    {
        return m_pending ? text::Format(L"WaitingForSecondKey", { DisplayText(*m_pending) }) : std::wstring{};
    }

    void CommandRegistry::CancelPending()
    {
        m_pending.reset();
    }

    _Use_decl_annotations_
    void CommandRegistry::SetKeyCapture(std::function<void(KeyChord)> capture)
    {
        m_pending.reset();
        m_capture = std::move(capture);
    }
}
