// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PatchbayMcpTools.h"

#include "PatchbayCommands.h"

#include <coroutine>
#include <stdexcept>
#include <utility>

namespace midipatchbay::automation
{
    namespace
    {
        // Waits for a command started in a patch window. The commands MCP may run all finish at
        // once today, but one that asked or waited would still be waited for here.
        struct WindowRunFinished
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

        commandkit::ParamInfo PatchIdParameter(_In_ TextLookup const& text)
        {
            commandkit::ParamInfo parameter{};
            parameter.name = PatchIdParam;
            parameter.prompt = text(L"McpPatchIdPrompt");
            parameter.kind = commandkit::ParamKind::Text;
            return parameter;
        }

        // Taken by value, so nothing the coroutine uses lives in the registry's copy of the body.
        commandkit::Task RunInPatchWindow(_Inout_ commandkit::Context& context, McpApp app, std::wstring id)
        {
            auto const patchId = (co_await context.Ask(PatchIdParam)).AsText();
            auto const window = app.Find ? app.Find(patchId) : std::nullopt;

            if (!window.has_value() || window->Commands == nullptr)
            {
                context.Fail(app.Text(L"McpPatchNotOpen"));
            }

            // Reading the patch never gets in the way of what the customer is doing.
            if (id != InspectCommandId)
            {
                auto const now = window->Activity ? window->Activity() : WindowActivity{ .Typing = true, .DialogOpen = true };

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

            auto const keep = window->Keep;
            auto run = window->Commands->Start(id, std::move(options));

            if (run == nullptr)
            {
                context.Fail(app.Text(L"McpCommandNotSupported"));
            }

            co_await WindowRunFinished{ run };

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

        commandkit::Task ListPatches(McpApp app)
        {
            commandkit::List patches{};

            for (auto const& patch : app.List())
            {
                patches.push_back(commandkit::Record{
                    { L"patchId", patch.Id },
                    { L"name", patch.Name },
                    { L"open", patch.Open },
                    { L"routing", patch.Routing } });
            }

            co_return patches;
        }

        commandkit::Task OpenPatch(_Inout_ commandkit::Context& context, McpApp app)
        {
            auto const patchId = (co_await context.Ask(PatchIdParam)).AsText();

            if (patchId.empty() || !app.Open(patchId))
            {
                context.Fail(app.Text(L"McpPatchNotFound"));
            }

            co_return commandkit::Record{ { L"patchId", patchId } };
        }

        commandkit::Task CreatePatch(_Inout_ commandkit::Context& context, McpApp app)
        {
            auto const name = context.Given(PatchNameParam) ? context.Arg(PatchNameParam).AsText() : std::wstring{};

            if (name.size() > MaximumMcpPatchName)
            {
                context.Fail(app.Text(L"McpPatchNameTooLong"));
            }

            auto const patch = app.Create(name);

            if (!patch.has_value())
            {
                context.Fail(app.Text(L"McpPatchNotCreated"));
            }

            co_return commandkit::Record{
                { L"patchId", patch->Id },
                { L"name", patch->Name },
                { L"open", patch->Open },
                { L"routing", patch->Routing } };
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
            info.id = ListPatchesCommandId;
            info.name = text(L"CommandNameListPatches");
            info.group = text(L"CommandGroupPatch");
            info.description = text(L"CommandDescriptionListPatches");
            info.lineName = L"ListPatches";
            info.recordable = false;

            if (!registry.Register(std::move(info), [app](commandkit::Context&) { return ListPatches(app); }))
            {
                failed.push_back(ListPatchesCommandId);
            }
        }

        {
            commandkit::CommandInfo info{};
            info.id = OpenPatchCommandId;
            info.name = text(L"CommandNameOpenPatch");
            info.group = text(L"CommandGroupPatch");
            info.description = text(L"CommandDescriptionOpenPatch");
            info.lineName = L"OpenPatch";
            info.params.push_back(PatchIdParameter(text));
            info.recordable = false;

            if (!registry.Register(std::move(info), [app](commandkit::Context& context) { return OpenPatch(context, app); }))
            {
                failed.push_back(OpenPatchCommandId);
            }
        }

        {
            commandkit::ParamInfo name{};
            name.name = PatchNameParam;
            name.prompt = text(L"McpPatchNamePrompt");
            name.kind = commandkit::ParamKind::Text;
            name.optional = true;

            commandkit::CommandInfo info{};
            info.id = CreatePatchCommandId;
            info.name = text(L"CommandNameCreatePatch");
            info.group = text(L"CommandGroupPatch");
            info.description = text(L"CommandDescriptionCreatePatch");
            info.lineName = L"CreatePatch";
            info.params.push_back(std::move(name));
            info.recordable = false;

            if (!registry.Register(std::move(info), [app](commandkit::Context& context) { return CreatePatch(context, app); }))
            {
                failed.push_back(CreatePatchCommandId);
            }
        }

        for (auto const command : PermissionCommands())
        {
            std::wstring const id{ command };
            commandkit::CommandInfo info{};
            info.id = id;

            if (id == InspectCommandId)
            {
                info.name = text(L"CommandNameInspectPatch");
                info.group = text(L"CommandGroupPatch");
                info.description = text(L"CommandDescriptionInspectPatch");
                info.lineName = L"InspectPatch";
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

            info.params.push_back(PatchIdParameter(text));
            info.changesProject = AccessOf(id) == CommandAccess::Edit;
            info.recordable = false;

            if (!registry.Register(std::move(info), [app, id](commandkit::Context& context) { return RunInPatchWindow(context, app, id); }))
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

                if (info.id == ListPatchesCommandId || info.id == OpenPatchCommandId || info.id == CreatePatchCommandId)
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
