// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Pure: no precompiled header, so the unit tests compile this file exactly as it ships.

#include "GlassMcpTools.h"

#include "GlassCommands.h"

#include <coroutine>
#include <stdexcept>
#include <utility>

namespace midiglass::assist
{
    namespace
    {
        // Waits for a command started in an editor. The commands MCP may run all finish at once
        // today, but one that asked or waited would still be waited for here.
        struct EditorRunFinished
        {
            std::shared_ptr<commandkit::CommandRun> Run;

            bool await_ready() const noexcept { return Run->Finished(); }

            void await_suspend(_In_ std::coroutine_handle<> continuation)
            {
                // Holds the run while its own callback resumes this command.
                Run->OnFinished([run = Run, continuation](commandkit::CommandRun&) { continuation.resume(); });
            }

            void await_resume() const noexcept {}
        };

        commandkit::ParamInfo LayoutIdParameter(_In_ TextLookup const& text)
        {
            commandkit::ParamInfo parameter{};
            parameter.name = LayoutIdParam;
            parameter.prompt = text(L"McpLayoutIdPrompt");
            parameter.kind = commandkit::ParamKind::Text;
            return parameter;
        }

        commandkit::Record ListingRecord(_In_ LayoutListing const& layout)
        {
            return commandkit::Record{
                { L"layoutId", layout.Id },
                { L"name", layout.Name },
                { L"open", layout.Open },
                { L"running", layout.Running } };
        }

        // Taken by value, so nothing the coroutine uses lives in the registry's copy of the body.
        commandkit::Task RunInEditor(_Inout_ commandkit::Context& context, McpApp app, std::wstring id)
        {
            auto const layoutId = (co_await context.Ask(LayoutIdParam)).AsText();
            auto const editor = app.Find ? app.Find(layoutId) : std::nullopt;

            if (!editor.has_value() || editor->Commands == nullptr)
            {
                context.Fail(app.Text(L"McpLayoutNotOpen"));
            }

            // Reading the layout never gets in the way of what the customer is doing.
            if (id != InspectCommandId)
            {
                auto const now = editor->Activity ? editor->Activity() : WindowActivity{ .Typing = true, .DialogOpen = true };

                if (now.DialogOpen)
                {
                    context.Fail(app.Text(L"McpDialogOpen"));
                }

                if (now.Typing)
                {
                    context.Fail(app.Text(L"McpTypingHasFocus"));
                }
            }

            commandkit::RunOptions options{};
            options.source = commandkit::Source::Api;
            options.canAsk = false;
            options.noDialog = true;

            auto const keep = editor->Keep;
            auto run = editor->Commands->Start(id, std::move(options));

            if (run == nullptr)
            {
                context.Fail(app.Text(L"McpCommandNotSupported"));
            }

            co_await EditorRunFinished{ run };

            switch (run->State())
            {
            case commandkit::RunState::Done:
                if (!run->Message().empty())
                {
                    context.Say(run->Message());
                }

                co_return run->Result();

            case commandkit::RunState::Canceled:
                context.Withdraw(run->Message());

            default:
                context.Fail(run->Message().empty() ? app.Text(L"CommandRequestNever") : run->Message());
            }
        }

        commandkit::Task ListLayouts(McpApp app)
        {
            commandkit::List layouts{};

            for (auto const& layout : app.List())
            {
                layouts.push_back(ListingRecord(layout));
            }

            co_return layouts;
        }

        commandkit::Task OpenLayout(_Inout_ commandkit::Context& context, McpApp app)
        {
            auto const layoutId = (co_await context.Ask(LayoutIdParam)).AsText();

            if (layoutId.empty() || !app.Open(layoutId))
            {
                context.Fail(app.Text(L"McpLayoutNotFound"));
            }

            co_return commandkit::Record{ { L"layoutId", layoutId } };
        }

        commandkit::Task CreateLayout(_Inout_ commandkit::Context& context, McpApp app)
        {
            auto const name = context.Given(LayoutNameParam) ? context.Arg(LayoutNameParam).AsText() : std::wstring{};

            if (name.size() > MaximumMcpLayoutName)
            {
                context.Fail(app.Text(L"McpLayoutNameTooLong"));
            }

            auto const layout = app.Create(name);

            if (!layout.has_value())
            {
                context.Fail(app.Text(L"McpLayoutNotCreated"));
            }

            co_return ListingRecord(*layout);
        }
    }

    _Use_decl_annotations_
    std::vector<std::wstring> RegisterMcpTools(commandkit::CommandRegistry& registry, McpApp app)
    {
        if (!app.List || !app.Open || !app.Create || !app.Find || !app.Permitted || !app.Text)
        {
            throw std::invalid_argument("The MCP tools need every app callback.");
        }

        std::vector<std::wstring> failed{};
        auto const text = app.Text;

        {
            commandkit::CommandInfo info{};
            info.id = ListLayoutsCommandId;
            info.name = text(L"CommandNameListLayouts");
            info.group = text(L"CommandGroupLayout");
            info.description = text(L"CommandDescriptionListLayouts");
            info.lineName = L"ListLayouts";
            info.recordable = false;

            if (!registry.Register(std::move(info), [app](commandkit::Context&) { return ListLayouts(app); }))
            {
                failed.push_back(ListLayoutsCommandId);
            }
        }

        {
            commandkit::CommandInfo info{};
            info.id = OpenLayoutCommandId;
            info.name = text(L"CommandNameOpenLayout");
            info.group = text(L"CommandGroupLayout");
            info.description = text(L"CommandDescriptionOpenLayout");
            info.lineName = L"OpenLayout";
            info.params.push_back(LayoutIdParameter(text));
            info.recordable = false;

            if (!registry.Register(std::move(info), [app](commandkit::Context& context) { return OpenLayout(context, app); }))
            {
                failed.push_back(OpenLayoutCommandId);
            }
        }

        {
            commandkit::ParamInfo name{};
            name.name = LayoutNameParam;
            name.prompt = text(L"McpLayoutNamePrompt");
            name.kind = commandkit::ParamKind::Text;
            name.optional = true;

            commandkit::CommandInfo info{};
            info.id = CreateLayoutCommandId;
            info.name = text(L"CommandNameCreateLayout");
            info.group = text(L"CommandGroupLayout");
            info.description = text(L"CommandDescriptionCreateLayout");
            info.lineName = L"CreateLayout";
            info.params.push_back(std::move(name));
            info.recordable = false;

            if (!registry.Register(std::move(info), [app](commandkit::Context& context) { return CreateLayout(context, app); }))
            {
                failed.push_back(CreateLayoutCommandId);
            }
        }

        for (auto const command : PermissionCommands())
        {
            std::wstring const id{ command };
            commandkit::CommandInfo info{};
            info.id = id;

            if (id == InspectCommandId)
            {
                info.name = text(L"CommandNameInspectLayout");
                info.group = text(L"CommandGroupLayout");
                info.description = text(L"CommandDescriptionInspectLayout");
                info.lineName = L"InspectLayout";
            }
            else if (auto const* spec = commands::FindCommandSpec(id))
            {
                info.name = text(spec->NameKey);
                info.group = text(spec->GroupKey);
                info.description = text(spec->DescriptionKey);
                info.lineName = spec->LineName;
            }
            else
            {
                failed.push_back(id);
                continue;
            }

            info.params.push_back(LayoutIdParameter(text));
            info.changesProject = AccessOf(id) == CommandAccess::Edit;
            info.recordable = false;

            if (!registry.Register(std::move(info), [app, id](commandkit::Context& context) { return RunInEditor(context, app, id); }))
            {
                failed.push_back(id);
            }
        }

        return failed;
    }

    _Use_decl_annotations_
    commandkit::RequestPolicy MakeMcpAppPolicy(Permission permitted, TextLookup text)
    {
        if (!permitted || !text)
        {
            throw std::invalid_argument("The MCP app policy needs the customer's permissions and a way to read its text.");
        }

        commandkit::RequestPolicy policy;
        policy.checkTarget = [text](std::wstring const& named)
            {
                return named == McpAppTarget ? std::wstring{} : text(L"CommandRequestTarget");
            };

        policy.allow = [permitted = std::move(permitted), text](commandkit::CommandInfo const& info)
            {
                if (info.hasDialog)
                {
                    return text(L"CommandRequestNever");
                }

                if (info.id == ListLayoutsCommandId || info.id == OpenLayoutCommandId || info.id == CreateLayoutCommandId)
                {
                    return std::wstring{};
                }

                if (AccessOf(info.id) == CommandAccess::Never)
                {
                    return text(L"McpCommandNotSupported");
                }

                if (!permitted(info.id))
                {
                    return text(L"McpCommandNotPermitted");
                }

                return std::wstring{};
            };

        return policy;
    }
}
