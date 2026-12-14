// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "BackgroundWork.h"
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
            std::shared_ptr<std::string const> TrackBytes{};
            bool ChangedOutside{};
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
            auto assignment = settings.InputScript(id);
            if (assignment.File.empty()) { continue; }
            retained.insert(id);
            if (!listensTo.contains(id)) { sources.push_back(id); }
            listensTo[id] = 0xFFFF;
            auto& local = m_inputScriptFiles[id];
            if (local.Assignment != assignment)
            {
                local = { std::move(assignment), device.Live.Name, {}, ERROR_SUCCESS };
                EnsureMidiScript(seq::ScriptPlacement::Input, id, true);
            }
        }
        std::erase_if(m_inputScriptFiles, [&](auto const& entry)
        {
            if (retained.contains(entry.first)) { return false; }
            RemoveMidiScript(seq::ScriptPlacement::Input, entry.first);
            return true;
        });
    }

    void MainWindow::PrepareTrackScripts()
    {
        std::set<std::wstring> retained;
        seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
        {
            if (track.IsFolder || !track.Script || !track.Script->Enabled || track.Source.Endpoint.IsEmpty() ||
                !m_directory || m_directory->ResolveId(track.Source.Endpoint).empty() ||
                (!m_armed.contains(track.Id) && !seq::TrackHasHeldKeysArpeggiator(m_doc, track))) { return true; }
            retained.insert(track.Id);
            auto const& attachment = *track.Script;
            auto const found = m_trackScriptFiles.find(track.Id);
            if (found == m_trackScriptFiles.end() || found->second.Bytes != attachment.Bytes || found->second.PassThrough != attachment.PassThroughOnError)
            {
                EnsureMidiScript(seq::ScriptPlacement::Track, track.Id, true,
                    attachment.PassThroughOnError ? midiscript::OnError::PassThrough : midiscript::OnError::Drop);
                m_trackScriptFiles.insert_or_assign(track.Id, LocalTrackScript{ attachment.Bytes, attachment.PassThroughOnError, false });
                if (!attachment.Bytes) { ShowMessage(res::FormatString(L"TrackScriptMissing", track.Name)); }
            }
            return true;
        });
        std::erase_if(m_trackScriptFiles, [&](auto const& entry)
        {
            if (retained.contains(entry.first)) { return false; }
            RemoveMidiScript(seq::ScriptPlacement::Track, entry.first);
            return true;
        });
    }

    winrt::fire_and_forget MainWindow::RefreshRunningScriptsAsync()
    {
        auto strong = get_strong();
        if (m_closing || m_refreshingRunningScripts) { co_return; }
        m_refreshingRunningScripts = true;
        auto done = wil::scope_exit([&] { m_refreshingRunningScripts = false; });
        try
        {
            auto routes = m_midiScriptRoutes.load();
            if (!routes) { co_return; }
            struct Active
            {
                bool Input;
                std::wstring Id;
                std::shared_ptr<seq::SequencerMidiScript> Script;
                std::string Hash;
            };
            std::vector<Active> active;
            for (bool input : { true, false })
            {
                for (auto const& [id, script] : input ? routes->Inputs : routes->Tracks)
                {
                    if (!script->ActiveHash().empty()) { active.push_back({ input, id, script, script->ActiveHash() }); }
                }
            }
            if (active.empty()) { co_return; }
            std::set<std::string> approved;
            bool read{};
            co_await seq::RunOnBackgroundAsync([&] { approved = Approvals().ApprovedHashes(); read = true; });
            routes = m_midiScriptRoutes.load();
            if (m_closing || !routes) { co_return; }
            // A second Sequencer process can forget approvals, even while this window shows a dialog.
            // A failed read leaves the list empty. Stop before allowing any pending reload.
            for (auto const& item : active)
            {
                auto const& slots = item.Input ? routes->Inputs : routes->Tracks;
                auto it = slots.find(item.Id);
                if (it == slots.end() || it->second != item.Script || item.Hash != item.Script->ActiveHash()) { continue; }
                if (item.Script->StopIfRevoked(approved))
                {
                    if (item.Input) { m_inputScriptFiles.at(item.Id).SeenHash.clear(); }
                    else { m_trackScriptFiles.at(item.Id).Reviewed = false; }
                }
                else { item.Script->ReloadIfNeeded(); }
            }
            if (!read) { ShowMessage(res::GetString(L"MidiScriptReviewUnavailable")); }
        }
        catch (...) { LOG_CAUGHT_EXCEPTION(); if (!m_closing) { ShowMessage(res::GetString(L"MidiScriptReviewUnavailable")); } }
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
                files.push_back({ id, local.Assignment.File, local.Device, local.SeenHash, {}, 0, false });
            }
            for (auto const& [id, local] : m_trackScriptFiles)
            {
                if (!local.Bytes || local.Reviewed) { continue; }
                auto const track = seq::FindTrack(m_doc, id);
                if (track && track->Script)
                {
                    files.push_back({ id, {}, track->Name, {}, {}, 0, false, local.Bytes, track->Script->ChangedOutside });
                }
            }
            if (files.empty()) { co_return; }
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
                        if (f.TrackBytes) { f.Source = seq::MidiScriptSource::Read(*f.TrackBytes); }
                        else { f.Source = seq::ReadInputScript(shelf, f.File); }
                        if (!f.Source) { f.Error = ERROR_NO_UNICODE_TRANSLATION; }
                        else if (!f.ChangedOutside && f.Source->Hash() != f.Seen) { f.Allowed = approvals.Allows(*f.Source); }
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
                if (m_closing || document != m_document.Id()) { return false; }
                if (f.TrackBytes)
                {
                    auto it = m_trackScriptFiles.find(f.Id);
                    return it != m_trackScriptFiles.end() && it->second.Bytes == f.TrackBytes && !it->second.Reviewed;
                }
                auto it = m_inputScriptFiles.find(f.Id);
                return it != m_inputScriptFiles.end() &&
                    it->second.Assignment.File == f.File && seq::AppSettings::Current().InputScript(f.Id) == it->second.Assignment;
            };
            auto reviewed = [&](Candidate const& f)
            {
                if (f.TrackBytes) { m_trackScriptFiles.at(f.Id).Reviewed = true; }
                else { m_inputScriptFiles.at(f.Id).SeenHash = f.Source->Hash(); }
            };
            auto start = [&](Candidate const& f)
            {
                auto script = EnsureMidiScript(f.TrackBytes ? seq::ScriptPlacement::Track : seq::ScriptPlacement::Input, f.Id);
                auto result = script->Start(*f.Source, Approvals());
                if (result != seq::ScriptStart::AwaitingApproval) { reviewed(f); }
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
                if (f.Error)
                {
                    if (f.TrackBytes)
                    {
                        m_trackScriptFiles.at(f.Id).Reviewed = true;
                        ShowMessage(res::FormatString(L"TrackScriptUnreadable", f.Device));
                        continue;
                    }
                    auto& local = m_inputScriptFiles.at(f.Id);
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
                if (!f.TrackBytes) { m_inputScriptFiles.at(f.Id).ReadError = 0; }
                if (f.Seen == f.Source->Hash()) { continue; }
                EnsureMidiScript(f.TrackBytes ? seq::ScriptPlacement::Track : seq::ScriptPlacement::Input, f.Id);
                if (f.Allowed) { start(f); continue; }
                if (review == nullptr) { review = controls::StackPanel{}; review.Spacing(8); }
                controls::TextBlock heading;
                heading.Text(f.TrackBytes ? res::FormatString(f.ChangedOutside ? L"TrackScriptReviewChanged" : L"TrackScriptReview", f.Device) :
                    res::FormatString(L"InputScriptReviewFile", f.File, f.Device));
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
            m_choosingInputScript = true;
            auto dismiss = wil::scope_exit([&] { m_choosingInputScript = false; });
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
                else { reviewed(f); }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (!m_closing) { ShowMessage(res::GetString(L"MidiScriptReviewUnavailable")); }
        }
    }

    _Use_decl_annotations_
    void MainWindow::ApproveAuthoredScript(seq::MidiScriptSource const& source)
    {
        Approvals().Approve(source);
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
            controls::CheckBox pass;
            pass.Content(winrt::box_value(res::GetString(L"TrackScriptPass")));
            devices.SelectionChanged([files, scripts, pass](auto const& sender, auto&&)
            {
                auto box = sender.template as<controls::ComboBox>();
                auto device = box.SelectedItem().template try_as<appshared::EndpointChoice>();
                auto assignment = device ? seq::AppSettings::Current().InputScript(std::wstring{ device.EndpointDeviceId() }) : seq::InputScriptAssignment{};
                pass.IsChecked(assignment.PassThroughOnError);
                auto it = std::find(files.begin(), files.end(), assignment.File);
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
            panel.Children().Append(pass);
            controls::Button check;
            check.Content(winrt::box_value(res::GetString(L"MidiScriptCheck")));
            check.IsEnabled(scripts.SelectedIndex() > 0);
            pass.IsEnabled(check.IsEnabled());
            scripts.SelectionChanged([check, pass](auto const& sender, auto&&)
            {
                check.IsEnabled(sender.template as<controls::ComboBox>().SelectedIndex() > 0);
                pass.IsEnabled(check.IsEnabled());
            });
            panel.Children().Append(check);
            controls::ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.Title(winrt::box_value(res::GetString(L"StudioInputScripts")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"DialogDone"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.SecondaryButtonText(res::GetString(L"MidiScriptForget"));
            dialog.IsPrimaryButtonEnabled(devices.Items().Size() != 0);
            bool checking{};
            auto checkClick = check.Click(winrt::auto_revoke, [&checking, weak = winrt::make_weak(dialog)](auto&&, auto&&)
            {
                if (auto owner = weak.get()) { checking = true; owner.Hide(); }
            });
            auto host = root.Content().as<xaml::FrameworkElement>();
            auto unloaded = host.Unloaded(winrt::auto_revoke, [weak = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
            {
                try { if (auto owner = weak.get()) { owner.Hide(); } }
                CATCH_LOG()
            });
            controls::ContentDialogResult answer{};
            for (;;)
            {
                if (m_closing || !host.IsLoaded()) { co_return; }
                checking = false;
                answer = co_await dialog.ShowAsync();
                if (m_closing || !host.IsLoaded()) { co_return; }
                if (!checking) { break; }
                auto index = scripts.SelectedIndex();
                if (index <= 0) { continue; }
                auto name = files.at(static_cast<size_t>(index - 1));
                std::optional<seq::MidiScriptSource> source;
                co_await seq::RunOnBackgroundAsync([&] { source = seq::ReadInputScript(Shelf(), name); });
                if (!m_closing && host.IsLoaded()) { co_await CheckScriptDraftAsync(root, name, std::move(source.value()), seq::ScriptPlacement::Input); }
            }
            if (m_closing) { co_return; }
            if (answer == controls::ContentDialogResult::Secondary)
            {
                Approvals().ForgetAll();
                // Leave each slot installed: until reviewed again, it drops input rather than bypassing.
                if (auto routes = m_midiScriptRoutes.load())
                {
                    for (auto const& entry : routes->Inputs) { entry.second->Stop(); }
                    for (auto const& entry : routes->Tracks) { entry.second->Stop(); }
                }
                for (auto& entry : m_inputScriptFiles) { entry.second.SeenHash.clear(); }
                for (auto& entry : m_trackScriptFiles) { entry.second.Reviewed = false; }
            }
            else if (answer == controls::ContentDialogResult::Primary)
            {
                auto device = devices.SelectedItem().as<appshared::EndpointChoice>();
                auto index = scripts.SelectedIndex();
                std::wstring id{ device.EndpointDeviceId() };
                seq::AppSettings::Current().SetInputScript(id, index > 0 ?
                    seq::InputScriptAssignment{ files.at(static_cast<size_t>(index - 1)), pass.IsChecked().GetBoolean() } : seq::InputScriptAssignment{});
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
