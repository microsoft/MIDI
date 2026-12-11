// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Requests: reading them, the catalog, and running their steps. See CommandRequests.h.

#include "pch.h"

#include "CommandRequests.h"
#include "CommandKitText.h"
#include "CommandRegistry.h"

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

namespace commandkit
{
    namespace
    {
        // 2^53: whole numbers up to this size are exact in a JSON number.
        constexpr double LargestExactWhole = 9007199254740992.0;

        RequestError MakeError(_In_ RequestErrorCode code, _In_ std::wstring message, _In_ std::optional<size_t> step = std::nullopt)
        {
            return RequestError{ code, std::move(message), step };
        }

        std::wstring Count(_In_ size_t count)
        {
            return std::to_wstring(count);
        }

        std::wstring Quote(_In_ std::wstring_view text)
        {
            return std::wstring(JsonValue::CreateStringValue(winrt::hstring(text)).Stringify());
        }

        std::wstring NumberJson(_In_ double number)
        {
            return std::isfinite(number) ? std::wstring(JsonValue::CreateNumberValue(number).Stringify()) : std::wstring(L"null");
        }

        // Adds "name": json to the inside of a JSON object.
        void AddField(_Inout_ std::wstring& object, _In_ std::wstring_view name, _In_ std::wstring const& json)
        {
            object += object.empty() ? L"" : L", ";
            object += Quote(name);
            object += L": ";
            object += json;
        }

        std::wstring_view StateName(_In_ RunState state) noexcept
        {
            switch (state)
            {
            case RunState::Running: return L"running";
            case RunState::Waiting: return L"waiting";
            case RunState::Done: return L"done";
            case RunState::Canceled: return L"canceled";
            case RunState::Failed: return L"failed";
            }
            return L"failed";
        }

        std::wstring_view StateName(_In_ RequestState state) noexcept
        {
            switch (state)
            {
            case RequestState::Running: return L"running";
            case RequestState::Done: return L"done";
            case RequestState::Failed: return L"failed";
            case RequestState::Canceled: return L"canceled";
            }
            return L"failed";
        }

        // Turns JSON argument values into Values, inside the limits.
        struct Reader
        {
            RequestLimits limits;
            size_t step = 0;
            size_t values = 0;
            RequestError error;

            bool Fail(_In_ RequestErrorCode code, _In_ std::wstring message)
            {
                error = MakeError(code, std::move(message), step);
                return false;
            }

            bool Fits(_In_ std::wstring_view text)
            {
                return text.size() <= limits.maximumText ||
                    Fail(RequestErrorCode::TooLarge, text::Format(L"RequestTextTooLong", { Count(limits.maximumText) }));
            }

            bool Read(_In_ IJsonValue const& json, _In_ std::wstring_view name, _In_ size_t depth, _Out_ Value& out)
            {
                out = {};

                if (++values > limits.maximumValues)
                {
                    return Fail(RequestErrorCode::TooLarge, text::Format(L"RequestTooManyValues", { Count(limits.maximumValues) }));
                }

                switch (json.ValueType())
                {
                case JsonValueType::Null:
                    return Fail(RequestErrorCode::BadArgument, text::Format(L"RequestNoValue", { name }));

                case JsonValueType::Boolean:
                    out = Value(json.GetBoolean());
                    return true;

                case JsonValueType::Number:
                {
                    auto const number = json.GetNumber();

                    if (std::isfinite(number) && number == std::trunc(number) && std::fabs(number) <= LargestExactWhole)
                    {
                        out = Value(static_cast<int64_t>(number));
                    }
                    else
                    {
                        out = Value(number);
                    }

                    return true;
                }

                case JsonValueType::String:
                {
                    std::wstring text{ json.GetString() };

                    if (!Fits(text))
                    {
                        return false;
                    }

                    out = Value(std::move(text));
                    return true;
                }

                case JsonValueType::Array:
                {
                    if (depth >= limits.maximumDepth)
                    {
                        return Fail(RequestErrorCode::TooLarge, text::Format(L"RequestTooDeep", { Count(limits.maximumDepth) }));
                    }

                    List list;

                    for (auto const& item : json.GetArray())
                    {
                        Value value;

                        if (!Read(item, name, depth + 1, value))
                        {
                            return false;
                        }

                        list.push_back(std::move(value));
                    }

                    out = Value(std::move(list));
                    return true;
                }

                case JsonValueType::Object:
                {
                    if (depth >= limits.maximumDepth)
                    {
                        return Fail(RequestErrorCode::TooLarge, text::Format(L"RequestTooDeep", { Count(limits.maximumDepth) }));
                    }

                    Record record;

                    for (auto const& pair : json.GetObject())
                    {
                        std::wstring key{ pair.Key() };
                        Value value;

                        if (!Fits(key) || !Read(pair.Value(), key, depth + 1, value))
                        {
                            return false;
                        }

                        record.emplace_back(std::move(key), std::move(value));
                    }

                    out = Value(std::move(record));
                    return true;
                }
                }

                return Fail(RequestErrorCode::BadArgument, text::Format(L"RequestNoValue", { name }));
            }
        };

        bool OnlyKnownFields(_In_ JsonObject const& object, _In_ std::initializer_list<std::wstring_view> known, _Out_ std::wstring& unknown)
        {
            unknown.clear();

            for (auto const& pair : object)
            {
                winrt::hstring const key = pair.Key();

                if (std::find(known.begin(), known.end(), std::wstring_view{ key }) == known.end())
                {
                    unknown = std::wstring{ std::wstring_view{ key } };
                    return false;
                }
            }

            return true;
        }

        // Why a request can't run this command, or nothing when it can.
        std::wstring Refusal(_In_ CommandInfo const& info, _In_ RequestPolicy const& policy)
        {
            if (info.hasDialog)
            {
                return text::Format(L"RequestHasDialog", { info.name });
            }

            if (!policy.allow)
            {
                return {};
            }

            try
            {
                return policy.allow(info);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return text::Format(L"RequestNotAllowed", { info.name });
            }
        }

        std::wstring ParamSchema(_In_ ParamInfo const& param)
        {
            std::wstring one;

            switch (param.kind)
            {
            case ParamKind::Bool:
                AddField(one, L"type", Quote(L"boolean"));
                break;

            case ParamKind::Int:
            case ParamKind::Number:
                AddField(one, L"type", Quote(param.kind == ParamKind::Int ? L"integer" : L"number"));

                if (param.min)
                {
                    AddField(one, L"minimum", NumberJson(*param.min));
                }

                if (param.max)
                {
                    AddField(one, L"maximum", NumberJson(*param.max));
                }
                break;

            case ParamKind::Choice:
            {
                std::wstring choices;

                for (auto const& choice : param.choices)
                {
                    choices += (choices.empty() ? L"" : L", ") + Quote(choice);
                }

                AddField(one, L"type", Quote(L"string"));
                AddField(one, L"enum", L"[" + choices + L"]");
                break;
            }

            case ParamKind::Text:
            case ParamKind::Ref:
            case ParamKind::Time:
            case ParamKind::File:
            case ParamKind::Folder:
                AddField(one, L"type", Quote(L"string"));
                break;

            case ParamKind::Any:
                break;
            }

            std::wstring schema;

            if (param.list)
            {
                AddField(schema, L"type", Quote(L"array"));
                AddField(schema, L"items", L"{" + one + L"}");
            }
            else
            {
                schema = std::move(one);
            }

            if (!param.prompt.empty())
            {
                AddField(schema, L"description", Quote(param.prompt));
            }

            if (!param.defaultValue.IsNothing())
            {
                AddField(schema, L"default", ValueToJson(param.defaultValue));
            }

            return L"{" + schema + L"}";
        }

        std::wstring CommandJson(_In_ CommandInfo const& info)
        {
            std::wstring properties;
            std::wstring required;

            for (auto const& param : info.params)
            {
                AddField(properties, param.name, ParamSchema(param));

                // Nothing asks, so a parameter with no default has to be given.
                if (!param.optional && !param.asOption && param.defaultValue.IsNothing())
                {
                    required += (required.empty() ? L"" : L", ") + Quote(param.name);
                }
            }

            std::wstring arguments;
            AddField(arguments, L"type", Quote(L"object"));
            AddField(arguments, L"properties", L"{" + properties + L"}");
            AddField(arguments, L"required", L"[" + required + L"]");
            AddField(arguments, L"additionalProperties", L"false");

            std::wstring command;
            AddField(command, L"id", Quote(info.id));
            AddField(command, L"lineName", Quote(info.lineName.empty() ? info.id : info.lineName));
            AddField(command, L"name", Quote(info.name));
            AddField(command, L"group", Quote(info.group));

            if (!info.description.empty())
            {
                AddField(command, L"description", Quote(info.description));
            }

            if (!info.scope.empty())
            {
                AddField(command, L"scope", Quote(info.scope));
            }

            AddField(command, L"changesProject", info.changesProject ? L"true" : L"false");
            AddField(command, L"arguments", L"{" + arguments + L"}");

            if (info.result)
            {
                AddField(command, L"result", ParamSchema(*info.result));
            }

            return L"{" + command + L"}";
        }
    }

    _Use_decl_annotations_
    std::wstring_view RequestErrorName(RequestErrorCode code) noexcept
    {
        switch (code)
        {
        case RequestErrorCode::None: return L"none";
        case RequestErrorCode::NotJson: return L"notJson";
        case RequestErrorCode::WrongFormat: return L"wrongFormat";
        case RequestErrorCode::BadRequest: return L"badRequest";
        case RequestErrorCode::TooLarge: return L"tooLarge";
        case RequestErrorCode::WrongTarget: return L"wrongTarget";
        case RequestErrorCode::UnknownCommand: return L"unknownCommand";
        case RequestErrorCode::NotAllowed: return L"notAllowed";
        case RequestErrorCode::BadArgument: return L"badArgument";
        case RequestErrorCode::Failed: return L"failed";
        case RequestErrorCode::Canceled: return L"canceled";
        }
        return L"failed";
    }

    _Use_decl_annotations_
    bool ParseRequest(std::wstring_view json, RequestLimits const& limits, Request& request, RequestError& error)
    {
        request = {};
        error = {};

        auto const fail = [&](RequestErrorCode code, std::wstring message, std::optional<size_t> step = std::nullopt)
        {
            request = {};
            error = MakeError(code, std::move(message), step);
            return false;
        };

        try
        {
            if (json.size() > limits.maximumLength)
            {
                return fail(RequestErrorCode::TooLarge, text::Format(L"RequestTooLong", { Count(limits.maximumLength) }));
            }

            JsonObject root{ nullptr };

            if (!JsonObject::TryParse(winrt::hstring(json), root))
            {
                return fail(RequestErrorCode::NotJson, text::Get(L"RequestNotJson"));
            }

            if (!root.HasKey(L"format") || root.GetNamedValue(L"format").ValueType() != JsonValueType::Number ||
                root.GetNamedNumber(L"format") != static_cast<double>(RequestFormat))
            {
                return fail(RequestErrorCode::WrongFormat, text::Format(L"RequestWrongFormat", { std::to_wstring(RequestFormat) }));
            }

            std::wstring unknown;

            if (!OnlyKnownFields(root, { L"format", L"target", L"steps" }, unknown))
            {
                return fail(RequestErrorCode::BadRequest, text::Format(L"RequestUnknownField", { unknown }));
            }

            if (root.HasKey(L"target"))
            {
                auto const target = root.GetNamedValue(L"target");

                if (target.ValueType() != JsonValueType::String)
                {
                    return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"));
                }

                request.target = std::wstring{ target.GetString() };

                if (request.target.size() > limits.maximumText)
                {
                    return fail(RequestErrorCode::TooLarge, text::Format(L"RequestTextTooLong", { Count(limits.maximumText) }));
                }
            }

            if (!root.HasKey(L"steps") || root.GetNamedValue(L"steps").ValueType() != JsonValueType::Array)
            {
                return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"));
            }

            auto const steps = root.GetNamedArray(L"steps");

            if (steps.Size() == 0)
            {
                return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"));
            }

            if (steps.Size() > limits.maximumSteps)
            {
                return fail(RequestErrorCode::TooLarge, text::Format(L"RequestTooManySteps", { Count(limits.maximumSteps) }));
            }

            for (uint32_t i = 0; i < steps.Size(); i++)
            {
                auto const item = steps.GetAt(i);

                if (item.ValueType() != JsonValueType::Object)
                {
                    return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"), i);
                }

                auto const step = item.GetObject();

                if (!OnlyKnownFields(step, { L"command", L"args" }, unknown))
                {
                    return fail(RequestErrorCode::BadRequest, text::Format(L"RequestUnknownField", { unknown }), i);
                }

                if (!step.HasKey(L"command") || step.GetNamedValue(L"command").ValueType() != JsonValueType::String)
                {
                    return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"), i);
                }

                RequestStep out;
                out.command = std::wstring{ step.GetNamedString(L"command") };

                if (out.command.empty())
                {
                    return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"), i);
                }

                if (out.command.size() > limits.maximumText)
                {
                    return fail(RequestErrorCode::TooLarge, text::Format(L"RequestTextTooLong", { Count(limits.maximumText) }), i);
                }

                if (step.HasKey(L"args"))
                {
                    auto const args = step.GetNamedValue(L"args");

                    if (args.ValueType() != JsonValueType::Object)
                    {
                        return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"), i);
                    }

                    auto const object = args.GetObject();

                    if (object.Size() > limits.maximumArguments)
                    {
                        return fail(RequestErrorCode::TooLarge, text::Format(L"RequestTooManyArguments", { Count(limits.maximumArguments) }), i);
                    }

                    Reader reader{ limits, i };

                    for (auto const& pair : object)
                    {
                        std::wstring name{ pair.Key() };
                        Value value;

                        if (name.empty())
                        {
                            return fail(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"), i);
                        }

                        if (!reader.Fits(name) || !reader.Read(pair.Value(), name, 0, value))
                        {
                            request = {};
                            error = std::move(reader.error);
                            return false;
                        }

                        // Names are compared without regard to case, so "On" and "on" are the same argument.
                        if (FindField(out.args, name))
                        {
                            return fail(RequestErrorCode::BadArgument, text::Format(L"RequestArgumentTwice", { name }), i);
                        }

                        out.args.emplace_back(std::move(name), std::move(value));
                    }
                }

                request.steps.push_back(std::move(out));
            }

            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return fail(RequestErrorCode::NotJson, text::Get(L"RequestNotJson"));
        }
    }

    _Use_decl_annotations_
    std::wstring CatalogToJson(CommandRegistry const& registry, RequestPolicy const& policy, std::wstring const& target)
    {
        std::wstring commands;

        for (auto const* info : registry.Commands())
        {
            if (Refusal(*info, policy).empty())
            {
                commands += (commands.empty() ? L"\n  " : L",\n  ") + CommandJson(*info);
            }
        }

        std::wstring json = L"{\"format\": " + std::to_wstring(RequestFormat);

        if (!target.empty())
        {
            json += L", \"target\": " + Quote(target);
        }

        json += L", \"commands\": [" + commands + (commands.empty() ? L"]}" : L"\n]}");
        return json;
    }

    _Use_decl_annotations_
    std::wstring ValueToJson(Value const& value)
    {
        switch (value.GetKind())
        {
        case Value::Kind::Nothing:
            return L"null";

        case Value::Kind::Bool:
            return value.AsBool() ? L"true" : L"false";

        case Value::Kind::Int:
            return std::to_wstring(value.AsInt());

        case Value::Kind::Number:
            return NumberJson(value.AsNumber());

        case Value::Kind::Text:
            return Quote(value.AsText());

        case Value::Kind::Ref:
        {
            std::wstring ref;
            AddField(ref, L"kind", Quote(value.AsRef().kind));
            AddField(ref, L"id", Quote(value.AsRef().id));
            return L"{\"$ref\": {" + ref + L"}}";
        }

        case Value::Kind::List:
        {
            std::wstring items;

            for (auto const& item : value.AsList())
            {
                items += (items.empty() ? L"" : L", ") + ValueToJson(item);
            }

            return L"[" + items + L"]";
        }

        case Value::Kind::Record:
        {
            std::wstring fields;

            for (auto const& [name, field] : value.AsRecord())
            {
                AddField(fields, name, ValueToJson(field));
            }

            return L"{" + fields + L"}";
        }
        }

        return L"null";
    }

    _Use_decl_annotations_
    RequestRun::RequestRun(Tag, CommandRegistry& registry, Source source, std::function<void(RequestRun&)> finished)
        : m_registry(&registry), m_source(source), m_finished(std::move(finished)), m_thread(std::this_thread::get_id())
    {
    }

    _Use_decl_annotations_
    std::shared_ptr<RequestRun> RequestRun::Start(CommandRegistry& registry, Request request, RequestPolicy const& policy, Source source, std::function<void(RequestRun&)> finished)
    {
        auto run = std::make_shared<RequestRun>(Tag{}, registry, source, std::move(finished));

        auto const refuse = [&run](RequestErrorCode code, std::wstring message, std::optional<size_t> step = std::nullopt)
        {
            run->m_ids.clear();
            run->m_args.clear();
            run->End(code == RequestErrorCode::Canceled ? RequestState::Canceled : RequestState::Failed, MakeError(code, std::move(message), step));
            return run;
        };

        try
        {
            if (request.steps.empty())
            {
                return refuse(RequestErrorCode::BadRequest, text::Get(L"RequestBadShape"));
            }

            if (policy.checkTarget)
            {
                std::wstring why;

                try
                {
                    why = policy.checkTarget(request.target);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                    why = text::Get(L"RequestWrongTarget");
                }

                if (!why.empty())
                {
                    return refuse(RequestErrorCode::WrongTarget, std::move(why));
                }
            }

            // Check every step before any of them runs, so a mistake in the last one changes nothing.
            for (size_t i = 0; i < request.steps.size(); i++)
            {
                auto& step = request.steps[i];
                auto const* info = registry.FindByName(step.command, true);

                if (!info)
                {
                    return refuse(RequestErrorCode::UnknownCommand, text::Format(L"NoSuchCommand", { step.command }), i);
                }

                if (auto why = Refusal(*info, policy); !why.empty())
                {
                    return refuse(RequestErrorCode::NotAllowed, std::move(why), i);
                }

                for (auto const& arg : step.args)
                {
                    auto const& name = arg.first;
                    auto const found = std::find_if(info->params.begin(), info->params.end(),
                        [&name](ParamInfo const& param) { return SameName(param.name, name); });

                    if (found == info->params.end())
                    {
                        return refuse(RequestErrorCode::BadArgument, text::Format(L"DoesntTake", { info->name, name }), i);
                    }

                    // The kind and range only: what an answer names in the app is checked when the step runs.
                    ParamInfo plain = *found;
                    plain.resolve = nullptr;
                    std::wstring why;

                    if (Coerce(plain, arg.second, why).IsNothing())
                    {
                        return refuse(RequestErrorCode::BadArgument, std::move(why), i);
                    }
                }

                run->m_ids.push_back(info->id);
                run->m_args.push_back(std::move(step.args));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return refuse(RequestErrorCode::Failed, text::Get(L"RequestCouldntRun"));
        }

        run->Advance();
        return run;
    }

    void RequestRun::Advance()
    {
        // A step that finishes inside Start comes back here through StepFinished; the loop below
        // starts the next one, so a long request doesn't nest a call for each step.
        if (m_advancing)
        {
            return;
        }

        auto keep = shared_from_this();
        m_advancing = true;

        try
        {
            while (m_state == RequestState::Running && !m_current)
            {
                if (m_next == m_ids.size())
                {
                    End(RequestState::Done, {});
                    break;
                }

                if (m_cancel)
                {
                    End(RequestState::Canceled, MakeError(RequestErrorCode::Canceled, text::Get(L"Canceled"), m_next));
                    break;
                }

                RunOptions options;
                options.source = m_source;
                options.args = m_args[m_next];
                options.noDialog = true;
                options.canAsk = false;

                std::shared_ptr<CommandRun> run;

                try
                {
                    run = m_registry->Start(m_ids[m_next], std::move(options));
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }

                if (!run)
                {
                    // Unregistered since the checks, or Start threw.
                    End(RequestState::Failed, MakeError(RequestErrorCode::UnknownCommand, text::Format(L"NoSuchCommand", { m_ids[m_next] }), m_next));
                    break;
                }

                m_current = run;

                // The run keeps the request alive until the step ends, so the request finishes even if
                // whoever started it lets go of it.
                run->OnFinished([keep](CommandRun& finished) { keep->StepFinished(finished); });
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            m_current = nullptr;
            End(RequestState::Failed, MakeError(RequestErrorCode::Failed, text::Get(L"RequestCouldntRun"), m_next));
        }

        m_advancing = false;
    }

    _Use_decl_annotations_
    void RequestRun::StepFinished(CommandRun& run)
    {
        try
        {
            if (Finished() || m_current.get() != &run)
            {
                return;
            }

            m_current = nullptr;
            auto const index = m_next++;
            m_steps.push_back(StepResult{ run.Info().id, run.State(), run.Message(), run.Result() });

            if (run.State() == RunState::Canceled)
            {
                End(RequestState::Canceled, MakeError(RequestErrorCode::Canceled, run.Message().empty() ? text::Get(L"Canceled") : run.Message(), index));
                return;
            }

            if (run.State() != RunState::Done)
            {
                End(RequestState::Failed, MakeError(RequestErrorCode::Failed, run.Message().empty() ? text::Format(L"Failed", { run.Info().name }) : run.Message(), index));
                return;
            }

            Advance();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            m_current = nullptr;
            End(RequestState::Failed, MakeError(RequestErrorCode::Failed, text::Get(L"RequestCouldntRun"), m_next));
        }
    }

    bool RequestRun::Cancel()
    {
        if (std::this_thread::get_id() != m_thread || Finished())
        {
            return false;
        }

        auto keep = shared_from_this();
        m_cancel = true;

        if (auto current = m_current)
        {
            // Stops a step that's asking now; a busy one finishes first and StepFinished carries on.
            current->Cancel();
        }
        else
        {
            Advance();
        }

        return true;
    }

    _Use_decl_annotations_
    void RequestRun::End(RequestState state, RequestError error)
    {
        if (Finished())
        {
            return;
        }

        m_state = state;
        m_error = std::move(error);

        auto finished = std::move(m_finished);
        m_finished = nullptr;

        if (finished)
        {
            try
            {
                finished(*this);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    std::wstring RequestRun::ToJson() const
    {
        std::wstring steps;

        for (auto const& step : m_steps)
        {
            std::wstring one;
            AddField(one, L"command", Quote(step.command));
            AddField(one, L"status", Quote(StateName(step.state)));
            AddField(one, L"message", Quote(step.message));
            AddField(one, L"result", ValueToJson(step.result));
            steps += (steps.empty() ? L"" : L", ") + (L"{" + one + L"}");
        }

        std::wstring json;
        AddField(json, L"format", std::to_wstring(RequestFormat));
        AddField(json, L"status", Quote(StateName(m_state)));
        AddField(json, L"steps", L"[" + steps + L"]");

        if (m_error.code != RequestErrorCode::None)
        {
            std::wstring error;
            AddField(error, L"code", Quote(RequestErrorName(m_error.code)));
            AddField(error, L"message", Quote(m_error.message));

            if (m_error.step)
            {
                AddField(error, L"step", Count(*m_error.step));
            }

            AddField(json, L"error", L"{" + error + L"}");
        }

        return L"{" + json + L"}";
    }
}
