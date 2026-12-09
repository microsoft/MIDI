// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CommandRun.h"
#include "CommandRegistry.h"
#include "CommandKitText.h"

namespace
{
    // Logs the exception being handled. WIL fail-fasts on an exception type it doesn't recognize, and
    // a command can throw anything, so an unknown type is logged by its HRESULT alone; the run still
    // reports the failure.
    void LogCaughtError() noexcept
    {
        try
        {
            throw;
        }
        catch (std::exception const&)
        {
            LOG_CAUGHT_EXCEPTION();
        }
        catch (winrt::hresult_error const&)
        {
            LOG_CAUGHT_EXCEPTION();
        }
        catch (...)
        {
            LOG_HR(HRESULT_FROM_WIN32(ERROR_UNHANDLED_EXCEPTION));
        }
    }

    // Whether name is all of a choice, not just its start: its English word, its name in the app's
    // language, or the name the English app shows for it.
    bool IsWholeChoiceName(_In_ commandkit::ParamInfo const& param, _In_ std::wstring const& choice, _In_ std::wstring_view name)
    {
        if (commandkit::SameName(choice, name) || commandkit::SameName(commandkit::ChoiceName(param, choice), name))
        {
            return true;
        }

        if (!param.choiceEnglishNames.empty() && param.choiceEnglishNames.size() == param.choices.size())
        {
            for (size_t i = 0; i < param.choices.size(); i++)
            {
                if (commandkit::SameName(param.choices[i], choice) && commandkit::SameName(param.choiceEnglishNames[i], name))
                {
                    return true;
                }
            }
        }

        return false;
    }
}

namespace commandkit
{
    _Use_decl_annotations_
    std::wstring_view SourceName(Source source)
    {
        switch (source)
        {
        case Source::Key: return L"key";
        case Source::Menu: return L"menu";
        case Source::Button: return L"button";
        case Source::Mouse: return L"mouse";
        case Source::Line: return L"line";
        case Source::Macro: return L"macro";
        case Source::Script: return L"script";
        case Source::Node: return L"node";
        case Source::Api: return L"api";
        default: return L"other";
        }
    }

    _Use_decl_annotations_
    std::wstring TooManyAnswers(CommandInfo const& info, size_t takes, std::vector<Value> const& extra, ParamInfo const* byName)
    {
        auto plain = [](Value const& v) { return v.GetKind() == Value::Kind::Text ? v.AsText() : v.Describe(); };

        std::wstring takesText = takes == 0 ? text::Format(L"TakesNoPlainAnswers", { info.name })
            : takes == 1 ? text::Format(L"TakesOnePlainAnswer", { info.name })
            : text::Format(L"TakesPlainAnswers", { info.name, std::to_wstring(takes) });

        std::wstring extraText;

        if (extra.size() == 1)
        {
            extraText = text::Format(L"OneTooMany", { plain(extra[0]) });
        }
        else
        {
            std::wstring list;

            for (size_t i = 0; i < extra.size(); i++)
            {
                list = i == 0 ? plain(extra[i]) : text::Format(i + 1 == extra.size() ? L"ListLast" : L"ListMore", { list, plain(extra[i]) });
            }

            extraText = text::Format(L"SomeTooMany", { list, std::to_wstring(extra.size()) });
        }

        auto out = text::Format(L"TooManyAnswers", { takesText, extraText });

        if (byName && !extra.empty())
        {
            auto value = plain(extra[0]);
            auto give = text::Format(L"GiveByName", { byName->name, value.find(L' ') != std::wstring::npos ? L"\"" + value + L"\"" : value });
            out = text::Format(L"TwoSentences", { out, give });
        }

        return out;
    }

    // ------------------------------------------------------------------ Task

    Task Task::promise_type::get_return_object() noexcept
    {
        return Task(std::coroutine_handle<promise_type>::from_promise(*this));
    }

    _Use_decl_annotations_
    void Task::promise_type::FinalAwaiter::await_suspend(std::coroutine_handle<promise_type> handle) noexcept
    {
        // The frame stays suspended here until the run (which owns the Task) is destroyed.
        if (auto owner = handle.promise().run)
        {
            owner->BodyFinished();
        }
    }

    _Use_decl_annotations_
    Task& Task::operator=(Task&& other) noexcept
    {
        if (this != &other)
        {
            if (m_handle)
            {
                m_handle.destroy();
            }

            m_handle = std::exchange(other.m_handle, {});
        }

        return *this;
    }

    Task::~Task()
    {
        if (m_handle)
        {
            m_handle.destroy();
        }
    }

    // ------------------------------------------------------------------ Context

    bool Context::AskAwaiter::await_ready()
    {
        return context->m_run->TakeGiven(name, answer);
    }

    _Use_decl_annotations_
    void Context::AskAwaiter::await_suspend(std::coroutine_handle<> handle)
    {
        context->m_run->StartAsking(name, handle);
    }

    Value Context::AskAwaiter::await_resume()
    {
        if (!answer.IsNothing())
        {
            return std::move(answer);
        }

        return context->m_run->TakeAnswer();
    }

    _Use_decl_annotations_
    Value Context::Arg(std::wstring_view param) const
    {
        return m_run->ArgOf(param);
    }

    _Use_decl_annotations_
    bool Context::Given(std::wstring_view param) const
    {
        return FindField(m_run->m_given, param) || FindField(m_run->m_asked, param);
    }

    Source Context::GetSource() const
    {
        return m_run->GetSource();
    }

    bool Context::CanAsk() const
    {
        return m_run->CanAsk();
    }

    bool Context::NoDialog() const
    {
        return m_run->NoDialog();
    }

    _Use_decl_annotations_
    void Context::Say(std::wstring text)
    {
        m_run->m_message = std::move(text);
    }

    _Use_decl_annotations_
    void Context::Fail(std::wstring reason)
    {
        throw Stopped{ RunState::Failed, std::move(reason) };
    }

    _Use_decl_annotations_
    void Context::Withdraw(std::wstring reason)
    {
        throw Stopped{ RunState::Canceled, std::move(reason), false };
    }

    // ------------------------------------------------------------------ CommandRun

    _Use_decl_annotations_
    CommandRun::CommandRun(Tag, CommandRegistry* registry, CommandInfo const* info, CommandBody body, RunOptions options) :
        m_registry(registry), m_info(info), m_body(std::move(body)), m_options(std::move(options)), m_context(this)
    {
    }

    CommandRun::~CommandRun()
    {
        // A run dropped before it finished (the app closing): don't leave an undo group open.
        if (m_undoOpen && m_registry && m_registry->Undo())
        {
            m_registry->Undo()->Cancel();
        }
    }

    bool CommandRun::CanAsk() const
    {
        return m_options.canAsk.value_or(m_options.source != Source::Script);
    }

    IPromptHost* CommandRun::Host() const
    {
        return m_options.host ? m_options.host : (m_registry ? m_registry->PromptHost() : nullptr);
    }

    _Use_decl_annotations_
    ParamInfo const* CommandRun::FindParam(std::wstring_view name) const
    {
        for (auto const& param : m_info->params)
        {
            if (SameName(param.name, name))
            {
                return &param;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    Value CommandRun::ArgOf(std::wstring_view name) const
    {
        if (auto v = FindField(m_asked, name))
        {
            return *v;
        }

        if (auto v = FindField(m_given, name))
        {
            return *v;
        }

        auto param = FindParam(name);
        return param ? param->defaultValue : Value{};
    }

    Record CommandRun::Answers() const
    {
        Record out;

        for (auto const& param : m_info->params)
        {
            if (auto v = FindField(m_asked, param.name))
            {
                out.emplace_back(param.name, *v);
            }
            else if (auto g = FindField(m_given, param.name))
            {
                out.emplace_back(param.name, *g);
            }
        }

        return out;
    }

    _Use_decl_annotations_
    void CommandRun::Begin(std::wstring const& whyNot)
    {
        auto keep = shared_from_this();

        if (!whyNot.empty())
        {
            Finish(RunState::Failed, whyNot);
            return;
        }

        // Check every named argument first, so a typo fails before anything changes.
        for (auto const& [name, value] : m_options.args)
        {
            auto param = FindParam(name);

            if (!param)
            {
                Finish(RunState::Failed, text::Format(L"DoesntTake", { m_info->name, name }));
                return;
            }

            std::wstring why;
            auto checked = Coerce(*param, value, why);

            if (checked.IsNothing())
            {
                Finish(RunState::Failed, why);
                return;
            }

            SetField(m_given, param->name, std::move(checked));
        }

        // Plain answers fill the parameters that aren't optional, options, or named, in order; one
        // more than those would be dropped without a word ("SetNodeValue 2 Text Hello" set nothing).
        std::vector<ParamInfo const*> takers;
        ParamInfo const* byName = nullptr;

        for (auto const& param : m_info->params)
        {
            if (FindField(m_given, param.name))
            {
                continue;
            }

            if (param.optional || param.asOption)
            {
                byName = byName ? byName : &param;
            }
            else
            {
                takers.push_back(&param);
            }
        }

        if (m_options.answers.size() > takers.size())
        {
            Finish(RunState::Failed, TooManyAnswers(*m_info, takers.size(), { m_options.answers.begin() + static_cast<ptrdiff_t>(takers.size()), m_options.answers.end() }, byName));
            return;
        }

        if (m_info->changesProject && m_registry && m_registry->Undo())
        {
            m_registry->Undo()->Begin(m_info->name);
            m_undoOpen = true;
        }

        StartBody();
    }

    _Use_decl_annotations_
    void CommandRun::BeginSimple(std::function<void()> const& run, std::wstring const& whyNot)
    {
        auto keep = shared_from_this();

        if (!whyNot.empty())
        {
            Finish(RunState::Failed, whyNot);
            return;
        }

        if (!m_options.args.empty() || !m_options.answers.empty())
        {
            Finish(RunState::Failed, text::Format(L"TakesNothing", { m_info->name }));
            return;
        }

        if (m_info->changesProject && m_registry && m_registry->Undo())
        {
            m_registry->Undo()->Begin(m_info->name);
            m_undoOpen = true;
        }

        try
        {
            run();
        }
        catch (Stopped const& stopped)
        {
            m_recorded = stopped.recorded;
            Finish(stopped.state, stopped.reason);
            return;
        }
        catch (std::exception const& e)
        {
            std::wstring what{ winrt::to_hstring(e.what()) };
            Finish(RunState::Failed, text::Format(L"FailedWith", { m_info->name, what }));
            return;
        }
        catch (winrt::hresult_error const& e)
        {
            winrt::hstring message = e.message();
            Finish(RunState::Failed, text::Format(L"FailedWith", { m_info->name, message }));
            return;
        }
        catch (...)
        {
            LogCaughtError();
            Finish(RunState::Failed, text::Format(L"Failed", { m_info->name }));
            return;
        }

        Finish(RunState::Done, m_message);
    }

    void CommandRun::StartBody()
    {
        m_state = RunState::Running;
        m_nextPlain = 0;

        try
        {
            m_task = m_body(m_context);
        }
        catch (...)
        {
            LogCaughtError();
            Finish(RunState::Failed, text::Format(L"CouldntStart", { m_info->name }));
            return;
        }

        if (!m_task.Handle())
        {
            Finish(RunState::Failed, text::Format(L"CouldntStart", { m_info->name }));
            return;
        }

        m_task.Handle().promise().run = this;
        ResumeBody();
    }

    void CommandRun::ResumeBody()
    {
        auto keep = shared_from_this();
        auto handle = m_task.Handle();
        handle.resume();
    }

    void CommandRun::BodyFinished()
    {
        auto& promise = m_task.Handle().promise();

        if (promise.error)
        {
            try
            {
                std::rethrow_exception(promise.error);
            }
            catch (Stopped const& stopped)
            {
                m_recorded = stopped.recorded;
                Finish(stopped.state, stopped.reason);
            }
            catch (std::exception const& e)
            {
                std::wstring what{ winrt::to_hstring(e.what()) };
                Finish(RunState::Failed, text::Format(L"FailedWith", { m_info->name, what }));
            }
            catch (winrt::hresult_error const& e)
            {
                winrt::hstring message = e.message();
                Finish(RunState::Failed, text::Format(L"FailedWith", { m_info->name, message }));
            }
            catch (...)
            {
                LogCaughtError();
                Finish(RunState::Failed, text::Format(L"Failed", { m_info->name }));
            }

            return;
        }

        m_result = std::move(promise.result);
        Finish(RunState::Done, m_message);
    }

    _Use_decl_annotations_
    void CommandRun::Finish(RunState state, std::wstring message)
    {
        if (Finished())
        {
            return;
        }

        auto keep = shared_from_this();
        m_state = state;
        m_message = std::move(message);
        m_waiting = {};

        if (m_undoOpen)
        {
            m_undoOpen = false;

            if (auto undo = m_registry ? m_registry->Undo() : nullptr)
            {
                state == RunState::Done ? undo->End() : undo->Cancel();
            }
        }

        if (auto host = Host())
        {
            host->Finished(*this);
        }

        if (m_registry)
        {
            m_registry->RunFinished(*this);
        }

        auto callbacks = std::move(m_onFinished);

        for (auto& callback : callbacks)
        {
            callback(*this);
        }
    }

    _Use_decl_annotations_
    void CommandRun::OnFinished(std::function<void(CommandRun&)> callback)
    {
        if (Finished())
        {
            callback(*this);
            return;
        }

        m_onFinished.push_back(std::move(callback));
    }

    _Use_decl_annotations_
    bool CommandRun::TakeGiven(std::wstring const& name, Value& answer)
    {
        auto param = FindParam(name);

        if (!param)
        {
            throw Stopped{ RunState::Failed, text::Format(L"AskedForUnlisted", { m_info->name, name }) };
        }

        if (m_cancel)
        {
            throw Stopped{ RunState::Canceled, text::Get(L"Canceled") };
        }

        if (auto v = FindField(m_asked, param->name))
        {
            answer = *v;
            return true;
        }

        if (auto v = FindField(m_given, param->name))
        {
            answer = *v;
            return true;
        }

        if (!param->optional && !param->asOption && m_nextPlain < m_options.answers.size())
        {
            std::wstring why;
            auto checked = Coerce(*param, m_options.answers[m_nextPlain++], why);

            if (checked.IsNothing())
            {
                throw Stopped{ RunState::Failed, why };
            }

            SetField(m_given, param->name, checked);
            answer = std::move(checked);
            return true;
        }

        if (param->optional || param->asOption || !CanAsk() || !Host())
        {
            if (!param->defaultValue.IsNothing())
            {
                answer = param->defaultValue;
                return true;
            }

            if (param->optional || param->asOption)
            {
                answer = {};
                return true;
            }

            throw Stopped{ RunState::Failed, text::Format(GetSource() == Source::Script ? L"NotGivenInScript" : L"NotGivenNoOneToAsk", { m_info->name, param->name }) };
        }

        return false;
    }

    _Use_decl_annotations_
    void CommandRun::StartAsking(std::wstring const& name, std::coroutine_handle<> handle)
    {
        m_waiting = handle;
        m_state = RunState::Waiting;
        m_pendingAnswer.reset();
        m_prompt = {};
        m_prompt.param = FindParam(name);
        ShowPrompt();
    }

    void CommandRun::ShowPrompt()
    {
        auto const& param = *m_prompt.param;
        m_prompt.text = param.prompt.empty() ? param.name : param.prompt;
        m_prompt.defaultText = param.describeDefault ? param.describeDefault() : (param.defaultValue.IsNothing() ? std::wstring{} : (param.defaultValue.GetKind() == Value::Kind::Text ? param.defaultValue.AsText() : param.defaultValue.Describe()));
        m_prompt.options.clear();

        if (param.kind == ParamKind::Choice || param.kind == ParamKind::Ref)
        {
            for (auto const& choice : param.choices)
            {
                m_prompt.options.push_back({ choice, ChoiceName(param, choice), {}, true });
            }
        }

        for (auto const& other : m_info->params)
        {
            if (other.asOption)
            {
                m_prompt.options.push_back({ other.name, other.name, ArgOf(other.name), false });
            }
        }

        if (auto host = Host())
        {
            host->Asking(*this);
        }
    }

    Value CommandRun::TakeAnswer()
    {
        m_state = RunState::Running;
        m_waiting = {};

        if (m_cancel || !m_pendingAnswer)
        {
            throw Stopped{ RunState::Canceled, text::Get(L"Canceled") };
        }

        auto answer = std::move(*m_pendingAnswer);
        m_pendingAnswer.reset();
        return answer;
    }

    _Use_decl_annotations_
    bool CommandRun::Answer(Value answer, std::wstring* why)
    {
        std::wstring reason;

        if (m_state != RunState::Waiting)
        {
            if (why) *why = text::Format(L"NotAsking", { m_info->name });
            return false;
        }

        auto const& param = *m_prompt.param;
        auto checked = Coerce(param, answer, reason);

        if (checked.IsNothing())
        {
            if (why) *why = reason;
            return false;
        }

        SetField(m_asked, param.name, checked);
        std::erase_if(m_askedOrder, [&](auto const& n) { return SameName(n, param.name); });
        m_askedOrder.push_back(param.name);
        m_pendingAnswer = std::move(checked);
        auto handle = m_waiting;
        auto keep = shared_from_this();
        handle.resume();
        return true;
    }

    _Use_decl_annotations_
    bool CommandRun::AnswerDefault(std::wstring* why)
    {
        if (m_state != RunState::Waiting)
        {
            if (why) *why = text::Format(L"NotAsking", { m_info->name });
            return false;
        }

        if (m_prompt.param->defaultValue.IsNothing())
        {
            if (why) *why = text::Format(L"NoDefault", { m_prompt.param->name });
            return false;
        }

        return Answer(m_prompt.param->defaultValue, why);
    }

    _Use_decl_annotations_
    bool CommandRun::SetOption(std::wstring_view name, Value value, std::wstring* why)
    {
        if (m_state != RunState::Waiting)
        {
            if (why) *why = text::Format(L"NotAsking", { m_info->name });
            return false;
        }

        // A choice word answers the prompt, in English (with or without _), in the app's language, or
        // by the name the English app shows for it.
        if (m_prompt.param->kind == ParamKind::Choice || m_prompt.param->kind == ParamKind::Ref)
        {
            auto choice = MatchChoice(*m_prompt.param, name);

            if (choice && (IsWholeChoiceName(*m_prompt.param, *choice, name) || (!name.empty() && name.front() == L'_')))
            {
                return Answer(Value(*choice), why);
            }
        }

        auto param = FindParam(name);

        if (!param || !param->asOption)
        {
            if (why) *why = text::Format(L"NotAnOption", { name });
            return false;
        }

        // A yes/no option with no value given flips, as clicking it does.
        if (value.IsNothing() && param->kind == ParamKind::Bool)
        {
            value = Value(!ArgOf(param->name).AsBool());
        }

        std::wstring reason;
        auto checked = Coerce(*param, value, reason);

        if (checked.IsNothing())
        {
            if (why) *why = reason;
            return false;
        }

        SetField(m_asked, param->name, std::move(checked));
        ShowPrompt();
        return true;
    }

    bool CommandRun::CanGoBack() const
    {
        return m_state == RunState::Waiting && !m_askedOrder.empty();
    }

    bool CommandRun::Back()
    {
        if (!CanGoBack())
        {
            return false;
        }

        // Start the command again with every answer but the last, so it asks that one again.
        // Whatever it did meanwhile is thrown away with its undo group.
        auto keep = shared_from_this();
        RemoveField(m_asked, m_askedOrder.back());
        m_askedOrder.pop_back();
        m_waiting = {};
        m_task = {};

        if (m_undoOpen)
        {
            auto undo = m_registry->Undo();
            undo->Cancel();
            undo->Begin(m_info->name);
        }

        StartBody();
        return true;
    }

    void CommandRun::Cancel()
    {
        if (Finished())
        {
            return;
        }

        m_cancel = true;

        if (m_state == RunState::Waiting)
        {
            auto handle = m_waiting;
            auto keep = shared_from_this();
            handle.resume();
        }
    }
}
