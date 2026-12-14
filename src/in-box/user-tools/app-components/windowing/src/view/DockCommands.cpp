// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The manager's commands. Every move a mouse or a menu makes is also a command with the same
// arguments, so the command history, macros, and scripts can do what a drag did:
// "DockPane Pane=Explorer Target=Tracks Side=Below".
//
// Keyboard-only commands (F6, Ctrl+Tab, Alt+Minus...) take no arguments. Commands that change the
// layout take a pane by its title ("Explorer") or "Focused", and the windows they mean by a pane in
// them, or "Main". A finished mouse gesture is recorded once with ReportGesture, never per move.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockControls.h"
#include "HostWindow.h"
#include "DockTrace.h"
#include "Splitters.h"

#include "CommandRegistry.h"
#include "CommandRun.h"
#include "Shortcuts.h"

namespace docking::ui
{
    namespace
    {
        using commandkit::ParamInfo;
        using commandkit::ParamKind;
        using commandkit::Value;

        std::vector<commandkit::Shortcut> Keys(_In_ std::initializer_list<wchar_t const*> texts)
        {
            std::vector<commandkit::Shortcut> out;

            for (auto t : texts)
            {
                if (auto s = commandkit::ParseShortcut(t))
                {
                    out.push_back(*s);
                }
            }

            return out;
        }

        wchar_t const* SideWord(_In_ Side side)
        {
            switch (side)
            {
            case Side::Left:
                return L"Left";
            case Side::Right:
                return L"Right";
            case Side::Top:
                return L"Above";
            case Side::Bottom:
                return L"Below";
            default:
                return L"Tab";
            }
        }

        wchar_t const* EdgeWord(_In_ Side side)
        {
            switch (side)
            {
            case Side::Left:
                return L"Left";
            case Side::Right:
                return L"Right";
            case Side::Top:
                return L"Top";
            default:
                return L"Bottom";
            }
        }

        std::optional<Side> SideFrom(_In_ std::wstring const& word)
        {
            static std::pair<wchar_t const*, Side> const words[] = {
                { L"Left", Side::Left }, { L"Right", Side::Right }, { L"Above", Side::Top }, { L"Top", Side::Top },
                { L"Below", Side::Bottom }, { L"Bottom", Side::Bottom }, { L"Tab", Side::Center },
            };

            for (auto const& [w, s] : words)
            {
                if (_wcsicmp(w, word.c_str()) == 0)
                {
                    return s;
                }
            }

            return std::nullopt;
        }

        std::optional<std::pair<int, int>> Pair(_In_ std::wstring const& text)
        {
            int a = 0;
            int b = 0;

            if (swscanf_s(text.c_str(), L"%d , %d", &a, &b) == 2)
            {
                return std::pair{ a, b };
            }

            return std::nullopt;
        }

        ParamInfo Param(_In_ wchar_t const* name, _In_ std::wstring prompt, _In_ ParamKind kind)
        {
            ParamInfo p;
            p.name = name;
            p.prompt = std::move(prompt);
            p.kind = kind;
            return p;
        }

        ParamInfo Choice(_In_ wchar_t const* name, _In_ std::wstring prompt, _In_ std::vector<std::wstring> choices)
        {
            auto p = Param(name, std::move(prompt), ParamKind::Choice);
            p.choices = std::move(choices);
            return p;
        }

        // co_await in a command: asks the panes (DockManager::AskPanesMayClose) and carries on with the
        // answer, now or when the last one answers. The run is kept alive while it waits (a key press
        // doesn't keep its run). Busy: one of them is being asked already.
        struct MayClose
        {
            enum class Result { Yes, No, Busy };

            DockManager* manager;
            commandkit::Context* context;
            std::vector<PaneId> panes;
            Result result = Result::Yes;

            bool await_ready() const noexcept { return false; }

            bool await_suspend(_In_ std::coroutine_handle<> handle)
            {
                struct Shared
                {
                    bool inside = true;
                    std::optional<bool> early;
                };

                auto shared = std::make_shared<Shared>();
                auto keep = context->Run().shared_from_this();
                bool asked = manager->AskPanesMayClose(panes, [this, shared, keep, handle](bool yes) mutable
                    {
                        if (shared->inside)
                        {
                            shared->early = yes;
                            return;
                        }

                        result = yes ? Result::Yes : Result::No;
                        auto hold = std::move(keep);
                        handle.resume();
                    });
                shared->inside = false;

                if (!asked)
                {
                    result = Result::Busy;
                    return false;
                }

                if (shared->early)
                {
                    result = *shared->early ? Result::Yes : Result::No;
                    return false;
                }

                return true;
            }

            Result await_resume() const noexcept { return result; }
        };

        void Refused(_Inout_ commandkit::Context& c, _In_ MayClose::Result result, _In_ std::wstring const& what)
        {
            if (result == MayClose::Result::Busy)
            {
                c.Withdraw(text::Format(L"AlreadyAskingToClose", { what }));
            }

            if (result == MayClose::Result::No)
            {
                c.Withdraw(text::Format(L"StayedOpen", { what }));
            }
        }
        std::wstring Text(_In_ Value const& v)
        {
            if (v.GetKind() == Value::Kind::Ref)
            {
                return v.AsRef().id;
            }

            return v.AsText();
        }
    }

    // -------------------------------------------------------------------- names in commands

    // A pane's title when no other pane shares it, so resolve turns it back into the same pane;
    // otherwise its id.
    _Use_decl_annotations_
    std::wstring DockManager::PaneArg(PaneId const& pane) const
    {
        std::wstring title = PaneTitle(pane);
        int matches = 0;

        for (auto spec : Panes())
        {
            if (_wcsicmp(spec->title.c_str(), title.c_str()) == 0 || _wcsicmp(spec->id.c_str(), title.c_str()) == 0)
            {
                ++matches;
            }
        }

        return matches == 1 ? title : pane;
    }

    _Use_decl_annotations_
    std::wstring DockManager::WindowArg(WindowId window) const
    {
        auto w = m_layout.Window(window);

        if (!w || w->isMain)
        {
            return L"Main";
        }

        auto panes = m_layout.Panes(window);
        return panes.empty() ? L"Main" : PaneArg(panes.front());
    }

    // -------------------------------------------------------------------- running and reporting

    _Use_decl_annotations_
    void DockManager::ReportGesture(wchar_t const* commandId, std::vector<std::pair<std::wstring, std::wstring>> const& args)
    {
        if (!m_options.commands)
        {
            return;
        }

        commandkit::Record record;

        for (auto const& [name, value] : args)
        {
            record.emplace_back(name, Value(value));
        }

        Guarded(L"report", [&] { auto calling = CallingApp(); m_options.commands->Report(commandId, std::move(record), commandkit::Source::Mouse); });
    }

    _Use_decl_annotations_
    void DockManager::RunCommand(wchar_t const* commandId, std::vector<std::pair<std::wstring, std::wstring>> const& args, std::function<void()> const& fallback, bool fromKeyboard)
    {
        if (!m_options.commands || !m_options.commands->Find(commandId))
        {
            fallback();
            return;
        }

        commandkit::RunOptions options;
        options.source = fromKeyboard ? commandkit::Source::Key : commandkit::Source::Menu;

        for (auto const& [name, value] : args)
        {
            options.args.emplace_back(name, Value(value));
        }

        Guarded(L"menu command", [&] { auto calling = CallingApp(); m_options.commands->Start(commandId, std::move(options)); });
    }

    // -------------------------------------------------------------------- operations with details

    _Use_decl_annotations_
    bool DockManager::FloatPaneAt(PaneId const& pane, Placement const& placement)
    {
        return Change([&](Layout& l) { return l.Float(pane, placement) != NoWindow; }, text::Format(L"PaneInOwnWindow", { PaneTitle(pane) }), pane);
    }

    _Use_decl_annotations_
    bool DockManager::FloatGroupAt(NodeId group, Placement const& placement)
    {
        auto node = m_layout.FindNode(group);

        if (!node || !node->isGroup)
        {
            return false;
        }

        PaneId active = *node->ActivePane();
        return Change([&](Layout& l) { return l.FloatGroup(group, placement) != NoWindow; }, text::Format(L"GroupInOwnWindow", { GroupName(group) }), active);
    }

    _Use_decl_annotations_
    bool DockManager::DockWindowInto(WindowId window, NodeId targetGroup, Side side)
    {
        auto panes = m_layout.Panes(window);
        PaneId focus = panes.empty() ? PaneId{} : panes.front();
        std::wstring words = text::Format(L"WindowDockedInto", { WindowName(window), GroupName(targetGroup) });
        return Change([&](Layout& l) { return l.DockWindowInto(window, targetGroup, side); }, words, focus);
    }

    _Use_decl_annotations_
    bool DockManager::DockWindowToEdge(WindowId window, WindowId target, Side side)
    {
        auto panes = m_layout.Panes(window);
        PaneId focus = panes.empty() ? PaneId{} : panes.front();
        std::wstring words = text::Format(L"WindowDockedAlongEdge", { WindowName(window), WindowName(target) });
        return Change([&](Layout& l) { return l.DockWindowToEdge(window, target, side); }, words, focus);
    }

    _Use_decl_annotations_
    bool DockManager::OpenPaneBeside(PaneId const& pane, PaneId const& target, Side side, double share)
    {
        bool beside = pane != target && m_layout.Contains(target);
        wchar_t const* id = beside ? L"window.dock" : L"window.openPane";

        if (!m_options.commands || !m_options.commands->Find(id))
        {
            return beside ? OpenBesideNow(pane, target, side, share) : OpenPane(pane);
        }

        commandkit::RunOptions options;
        options.canAsk = false;
        options.args.emplace_back(L"Pane", Value(PaneArg(pane)));

        if (beside)
        {
            options.args.emplace_back(L"Target", Value(PaneArg(target)));
            options.args.emplace_back(L"Side", Value(SideWord(side)));

            if (share > 0 && share < 1)
            {
                options.args.emplace_back(L"Share", Value(share * 100));
            }
        }

        std::shared_ptr<commandkit::CommandRun> run;
        Guarded(L"open beside", [&] { auto calling = CallingApp(); run = m_options.commands->Start(id, std::move(options)); });
        return run && run->State() == commandkit::RunState::Done;
    }

    _Use_decl_annotations_
    bool DockManager::SetSplit(PaneId const& first, PaneId const& second, double percent)
    {
        auto a = m_layout.Find(first);
        auto b = m_layout.Find(second);

        if (!a || !b || a->window != b->window)
        {
            return false;
        }

        std::function<bool(Node const&, NodeId)> holds = [&](Node const& node, NodeId id)
        {
            if (node.id == id)
            {
                return true;
            }

            for (auto const& child : node.children)
            {
                if (holds(*child, id))
                {
                    return true;
                }
            }

            return false;
        };

        // Find the split where the first pane's side sits just before the second pane's side.
        NodeId child = a->group;

        while (true)
        {
            size_t index = 0;
            Node* parent = m_layout.Parent(child, &index);

            if (!parent)
            {
                return false;
            }

            if (index + 1 < parent->children.size() && holds(*parent->children[index + 1], b->group))
            {
                double total = 0;

                for (double w : parent->weights)
                {
                    total += w;
                }

                double pair = (parent->weights[index] + parent->weights[index + 1]) / total;
                double target = std::clamp(percent, 0.0, 100.0) / 100.0 * pair;
                double current = parent->weights[index] / total;
                NodeId split = parent->id;
                size_t at = index + 1;

                // Beside a bar there's no splitter (its row or column is as big as its content).
                if (auto host = Host(a->window); host && host->splitFit.contains(split) && !SplitterBetween(host->splitFit[split], at))
                {
                    return false;
                }

                std::wstring words = text::Format(L"PanesSplit", { PaneTitle(first), PaneTitle(second), std::format(L"{:.0f}", percent), std::format(L"{:.0f}", 100 - percent) });
                return Change([&](Layout& l) { return l.MoveSplitter(split, at, target - current, 0.0); }, words);
            }

            child = parent->id;
        }
    }

    _Use_decl_annotations_
    bool DockManager::SetFill(PaneId const& pane, bool on)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return false;
        }

        bool filled = !FilledPane(*m_layout.Window(place->window)).empty();
        return filled == on ? true : ToggleFill(pane);
    }

    _Use_decl_annotations_
    bool DockManager::SetPinned(WindowId window, bool on)
    {
        auto w = m_layout.Window(window);

        if (!w)
        {
            return false;
        }

        return w->pinned == on ? true : TogglePinned(window);
    }

    _Use_decl_annotations_
    bool DockManager::CloseGroup(NodeId group)
    {
        auto n = m_layout.FindNode(group);

        if (!n || !n->isGroup)
        {
            return false;
        }

        std::vector<PaneId> closable;

        for (auto const& p : n->panes)
        {
            auto spec = Pane(p);

            if (!spec || spec->canClose)
            {
                closable.push_back(p);
            }
        }

        std::wstring name = GroupName(group);
        return CloseChange(closable, [&](Layout& l)
            {
                bool any = false;

                for (auto const& p : closable)
                {
                    any = l.Close(p) || any;
                }

                return any;
            }, text::Format(L"NameClosed", { name }));
    }

    _Use_decl_annotations_
    bool DockManager::CloseFloatingWindow(WindowId window)
    {
        std::wstring name = WindowName(window);
        return CloseChange(m_layout.Panes(window), [&](Layout& l) { return l.CloseWindow(window); }, text::Format(L"NameClosed", { name }));
    }

    _Use_decl_annotations_
    bool DockManager::RenameWindow(WindowId window, std::wstring const& name)
    {
        auto w = m_layout.Window(window);

        if (!w || w->isMain)
        {
            return false;
        }

        std::wstring before = WindowName(window);
        return Change([&](Layout& l) { return l.SetName(window, name); }, name.empty() ? text::Format(L"WindowNamedForPanes", { before }) : text::Format(L"WindowRenamed", { before, name }));
    }

    _Use_decl_annotations_
    winrt::fire_and_forget DockManager::AskToRenameWindow(WindowId window)
    {
        auto host = Host(window);
        auto w = m_layout.Window(window);

        if (!host || !w || w->isMain)
        {
            co_return;
        }

        controls::ContentDialog dialog;
        dialog.XamlRoot(host->Root().XamlRoot());
        dialog.Title(winrt::box_value(text::Get(L"RenameDialogTitle")));
        dialog.PrimaryButtonText(text::Get(L"RenameDialogRename"));
        dialog.CloseButtonText(text::Get(L"RenameDialogCancel"));
        dialog.DefaultButton(controls::ContentDialogButton::Primary);
        controls::TextBox box;
        box.Header(winrt::box_value(text::Get(L"RenameDialogNameHeader")));
        box.Text(w->name);
        box.MinWidth(320);
        dialog.Content(box);
        std::wstring which = WindowArg(window);

        if (co_await dialog.ShowAsync() != controls::ContentDialogResult::Primary)
        {
            co_return;
        }

        std::wstring name(box.Text());

        while (!name.empty() && iswspace(name.back()))
        {
            name.pop_back();
        }

        RunCommand(L"window.renameWindow", { { L"Window", which }, { L"Name", name } }, [=, this] { RenameWindow(window, name); });
    }

    _Use_decl_annotations_
    void DockManager::OnSplitterReleased(NodeId split, size_t index)
    {
        auto node = m_layout.FindNode(split);

        if (!node || node->isGroup || index == 0 || index >= node->children.size())
        {
            return;
        }

        auto firstPane = [&](Node const& n)
        {
            std::vector<Node const*> groups;
            std::function<void(Node const&)> collect = [&](Node const& x)
            {
                if (x.isGroup)
                {
                    groups.push_back(&x);
                    return;
                }

                for (auto const& c : x.children)
                {
                    collect(*c);
                }
            };
            collect(n);
            return groups.empty() || !groups.front()->ActivePane() ? PaneId{} : *groups.front()->ActivePane();
        };

        PaneId first = firstPane(*node->children[index - 1]);
        PaneId second = firstPane(*node->children[index]);
        double a = node->weights[index - 1];
        double b = node->weights[index];

        if (!first.empty() && !second.empty() && a + b > 0)
        {
            ReportGesture(L"window.setSplit", { { L"First", PaneArg(first) }, { L"Second", PaneArg(second) }, { L"Percent", std::format(L"{:.0f}", 100.0 * a / (a + b)) } });
        }

        if (m_options.layoutChanged)
        {
            CallApp(m_options.layoutChanged);
        }
    }

    // -------------------------------------------------------------------- registering the commands

    void DockManager::RegisterCommands()
    {
        auto registry = m_options.commands;

        if (!registry)
        {
            return;
        }

        // A pane, by its title or id; or the focused pane.
        auto paneParam = [this](wchar_t const* name, std::wstring const& prompt, bool focusedDefault)
        {
            ParamInfo p = Param(name, prompt, ParamKind::Ref);
            p.refKind = L"pane";

            if (focusedDefault)
            {
                p.choices = { L"Focused" };
                p.defaultValue = Value(L"Focused");
                p.optional = true;
            }

            p.resolve = [this](Value const& answer, std::wstring& why) -> Value
            {
                std::wstring text = Text(answer);

                if (_wcsicmp(text.c_str(), L"Focused") == 0)
                {
                    return Value(L"Focused");
                }

                // An id wins over a title, so a line written with an id finds that exact pane.
                for (auto spec : Panes())
                {
                    if (_wcsicmp(spec->id.c_str(), text.c_str()) == 0)
                    {
                        return Value(commandkit::Ref{ L"pane", spec->id });
                    }
                }

                for (auto spec : Panes())
                {
                    if (_wcsicmp(spec->title.c_str(), text.c_str()) == 0)
                    {
                        return Value(commandkit::Ref{ L"pane", spec->id });
                    }
                }

                why = text::Format(L"NoPaneCalled", { text });
                return Value();
            };

            // History lines show a pane by title; an empty answer makes them write @pane:id.
            p.describe = [this](Value const& answer) -> std::wstring
            {
                if (answer.GetKind() != Value::Kind::Ref)
                {
                    return {};
                }

                PaneId id = answer.AsRef().id;
                std::wstring arg = PaneArg(id);
                return arg == id ? std::wstring() : arg;
            };

            return p;
        };

        // The window a pane is in, or the main window.
        auto windowParam = [&](wchar_t const* name, std::wstring const& prompt)
        {
            auto p = paneParam(name, prompt, false);
            p.choices = { L"Main" };
            auto inner = p.resolve;
            p.resolve = [inner](Value const& answer, std::wstring& why) -> Value
            {
                return _wcsicmp(Text(answer).c_str(), L"Main") == 0 ? Value(L"Main") : inner(answer, why);
            };
            return p;
        };

        auto paneFrom = [this](Value const& v) -> PaneId
        {
            std::wstring text = Text(v);
            return text.empty() || _wcsicmp(text.c_str(), L"Focused") == 0 ? m_focusedPane : text;
        };

        auto windowFrom = [this](Value const& v) -> WindowId
        {
            std::wstring text = Text(v);

            if (text.empty() || _wcsicmp(text.c_str(), L"Main") == 0)
            {
                return m_layout.MainWindow()->id;
            }

            auto place = m_layout.Find(text);
            return place ? place->window : NoWindow;
        };

        auto groupOf = [this](PaneId const& pane) -> NodeId
        {
            auto place = m_layout.Find(pane);
            return place ? place->group : NoNode;
        };

        auto placementFrom = [this](Value const& at, Value const& size) -> std::optional<Placement>
        {
            auto a = Pair(at.AsText());
            auto s = Pair(size.AsText());

            if (!a && !s)
            {
                return std::nullopt;
            }

            POINT where{ a ? a->first : 200, a ? a->second : 200 };
            HWND main = MainHwnd();
            double scale = main ? GetDpiForWindow(main) / 96.0 : 1.0;
            int width = s ? s->first : static_cast<int>(m_options.floatWidth * scale);
            int height = s ? s->second : static_cast<int>(m_options.floatHeight * scale);
            return NewFloatPlacement(where, width, height, POINT{ 0, 0 });
        };

        auto sides = std::vector<std::wstring>{ L"Left", L"Right", L"Above", L"Below", L"Tab" };
        auto edges = std::vector<std::wstring>{ L"Left", L"Right", L"Top", L"Bottom" };
        auto at = Param(L"At", text::Get(L"AtPrompt"), ParamKind::Text);
        at.optional = true;
        auto size = Param(L"Size", text::Get(L"SizePrompt"), ParamKind::Text);
        size.optional = true;
        auto on = Param(L"On", text::Get(L"OnPrompt"), ParamKind::Bool);
        on.optional = true;
        auto share = Param(L"Share", text::Get(L"SharePrompt"), ParamKind::Number);
        share.optional = true;
        share.min = 0;
        share.max = 100;
        share.unit = L"%";

        // Line names are in English, so scripts read the same in every language. A line name
        // another command already has gives way to the id.
        auto add = [registry](commandkit::CommandInfo info, auto body)
        {
            if (!registry->Register(info, body) && registry->Find(info.id) == nullptr)
            {
                info.lineName = info.id;
                registry->Register(std::move(info), std::move(body));
            }
        };

        auto simple = [&](wchar_t const* id, std::wstring name, wchar_t const* lineName, std::wstring group, std::wstring description, std::vector<commandkit::Shortcut> keys, bool standard, std::function<void()> run)
        {
            commandkit::CommandInfo info;
            info.id = id;
            info.name = std::move(name);
            info.lineName = lineName;
            info.group = std::move(group);
            info.description = std::move(description);
            info.defaults = std::move(keys);
            info.standard = standard;
            add(std::move(info), std::move(run));
        };

        auto withParams = [&](wchar_t const* id, std::wstring name, wchar_t const* lineName, std::wstring group, std::wstring description, std::vector<commandkit::Shortcut> keys, bool standard, std::vector<ParamInfo> params, commandkit::CommandBody body)
        {
            commandkit::CommandInfo info;
            info.id = id;
            info.name = std::move(name);
            info.lineName = lineName;
            info.group = std::move(group);
            info.description = std::move(description);
            info.defaults = std::move(keys);
            info.standard = standard;
            info.params = std::move(params);
            add(std::move(info), std::move(body));
        };

        // ---- focus and tabs: keys only
        simple(L"window.nextGroup", text::Get(L"WindowNextGroupName"), L"NextPaneGroup", text::Get(L"GroupWindowFocus"), text::Get(L"WindowNextGroupDescription"), Keys({ L"F6" }), true, [this] { FocusNextGroup(false); });
        simple(L"window.previousGroup", text::Get(L"WindowPreviousGroupName"), L"PreviousPaneGroup", text::Get(L"GroupWindowFocus"), text::Get(L"WindowPreviousGroupDescription"), Keys({ L"Shift+F6" }), true, [this] { FocusNextGroup(true); });
        simple(L"window.switcher", text::Get(L"WindowSwitcherName"), L"SwitchToAWindowOrPane", text::Get(L"GroupWindowFocus"), text::Get(L"WindowSwitcherDescription"), Keys({ L"Ctrl+Tab" }), false, [this] { ShowSwitcher(false); });
        simple(L"window.switcherBack", text::Get(L"WindowSwitcherBackName"), L"SwitchToAWindowOrPaneBackwards", text::Get(L"GroupWindowFocus"), text::Get(L"WindowSwitcherBackDescription"), Keys({ L"Ctrl+Shift+Tab" }), false, [this] { ShowSwitcher(true); });
        simple(L"window.nextTab", text::Get(L"WindowNextTabName"), L"NextTab", text::Get(L"GroupWindowTabs"), text::Get(L"WindowNextTabDescription"), Keys({ L"Ctrl+Page Down" }), false, [this] { NextTab(false); });
        simple(L"window.previousTab", text::Get(L"WindowPreviousTabName"), L"PreviousTab", text::Get(L"GroupWindowTabs"), text::Get(L"WindowPreviousTabDescription"), Keys({ L"Ctrl+Page Up" }), false, [this] { NextTab(true); });
        simple(L"window.moveTabRight", text::Get(L"WindowMoveTabRightName"), L"MoveTabRight", text::Get(L"GroupWindowTabs"), text::Get(L"WindowMoveTabRightDescription"), Keys({ L"Ctrl+Shift+Page Down" }), false, [this] { MoveTab(m_focusedPane, 1); });
        simple(L"window.moveTabLeft", text::Get(L"WindowMoveTabLeftName"), L"MoveTabLeft", text::Get(L"GroupWindowTabs"), text::Get(L"WindowMoveTabLeftDescription"), Keys({ L"Ctrl+Shift+Page Up" }), false, [this] { MoveTab(m_focusedPane, -1); });
        simple(L"window.paneMenu", text::Get(L"WindowPaneMenuName"), L"PaneMenu", text::Get(L"GroupWindowPanes"), text::Get(L"WindowPaneMenuDescription"), Keys({ L"Alt+Minus" }), false, [this] { ShowPaneMenu(m_focusedPane, false); });
        simple(L"window.groupMenu", text::Get(L"WindowGroupMenuName"), L"GroupMenu", text::Get(L"GroupWindowPanes"), text::Get(L"WindowGroupMenuDescription"), Keys({ L"Shift+Alt+Minus" }), false, [this] { ShowPaneMenu(m_focusedPane, true); });
        simple(L"window.keyboardMove", text::Get(L"WindowKeyboardMoveName"), L"MovePaneWithTheKeyboard", text::Get(L"GroupWindowPanes"), text::Get(L"WindowKeyboardMoveDescription"), {}, false, [this] { StartKeyboardMove(m_focusedPane, false); });
        simple(L"window.undoLayout", text::Get(L"WindowUndoLayoutName"), L"UndoLayoutChange", text::Get(L"GroupWindowLayouts"), text::Get(L"WindowUndoLayoutDescription"), {}, false, [this] { Undo(); });
        simple(L"window.redoLayout", text::Get(L"WindowRedoLayoutName"), L"RedoLayoutChange", text::Get(L"GroupWindowLayouts"), text::Get(L"WindowRedoLayoutDescription"), {}, false, [this] { Redo(); });

        // No default key: a recovery command, reached from the command palette or a menu, and the
        // user can give it one.
        withParams(L"window.resetPlacements", text::Get(L"WindowResetPlacementsName"), L"ResetWindowPositionsAndSizes", text::Get(L"GroupWindowLayouts"), text::Get(L"WindowResetPlacementsDescription"), {}, false, {},
            [this](commandkit::Context& c) -> commandkit::Task
            {
                if (!ResetWindowPlacements())
                {
                    c.Fail(text::Get(L"WindowPlacementsCantReset"));
                }

                co_return {};
            });

        // ---- moves a mouse can make, with the same arguments
        withParams(L"window.moveTab", text::Get(L"WindowMoveTabName"), L"MoveTab", text::Get(L"GroupWindowTabs"), text::Get(L"WindowMoveTabDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"WindowMoveTabPanePrompt"), true), [] { auto p = Param(L"To", text::Get(L"WindowMoveTabToPrompt"), ParamKind::Int); p.min = 1; return p; }() },
            [this, paneFrom](commandkit::Context& c) -> commandkit::Task
            {
                PaneId pane = paneFrom(c.Arg(L"Pane"));
                auto to = (co_await c.Ask(L"To")).AsInt();
                auto place = m_layout.Find(pane);

                if (!place)
                {
                    c.Fail(text::Get(L"PaneNotOpen"));
                }

                if (!MoveTab(pane, static_cast<int>(to - 1) - static_cast<int>(place->index)) && static_cast<size_t>(to - 1) != place->index)
                {
                    c.Fail(text::Get(L"TabCantGoThere"));
                }

                co_return {};
            });

        withParams(L"window.float", text::Get(L"WindowFloatName"), L"FloatPane", text::Get(L"GroupWindowPanes"), text::Get(L"WindowFloatDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"WhichPanePrompt"), true), at, size },
            [this, paneFrom, placementFrom](commandkit::Context& c) -> commandkit::Task
            {
                PaneId pane = paneFrom(c.Arg(L"Pane"));
                auto placement = placementFrom(c.Arg(L"At"), c.Arg(L"Size"));

                if (!(placement ? FloatPaneAt(pane, *placement) : FloatPane(pane)))
                {
                    c.Fail(text::Get(L"PaneCantFloat"));
                }

                co_return {};
            });

        withParams(L"window.floatGroup", text::Get(L"WindowFloatGroupName"), L"FloatGroup", text::Get(L"GroupWindowPanes"), text::Get(L"WindowFloatGroupDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInGroupPrompt"), true), at, size },
            [this, paneFrom, placementFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                NodeId group = groupOf(paneFrom(c.Arg(L"Pane")));
                auto placement = placementFrom(c.Arg(L"At"), c.Arg(L"Size"));

                if (!(placement ? FloatGroupAt(group, *placement) : FloatGroup(group)))
                {
                    c.Fail(text::Get(L"GroupCantFloat"));
                }

                co_return {};
            });

        withParams(L"window.dock", text::Get(L"WindowDockName"), L"DockPane", text::Get(L"GroupWindowPanes"), text::Get(L"WindowDockDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"WhichPanePrompt"), true), paneParam(L"Target", text::Get(L"TargetPanePrompt"), false), Choice(L"Side", text::Get(L"SidePrompt"), sides), share },
            [this, paneFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                PaneId pane = paneFrom(c.Arg(L"Pane"));
                PaneId target = paneFrom(co_await c.Ask(L"Target"));
                auto side = SideFrom((co_await c.Ask(L"Side")).AsText());
                Value part = c.Arg(L"Share");
                auto there = m_layout.Find(target);
                bool moved = m_layout.Contains(pane) && part.IsNothing() && !(there && there->collapsed);

                if (!side || !(moved ? DockPane(pane, groupOf(target), *side) : OpenBesideNow(pane, target, *side, part.IsNothing() ? 0.0 : part.AsNumber() / 100)))
                {
                    c.Fail(text::Get(L"PaneCantDockThere"));
                }

                co_return {};
            });

        withParams(L"window.dockGroup", text::Get(L"WindowDockGroupName"), L"DockGroup", text::Get(L"GroupWindowPanes"), text::Get(L"WindowDockGroupDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInGroupPrompt"), true), paneParam(L"Target", text::Get(L"TargetPanePrompt"), false), Choice(L"Side", text::Get(L"SidePrompt"), sides) },
            [this, paneFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                NodeId group = groupOf(paneFrom(c.Arg(L"Pane")));
                PaneId target = paneFrom(co_await c.Ask(L"Target"));
                auto side = SideFrom((co_await c.Ask(L"Side")).AsText());

                if (!side || !DockGroup(group, groupOf(target), *side))
                {
                    c.Fail(text::Get(L"GroupCantDockThere"));
                }

                co_return {};
            });

        withParams(L"window.dockWindow", text::Get(L"WindowDockWindowName"), L"DockWindow", text::Get(L"GroupWindowWindows"), text::Get(L"WindowDockWindowDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInFloatingWindowPrompt"), false), paneParam(L"Target", text::Get(L"TargetPanePrompt"), false), Choice(L"Side", text::Get(L"SidePrompt"), sides) },
            [this, paneFrom, windowFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                WindowId window = windowFrom(co_await c.Ask(L"Pane"));
                PaneId target = paneFrom(co_await c.Ask(L"Target"));
                auto side = SideFrom((co_await c.Ask(L"Side")).AsText());

                if (!side || !DockWindowInto(window, groupOf(target), *side))
                {
                    c.Fail(text::Get(L"WindowCantDockThere"));
                }

                co_return {};
            });

        withParams(L"window.dockToEdge", text::Get(L"WindowDockToEdgeName"), L"DockPaneToEdge", text::Get(L"GroupWindowPanes"), text::Get(L"WindowDockToEdgeDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"WhichPanePrompt"), true), windowParam(L"Window", text::Get(L"WindowPrompt")), Choice(L"Edge", text::Get(L"EdgePrompt"), edges) },
            [this, paneFrom, windowFrom](commandkit::Context& c) -> commandkit::Task
            {
                PaneId pane = paneFrom(c.Arg(L"Pane"));
                WindowId window = windowFrom(co_await c.Ask(L"Window"));
                auto side = SideFrom((co_await c.Ask(L"Edge")).AsText());

                if (!side || !DockPaneToEdge(pane, window, *side))
                {
                    c.Fail(text::Get(L"PaneCantDockAlongEdge"));
                }

                co_return {};
            });

        withParams(L"window.dockGroupToEdge", text::Get(L"WindowDockGroupToEdgeName"), L"DockGroupToEdge", text::Get(L"GroupWindowPanes"), text::Get(L"WindowDockGroupToEdgeDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInGroupPrompt"), true), windowParam(L"Window", text::Get(L"WindowPrompt")), Choice(L"Edge", text::Get(L"EdgePrompt"), edges) },
            [this, paneFrom, windowFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                NodeId group = groupOf(paneFrom(c.Arg(L"Pane")));
                WindowId window = windowFrom(co_await c.Ask(L"Window"));
                auto side = SideFrom((co_await c.Ask(L"Edge")).AsText());

                if (!side || !DockGroupToEdge(group, window, *side))
                {
                    c.Fail(text::Get(L"GroupCantDockAlongEdge"));
                }

                co_return {};
            });

        withParams(L"window.dockWindowToEdge", text::Get(L"WindowDockWindowToEdgeName"), L"DockWindowToEdge", text::Get(L"GroupWindowWindows"), text::Get(L"WindowDockWindowToEdgeDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInFloatingWindowPrompt"), false), windowParam(L"Window", text::Get(L"WindowPrompt")), Choice(L"Edge", text::Get(L"EdgePrompt"), edges) },
            [this, windowFrom](commandkit::Context& c) -> commandkit::Task
            {
                WindowId window = windowFrom(co_await c.Ask(L"Pane"));
                WindowId target = windowFrom(co_await c.Ask(L"Window"));
                auto side = SideFrom((co_await c.Ask(L"Edge")).AsText());

                if (!side || !DockWindowToEdge(window, target, *side))
                {
                    c.Fail(text::Get(L"WindowCantDockAlongEdge"));
                }

                co_return {};
            });

        withParams(L"window.setSplit", text::Get(L"WindowSetSplitName"), L"SetSplit", text::Get(L"GroupWindowPanes"), text::Get(L"WindowSetSplitDescription"), {}, false,
            { paneParam(L"First", text::Get(L"WindowSetSplitFirstPrompt"), false), paneParam(L"Second", text::Get(L"WindowSetSplitSecondPrompt"), false), [] { auto p = Param(L"Percent", text::Get(L"WindowSetSplitPercentPrompt"), ParamKind::Number); p.min = 0; p.max = 100; p.unit = L"%"; return p; }() },
            [this, paneFrom](commandkit::Context& c) -> commandkit::Task
            {
                PaneId first = paneFrom(co_await c.Ask(L"First"));
                PaneId second = paneFrom(co_await c.Ask(L"Second"));
                double percent = (co_await c.Ask(L"Percent")).AsNumber();

                if (!SetSplit(first, second, percent))
                {
                    c.Fail(text::Get(L"PanesNotSideBySide"));
                }

                co_return {};
            });

        withParams(L"window.openPane", text::Get(L"WindowOpenPaneName"), L"OpenPane", text::Get(L"GroupWindowPanes"), text::Get(L"WindowOpenPaneDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"WhichPanePrompt"), false) },
            [this, paneFrom](commandkit::Context& c) -> commandkit::Task
            {
                if (!OpenPane(paneFrom(co_await c.Ask(L"Pane"))))
                {
                    c.Fail(text::Get(L"PaneCantOpen"));
                }

                co_return {};
            });

        withParams(L"window.closePane", text::Get(L"WindowClosePaneName"), L"ClosePane", text::Get(L"GroupWindowPanes"), text::Get(L"WindowClosePaneDescription"), Keys({ L"Ctrl+F4" }), true,
            { paneParam(L"Pane", text::Get(L"WhichPanePrompt"), true) },
            [this, paneFrom](commandkit::Context& c) -> commandkit::Task
            {
                PaneId pane = paneFrom(c.Arg(L"Pane"));

                if (m_layout.Contains(pane) && (!Pane(pane) || Pane(pane)->canClose))
                {
                    Refused(c, co_await MayClose{ this, &c, { pane } }, PaneTitle(pane));
                }

                if (!ClosePane(pane))
                {
                    c.Fail(text::Get(L"PaneCantClose"));
                }

                co_return {};
            });

        withParams(L"window.closeGroup", text::Get(L"WindowCloseGroupName"), L"CloseGroup", text::Get(L"GroupWindowPanes"), text::Get(L"WindowCloseGroupDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInGroupPrompt"), true) },
            [this, paneFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                NodeId group = groupOf(paneFrom(c.Arg(L"Pane")));

                if (auto n = m_layout.FindNode(group); n && n->isGroup)
                {
                    std::vector<PaneId> panes = n->panes;
                    Refused(c, co_await MayClose{ this, &c, panes }, GroupName(group));
                }

                if (!CloseGroup(group))
                {
                    c.Fail(text::Get(L"GroupCantClose"));
                }

                co_return {};
            });

        withParams(L"window.closeWindow", text::Get(L"WindowCloseWindowName"), L"CloseWindow", text::Get(L"GroupWindowWindows"), text::Get(L"WindowCloseWindowDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInFloatingWindowPrompt"), false) },
            [this, windowFrom](commandkit::Context& c) -> commandkit::Task
            {
                WindowId window = windowFrom(co_await c.Ask(L"Pane"));

                if (auto w = m_layout.Window(window); w && !w->isMain)
                {
                    Refused(c, co_await MayClose{ this, &c, m_layout.Panes(window) }, WindowName(window));
                }

                if (!CloseFloatingWindow(window))
                {
                    c.Fail(text::Get(L"OnlyFloatingWindowCloses"));
                }

                co_return {};
            });

        withParams(L"window.fill", text::Get(L"WindowFillName"), L"FillWindow", text::Get(L"GroupWindowPanes"), text::Get(L"WindowFillDescription"), Keys({ L"Shift+Alt+Enter" }), false,
            { paneParam(L"Pane", text::Get(L"WhichPanePrompt"), true), on },
            [this, paneFrom](commandkit::Context& c) -> commandkit::Task
            {
                PaneId pane = paneFrom(c.Arg(L"Pane"));
                Value state = c.Arg(L"On");

                if (!(state.IsNothing() ? ToggleFill(pane) : SetFill(pane, state.AsBool())))
                {
                    c.Fail(text::Get(L"PaneNotOpen"));
                }

                co_return {};
            });

        withParams(L"window.pin", text::Get(L"WindowPinName"), L"PinWindowOnTop", text::Get(L"GroupWindowWindows"), text::Get(L"WindowPinDescription"), {}, false,
            { windowParam(L"Window", text::Get(L"WindowPrompt")), on },
            [this, windowFrom](commandkit::Context& c) -> commandkit::Task
            {
                Value which = c.Arg(L"Window");
                WindowId window = which.IsNothing() ? FocusedWindow() : windowFrom(which);
                Value state = c.Arg(L"On");

                if (!(state.IsNothing() ? TogglePinned(window) : SetPinned(window, state.AsBool())))
                {
                    c.Fail(text::Get(L"NoSuchWindow"));
                }

                co_return {};
            });

        withParams(L"window.renameWindow", text::Get(L"WindowRenameWindowName"), L"RenameWindow", text::Get(L"GroupWindowWindows"), text::Get(L"WindowRenameWindowDescription"), {}, false,
            { paneParam(L"Window", text::Get(L"PaneInFloatingWindowPrompt"), false), Param(L"Name", text::Get(L"WindowRenameWindowNamePrompt"), ParamKind::Text) },
            [this, windowFrom](commandkit::Context& c) -> commandkit::Task
            {
                WindowId window = windowFrom(co_await c.Ask(L"Window"));
                std::wstring name = (co_await c.Ask(L"Name")).AsText();

                if (!RenameWindow(window, name))
                {
                    c.Fail(text::Get(L"OnlyFloatingWindowRenamed"));
                }

                co_return {};
            });

        withParams(L"window.lockDragging", text::Get(L"WindowLockDraggingName"), L"LockPaneDragging", text::Get(L"GroupWindowPanes"), text::Get(L"WindowLockDraggingDescription"), {}, false,
            { on },
            [this](commandkit::Context& c) -> commandkit::Task
            {
                Value state = c.Arg(L"On");
                SetDraggingLocked(state.IsNothing() ? !m_locked : state.AsBool());
                co_return {};
            });

        // ---- collapsing groups to a window's edge
        auto collapseEdge = Choice(L"Edge", text::Get(L"WindowCollapseGroupEdgePrompt"), { L"Nearest", L"Left", L"Right", L"Top", L"Bottom" });
        collapseEdge.defaultValue = Value(L"Nearest");
        collapseEdge.optional = true;

        withParams(L"window.collapseGroup", text::Get(L"WindowCollapseGroupName"), L"CollapseGroupToEdge", text::Get(L"GroupWindowPanes"), text::Get(L"WindowCollapseGroupDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInGroupPrompt"), true), collapseEdge },
            [this, paneFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                NodeId group = groupOf(paneFrom(c.Arg(L"Pane")));
                Value which = c.Arg(L"Edge");
                std::wstring word = which.IsNothing() ? L"Nearest" : which.AsText();
                auto side = _wcsicmp(word.c_str(), L"Nearest") == 0 ? std::optional<Side>{} : SideFrom(word);

                if ((_wcsicmp(word.c_str(), L"Nearest") != 0 && (!side || *side == Side::Center)) || !CollapseGroup(group, side))
                {
                    c.Fail(text::Get(L"GroupCantCollapseThere"));
                }

                co_return {};
            });

        withParams(L"window.expandGroup", text::Get(L"WindowExpandGroupName"), L"DockGroupBack", text::Get(L"GroupWindowPanes"), text::Get(L"WindowExpandGroupDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInCollapsedGroupPrompt"), true) },
            [this, paneFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                if (!ExpandGroup(groupOf(paneFrom(c.Arg(L"Pane")))))
                {
                    c.Fail(text::Get(L"PaneNotCollapsed"));
                }

                co_return {};
            });

        withParams(L"window.slideOut", text::Get(L"WindowSlideOutName"), L"SlideOutPane", text::Get(L"GroupWindowPanes"), text::Get(L"WindowSlideOutDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"WindowSlideOutPanePrompt"), false) },
            [this, paneFrom](commandkit::Context& c) -> commandkit::Task
            {
                PaneId pane = paneFrom(co_await c.Ask(L"Pane"));

                if (m_slidOut != pane && !ShowSlideOut(pane))
                {
                    c.Fail(text::Get(L"PaneNotCollapsed"));
                }

                co_return {};
            });

        withParams(L"window.setSlideOutSize", text::Get(L"WindowSetSlideOutSizeName"), L"SetSlideOutSize", text::Get(L"GroupWindowPanes"), text::Get(L"WindowSetSlideOutSizeDescription"), {}, false,
            { paneParam(L"Pane", text::Get(L"PaneInCollapsedGroupPrompt"), true), [] { auto p = Param(L"Size", text::Get(L"WindowSetSlideOutSizeSizePrompt"), ParamKind::Number); p.min = 120; p.unit = L"px"; return p; }() },
            [this, paneFrom, groupOf](commandkit::Context& c) -> commandkit::Task
            {
                NodeId group = groupOf(paneFrom(c.Arg(L"Pane")));
                double size = (co_await c.Ask(L"Size")).AsNumber();

                if (!SetSlideOutSize(group, size))
                {
                    c.Fail(text::Get(L"PaneNotCollapsed"));
                }

                co_return {};
            });

        RegisterEscapeCommand();
        RegisterAppearanceCommands();
    }
}
