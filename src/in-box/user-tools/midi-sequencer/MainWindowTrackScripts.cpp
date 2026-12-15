// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "BackgroundWork.h"
#include "MidiAppFileIo.h"
#include "StringResources.h"

namespace winrt::midisequencer::implementation
{
    namespace res = ::midisequencer::resources;

    _Use_decl_annotations_
    void MainWindow::AddTrackScriptPicker(controls::StackPanel const& panel)
    {
        controls::ComboBox tracks;
        tracks.Header(winrt::box_value(res::GetString(L"StudioTrackScripts")));
        tracks.DisplayMemberPath(L"DisplayName");
        std::vector<std::wstring> ids;
        seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
        {
            if (!track.IsFolder)
            {
                auto key = !track.Script ? L"TrackScriptNoneFormat" : !track.Script->Enabled ? L"TrackScriptOffFormat" :
                    !track.Script->Bytes ? L"TrackScriptMissingFormat" : L"TrackScriptOnFormat";
                midiapp::AppendChoice(tracks.Items(), res::FormatString(key, track.Name));
                ids.push_back(track.Id);
            }
            return true;
        });
        auto it = std::find(ids.begin(), ids.end(), m_selectedTrackId);
        tracks.SelectedIndex(ids.empty() ? -1 : it == ids.end() ? 0 : static_cast<int32_t>(it - ids.begin()));
        controls::Button edit;
        edit.Content(winrt::box_value(res::GetString(L"TrackScriptEdit")));
        edit.IsEnabled(!ids.empty());
        edit.Click([weak = get_weak(), tracks, ids = std::move(ids), doc = m_document.Id()](auto&&, auto&&)
        {
            auto window = weak.get();
            auto index = tracks.SelectedIndex();
            if (window && window->m_document.Id() == doc && index >= 0 && static_cast<size_t>(index) < ids.size())
            {
                window->EditTrackScriptAsync(tracks.XamlRoot(), ids[index]);
            }
        });
        panel.Children().Append(tracks);
        panel.Children().Append(edit);
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::EditTrackScriptAsync(xaml::XamlRoot root, std::wstring id)
    {
        auto strong = get_strong();
        if (m_closing || m_choosingInputScript || !root) { co_return; }
        m_choosingInputScript = true;
        auto done = wil::scope_exit([&] { m_choosingInputScript = false; });
        try
        {
            auto const target = seq::EditPreconditions{ .Document = m_document.Id(), .Version = m_version, .Tracks = { id } };
            auto const track = seq::FindTrack(m_doc, id);
            if (!track || track->IsFolder) { co_return; }
            auto const name = track->Name;
            auto const original = track->Script;
            auto bytes = original ? original->Bytes : nullptr;

            controls::TextBox code;
            code.Header(winrt::box_value(res::GetString(L"TrackScriptSource")));
            code.AcceptsReturn(true);
            code.TextWrapping(xaml::TextWrapping::Wrap);
            code.FontFamily(media::FontFamily{ L"Consolas" });
            code.MinHeight(120);
            code.MaxHeight(340);
            controls::TextBlock hidden;
            hidden.Text(res::GetString(L"TrackScriptHiddenEditor"));
            hidden.TextWrapping(xaml::TextWrapping::Wrap);
            hidden.Visibility(xaml::Visibility::Collapsed);
            auto setText = [&]
            {
                auto const source = bytes ? seq::MidiScriptSource::Read(*bytes) : std::nullopt;
                hidden.Visibility(source && source->HasHiddenCharacters() ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                code.Text(source ? winrt::hstring{ source->ReviewText() } : original && !bytes ? winrt::hstring{} :
                    winrt::hstring{ L"function onMessage(m) {\r    forward(m);\r}" });
                return code.Text();
            };
            auto shown = setText();
            code.TextChanging([hidden](controls::TextBox const& box, auto&&)
            {
                try
                {
                    auto text = box.Text();
                    if (seq::MidiScriptSource::ContainsHidden(text))
                    {
                        hidden.Visibility(xaml::Visibility::Visible);
                        box.Text(winrt::hstring{ seq::MidiScriptSource::WithVisibleMarkers(text) });
                    }
                }
                CATCH_LOG()
            });
            controls::CheckBox enabled, pass;
            enabled.Content(winrt::box_value(res::GetString(L"TrackScriptEnabled")));
            enabled.IsChecked(!original || original->Enabled);
            pass.Content(winrt::box_value(res::GetString(L"TrackScriptPass")));
            pass.IsChecked(original && original->PassThroughOnError);

            controls::StackPanel panel;
            panel.Spacing(8);
            panel.Children().Append(hidden);
            panel.Children().Append(code);
            panel.Children().Append(enabled);
            panel.Children().Append(pass);
            controls::ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.Title(winrt::box_value(res::FormatString(L"TrackScriptEditTitle", track->Name)));
            dialog.PrimaryButtonText(res::GetString(L"TrackScriptSave"));
            if (original) { dialog.SecondaryButtonText(res::GetString(L"TrackScriptRemove")); }
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Close);
            enum class FileAction { None, Check, Import, Export };
            auto action = std::make_shared<FileAction>(FileAction::None);
            controls::StackPanel actions;
            actions.Orientation(controls::Orientation::Horizontal);
            actions.Spacing(8);
            auto button = [&](wchar_t const* key, FileAction what)
            {
                controls::Button item;
                item.Content(winrt::box_value(res::GetString(key)));
                item.Click([action, what, weakDialog = winrt::make_weak(dialog)](auto&&, auto&&)
                {
                    if (auto owner = weakDialog.get()) { *action = what; owner.Hide(); }
                });
                actions.Children().Append(item);
            };
            button(L"MidiScriptCheck", FileAction::Check);
            button(L"TrackScriptImport", FileAction::Import);
            button(L"TrackScriptExport", FileAction::Export);
            panel.Children().Append(actions);
            controls::ScrollViewer scroll;
            scroll.Content(panel);
            dialog.Content(scroll);
            bool imported{};
            auto host = root.Content().as<xaml::FrameworkElement>();
            auto unloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
            {
                try { if (auto shownDialog = weakDialog.get()) { shownDialog.Hide(); } }
                CATCH_LOG()
            });
            for (;;)
            {
                if (!host.IsLoaded()) { co_return; }
                *action = FileAction::None;
                auto answer = co_await dialog.ShowAsync();
                if (m_closing || !host.IsLoaded() || !StillApplies(L"track.script", target)) { co_return; }
                if (*action == FileAction::None && answer == controls::ContentDialogResult::None) { co_return; }
                if (answer == controls::ContentDialogResult::Secondary)
                {
                    auto result = EditTracks(std::wstring{ res::GetString(L"TrackScriptRemove") },
                        [&](seq::Sequence& song) { seq::FindTrack(song, id)->Script.reset(); });
                    if (!result.IsDone()) { ShowMessage(res::GetString(result.MessageKey)); }
                    co_return;
                }
                auto const authored = code.Text() != shown || (!original && !imported);
                auto draft = authored ? std::make_shared<std::string const>(winrt::to_string(code.Text())) : bytes;
                if (*action == FileAction::Check)
                {
                    if (!draft) { ShowMessage(res::GetString(L"TrackScriptNoSource")); continue; }
                    auto source = seq::MidiScriptSource::Read(*draft);
                    if (!source) { ShowMessage(res::GetString(L"TrackScriptImportFailed")); continue; }
                    co_await CheckScriptDraftAsync(root, name, std::move(*source), seq::ScriptPlacement::Track);
                    if (m_closing || !StillApplies(L"track.script", target)) { co_return; }
                    continue;
                }
                if (*action != FileAction::None)
                {
                    bool const save = *action == FileAction::Export;
                    if (save && !draft) { ShowMessage(res::GetString(L"TrackScriptNoSource")); continue; }
                    std::wstring path;
                    auto result = ShowFileDialogInRoot(root, save, save ? L"script.js" : L"",
                        { { std::wstring{ res::GetString(L"TrackScriptFileType") }, L"*.js" } }, path);
                    if (!result.IsDone()) { ReportShellDialogResult(result); }
                    if (!path.empty() && result.IsDone())
                    {
                        bool ok{};
                        co_await seq::RunOnBackgroundAsync([&]
                        {
                            if (save) { ok = midiapp::WriteFileBytes(path, draft->data(), draft->size()).Succeeded(); }
                            else
                            {
                                auto file = midiapp::ReadFileBytes(path, midiscript::Limits{}.ScriptBytes);
                                if (!file.Succeeded()) { return; }
                                auto text = std::make_shared<std::string const>(file.Bytes.begin(), file.Bytes.end());
                                if (!seq::MidiScriptSource::Read(*text)) { return; }
                                bytes = std::move(text);
                                ok = true;
                            }
                        });
                        if (m_closing || !StillApplies(L"track.script", target)) { co_return; }
                        if (!ok) { ShowMessage(res::GetString(save ? L"TrackScriptExportFailed" : L"TrackScriptImportFailed")); }
                        else if (!save) { imported = true; shown = setText(); }
                    }
                    continue;
                }
                auto attachment = original.value_or(seq::TrackScript{});
                attachment.Enabled = enabled.IsChecked().GetBoolean();
                attachment.PassThroughOnError = pass.IsChecked().GetBoolean();
                if (authored || imported)
                {
                    auto source = seq::MidiScriptSource::Read(*draft);
                    if (!source) { ShowMessage(res::GetString(L"TrackScriptImportFailed")); continue; }
                    attachment.Bytes = draft;
                    attachment.ChangedOutside = false;
                    // Hidden characters require the visible-marker review even for an in-app edit.
                    // Importing or merely saving existing text never grants approval.
                    if (authored && !source->HasHiddenCharacters()) { ApproveAuthoredScript(*source); }
                }
                if (original && attachment.Bytes == original->Bytes && attachment.Enabled == original->Enabled &&
                    attachment.PassThroughOnError == original->PassThroughOnError) { co_return; }
                auto result = EditTracks(std::wstring{ res::GetString(L"TrackScriptEdit") },
                    [&](seq::Sequence& song) { seq::FindTrack(song, id)->Script = std::move(attachment); });
                if (!result.IsDone()) { ShowMessage(res::GetString(result.MessageKey)); }
                co_return;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            if (!m_closing) { ShowMessage(res::GetString(L"MidiScriptReviewUnavailable")); }
        }
    }
}
