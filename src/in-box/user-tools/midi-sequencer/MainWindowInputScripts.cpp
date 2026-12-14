// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "InputScriptShelf.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    namespace
    {
        namespace res = ::midisequencer::resources;

        std::filesystem::path KnownFolder(_In_ KNOWNFOLDERID const& id)
        {
            wil::unique_cotaskmem_string folder;
            THROW_IF_FAILED(::SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &folder));
            return folder.get();
        }

        std::filesystem::path Shelf()
        {
            return KnownFolder(FOLDERID_Documents) / L"MIDI Sequences" / L"Input scripts";
        }

        seq::MidiScriptApprovals Approvals()
        {
            return seq::MidiScriptApprovals{ KnownFolder(FOLDERID_LocalAppData) / L"Microsoft" / L"Windows MIDI Sequencer" / L"Script approvals.txt" };
        }

        struct Candidate
        {
            std::wstring Id;
            std::wstring File;
            std::wstring Device;
            std::string Seen;
            std::optional<seq::MidiScriptSource> Source;
            DWORD Error{};
            bool Allowed{};
        };
    }

    _Use_decl_annotations_
    void MainWindow::PrepareInputScripts(std::vector<std::wstring>& sources, std::map<std::wstring, uint16_t>& listensTo)
    {
        std::set<std::wstring> retained;
        auto const& settings = seq::AppSettings::Current();
        for (auto const& device : m_directory->Snapshot())
        {
            auto const& id = device.Live.EndpointDeviceId;
            if (id.empty() || !device.Live.SourceGroupCount()) { continue; }
            auto file = settings.InputScriptFile(id);
            if (file.empty()) { continue; }
            retained.insert(id);
            if (!listensTo.contains(id)) { sources.push_back(id); }
            listensTo[id] = 0xFFFF;
            auto& local = m_inputScriptFiles[id];
            if (local.File != file)
            {
                RemoveMidiScript(seq::ScriptPlacement::Input, id);
                local = { std::move(file), device.Live.Name, {}, ERROR_SUCCESS };
                EnsureMidiScript(seq::ScriptPlacement::Input, id);
            }
        }
        std::erase_if(m_inputScriptFiles, [&](auto const& entry)
        {
            if (retained.contains(entry.first)) { return false; }
            RemoveMidiScript(seq::ScriptPlacement::Input, entry.first);
            return true;
        });
        if (!m_inputScriptFiles.empty()) { CheckInputScriptsAsync(); }
    }

    winrt::fire_and_forget MainWindow::CheckInputScriptsAsync()
    {
        auto strong = get_strong();
        if (m_checkingInputScripts || m_choosingInputScript || m_closing) { co_return; }
        m_checkingInputScripts = true;
        auto done = wil::scope_exit([&] { m_checkingInputScripts = false; });
        try
        {
            auto const document = m_document.Id();
            std::vector<Candidate> files;
            for (auto const& [id, local] : m_inputScriptFiles)
            {
                files.push_back({ id, local.File, local.Device, local.SeenHash, {}, 0, false });
            }
            winrt::apartment_context ui;
            co_await winrt::resume_background();
            std::exception_ptr failure;
            try
            {
                auto shelf = Shelf();
                auto approvals = Approvals();
                for (auto& f : files)
                {
                    try
                    {
                        f.Source = seq::ReadInputScript(shelf, f.File);
                        if (f.Source->Hash() != f.Seen) { f.Allowed = approvals.Allows(*f.Source); }
                    }
                    catch (std::system_error const& ex) { f.Error = static_cast<DWORD>(ex.code().value()); }
                    catch (std::invalid_argument const&) { f.Error = ERROR_INVALID_NAME; }
                }
            }
            catch (...) { failure = std::current_exception(); }
            co_await ui;
            if (m_closing || document != m_document.Id()) { co_return; }
            if (failure) { std::rethrow_exception(failure); }

            auto current = [&](Candidate const& f)
            {
                auto it = m_inputScriptFiles.find(f.Id);
                return !m_closing && document == m_document.Id() && it != m_inputScriptFiles.end() &&
                    it->second.File == f.File && seq::AppSettings::Current().InputScriptFile(f.Id) == f.File;
            };
            auto start = [&](Candidate const& f)
            {
                auto script = EnsureMidiScript(seq::ScriptPlacement::Input, f.Id);
                auto result = script->Start(*f.Source, Approvals());
                if (result != seq::ScriptStart::AwaitingApproval) { m_inputScriptFiles.at(f.Id).SeenHash = f.Source->Hash(); }
                if (result == seq::ScriptStart::LoadFailed)
                {
                    ShowMessage(res::FormatString(L"InputScriptFailed", f.Device, script->LastError()));
                }
            };
            controls::StackPanel review{ nullptr };
            std::vector<size_t> waiting;
            for (size_t i = 0; i < files.size(); ++i)
            {
                auto const& f = files[i];
                if (!current(f)) { continue; }
                auto& local = m_inputScriptFiles.at(f.Id);
                if (f.Error)
                {
                    if (local.ReadError != f.Error)
                    {
                        ShowMessage(res::FormatString(L"InputScriptReadError", f.File, f.Device, f.Error));
                        local.ReadError = f.Error;
                    }
                    if (f.Error == ERROR_FILE_NOT_FOUND || f.Error == ERROR_PATH_NOT_FOUND)
                    {
                        RemoveMidiScript(seq::ScriptPlacement::Input, f.Id);
                        local.SeenHash.clear();
                    }
                    continue;
                }
                local.ReadError = 0;
                if (f.Seen == f.Source->Hash()) { continue; }
                EnsureMidiScript(seq::ScriptPlacement::Input, f.Id);
                if (f.Allowed) { start(f); continue; }
                if (review == nullptr) { review = controls::StackPanel{}; review.Spacing(8); }
                controls::TextBlock heading;
                heading.Text(res::FormatString(L"InputScriptReviewFile", f.File, f.Device));
                review.Children().Append(heading);
                if (f.Source->HasHiddenCharacters())
                {
                    controls::TextBlock warning;
                    warning.Text(res::GetString(L"MidiScriptHidden"));
                    review.Children().Append(warning);
                }
                controls::TextBlock code;
                code.Text(winrt::hstring{ f.Source->ReviewText() });
                code.IsTextSelectionEnabled(true);
                code.TextWrapping(xaml::TextWrapping::Wrap);
                review.Children().Append(code);
                waiting.push_back(i);
            }
            if (waiting.empty() || m_choosingInputScript) { co_return; }
            controls::ScrollViewer scroll;
            scroll.Content(review);
            controls::ContentDialog dialog;
            dialog.XamlRoot(RootGrid().XamlRoot());
            dialog.Title(winrt::box_value(res::GetString(L"MidiScriptReviewTitle")));
            dialog.Content(scroll);
            dialog.PrimaryButtonText(res::GetString(L"MidiScriptAllow"));
            dialog.CloseButtonText(res::GetString(L"MidiScriptDoNotRun"));
            dialog.DefaultButton(controls::ContentDialogButton::Close);
            auto const answer = co_await dialog.ShowAsync();
            for (auto i : waiting)
            {
                auto const& f = files[i];
                if (!current(f)) { continue; }
                if (answer == controls::ContentDialogResult::Primary)
                {
                    Approvals().Approve(*f.Source);
                    start(f);
                }
                else { m_inputScriptFiles.at(f.Id).SeenHash = f.Source->Hash(); }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (!m_closing) { ShowMessage(res::GetString(L"MidiScriptReviewUnavailable")); }
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ChooseInputScriptAsync(xaml::XamlRoot root)
    {
        auto strong = get_strong();
        if (m_choosingInputScript || !root || m_closing) { co_return; }
        m_choosingInputScript = true;
        auto done = wil::scope_exit([&] { m_choosingInputScript = false; });
        try
        {
            winrt::apartment_context ui;
            co_await winrt::resume_background();
            std::vector<std::wstring> files;
            std::exception_ptr error;
            try { files = seq::ListInputScripts(Shelf()); }
            catch (...) { error = std::current_exception(); }
            co_await ui;
            if (m_closing) { co_return; }
            if (error) { std::rethrow_exception(error); }
            controls::ComboBox devices, scripts;
            devices.Header(winrt::box_value(res::GetString(L"InputScriptDevice")));
            scripts.Header(winrt::box_value(res::GetString(L"InputScriptFile")));
            devices.DisplayMemberPath(L"DisplayName");
            scripts.DisplayMemberPath(L"DisplayName");
            for (auto const& device : m_directory->Snapshot())
            {
                if (!device.Live.EndpointDeviceId.empty() && device.Live.SourceGroupCount())
                {
                    devices.Items().Append(midiapp::MakeEndpointChoice(device.Live.Name, device.Live.EndpointDeviceId));
                }
            }
            midiapp::AppendChoice(scripts.Items(), res::GetString(L"InputScriptNone"));
            for (auto const& name : files) { midiapp::AppendChoice(scripts.Items(), std::filesystem::path{ name }.stem().wstring()); }
            devices.SelectionChanged([files, scripts](auto const& sender, auto&&)
            {
                auto box = sender.template as<controls::ComboBox>();
                auto device = box.SelectedItem().template try_as<appshared::EndpointChoice>();
                auto name = device ? seq::AppSettings::Current().InputScriptFile(std::wstring{ device.EndpointDeviceId() }) : std::wstring{};
                auto it = std::find(files.begin(), files.end(), name);
                scripts.SelectedIndex(it == files.end() ? 0 : static_cast<int32_t>(it - files.begin()) + 1);
            });
            devices.SelectedIndex(devices.Items().Size() ? 0 : -1);
            controls::StackPanel panel;
            panel.Spacing(8);
            controls::TextBlock help;
            help.Text(res::GetString(L"InputScriptHelp"));
            help.TextWrapping(xaml::TextWrapping::Wrap);
            panel.Children().Append(help);
            panel.Children().Append(devices);
            panel.Children().Append(scripts);
            controls::ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.Title(winrt::box_value(res::GetString(L"StudioInputScripts")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"DialogDone"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.SecondaryButtonText(res::GetString(L"MidiScriptForget"));
            dialog.IsPrimaryButtonEnabled(devices.Items().Size() != 0);
            auto answer = co_await dialog.ShowAsync();
            if (m_closing) { co_return; }
            if (answer == controls::ContentDialogResult::Secondary)
            {
                Approvals().ForgetAll();
                StopSongScripts();
            }
            else if (answer == controls::ContentDialogResult::Primary)
            {
                auto device = devices.SelectedItem().as<appshared::EndpointChoice>();
                auto index = scripts.SelectedIndex();
                std::wstring id{ device.EndpointDeviceId() };
                seq::AppSettings::Current().SetInputScriptFile(id, index > 0 ? files.at(static_cast<size_t>(index - 1)) : L"");
                if (m_inputScriptFiles.contains(id)) { m_inputScriptFiles.at(id).SeenHash.clear(); }
            }
            else { co_return; }
            m_choosingInputScript = false;
            PrepareConnectionsAsync();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (!m_closing) { ShowMessage(res::GetString(L"MidiScriptReviewUnavailable")); }
        }
    }
}
