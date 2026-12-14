// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Setlists (design section 79, idea 12 of section 66.3): sequence files in the order they're
// played, each with the transpose it starts with and a tempo of its own if it has one, in a
// .midisetlist file (Setlist.h has the model and the file).
//
// - File > Setlist… opens the window that builds and edits one. The transport's setlist bar and
//   the stage view's card show where the set is, with Previous and Next. F7 and F8 and remote
//   control notes 109 and 108 do the same.
// - A song opens in this window. While the music plays, Next and Previous wait for Stop, or for
//   the end of the song when the setlist says so. Unsaved changes follow the window's own rules:
//   saved to the sequence's file when it saves by itself, otherwise the window asks.
// - The song Next opens is read ahead of time, so switching only shows it. Nothing is read until
//   the person opens a setlist, and opening one never opens a song by itself.
// - A setlist's tempo is a live tempo, not an edit: the engine plays a copy of the song scaled to
//   it (PlayableSequence), and the sequence and its file don't change. Its transpose is the amount
//   the song starts with, set again after each Stop.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "BackgroundWork.h"
#include "DialogParts.h"
#include "DocumentFiles.h"
#include "SequencePack.h"
#include "StringResources.h"

#include <cmath>
#include <filesystem>
#include <limits>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace dialogparts;
    using namespace documentfiles;

    namespace
    {
        // The same cap Open uses for a sequence file.
        constexpr uint64_t MaximumSequenceBytes = 512ull * 1024 * 1024;

        constexpr wchar_t RecentSetlistsMutexName[] = L"Local\\WindowsMidiSequencerRecentSetlists";
        constexpr DWORD RecentSetlistsWaitMilliseconds = 2000;
        constexpr size_t RecentSetlistsShown = 20;

        constexpr double SetlistDialogWidth = 760.0;

        int64_t Now() noexcept
        {
            return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        }

        std::wstring FolderOf(_In_ std::wstring const& path)
        {
            try
            {
                return std::filesystem::path{ path }.parent_path().wstring();
            }
            catch (...)
            {
                return {};
            }
        }

        // A song on a \\server\share. A setlist can come from anywhere, so nothing on a share is
        // read or looked at until the person goes to that song: reaching a share sends the
        // person's Windows sign-in to whatever server the setlist names.
        bool OnNetworkShare(_In_ std::wstring const& path) noexcept
        {
            return path.size() > 2 && path[0] == L'\\' && path[1] == L'\\';
        }

        // A byte order mark is allowed, and ignored.
        std::wstring TextFromBytes(_In_ std::vector<uint8_t> const& bytes)
        {
            std::string_view utf8{ reinterpret_cast<char const*>(bytes.data()), bytes.size() };

            if (utf8.size() >= 3 && static_cast<uint8_t>(utf8[0]) == 0xEF && static_cast<uint8_t>(utf8[1]) == 0xBB && static_cast<uint8_t>(utf8[2]) == 0xBF)
            {
                utf8.remove_prefix(3);
            }

            return seq::FromUtf8(utf8);
        }

        // One song's file, read on a background thread. A file from a newer version is recognized
        // even when it's too big to read. False when the file couldn't be read at all.
        bool ReadSongFile(_In_ std::wstring const& path, _Out_ seq::Sequence& doc, _Out_ seq::SequenceReadResult& result)
        {
            result = {};
            auto const parsed = seq::ReadSequenceFile(path, MaximumSequenceBytes, doc);

            if (!parsed.has_value())
            {
                return false;
            }

            result = *parsed;
            return true;
        }

        void SetText(_In_ controls::TextBlock const& block, _In_ winrt::hstring const& text)
        {
            if (block != nullptr && block.Text() != text)
            {
                block.Text(text);
            }
        }

        void SetShown(_In_ xaml::UIElement const& element, _In_ bool shown)
        {
            auto const visibility = shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

            if (element != nullptr && element.Visibility() != visibility)
            {
                element.Visibility(visibility);
            }
        }

        template <typename T>
        void Describe(_In_ T const& control, _In_ winrt::hstring const& name, _In_ winrt::hstring const& tip)
        {
            automation::AutomationProperties::SetName(control, name);
            controls::ToolTipService::SetToolTip(control, winrt::box_value(tip));
        }

        controls::Button GlyphButton(_In_ xaml::Style const& style, _In_ wchar_t const* glyph, _In_ winrt::hstring const& name)
        {
            controls::Button button{};
            button.Style(style);
            button.Width(32);
            button.Height(32);
            button.Padding(xaml::Thickness{ 0, 0, 0, 0 });
            button.VerticalAlignment(xaml::VerticalAlignment::Center);

            controls::FontIcon icon{};
            icon.Glyph(glyph);
            icon.FontSize(12);
            button.Content(icon);

            Describe(button, name, name);
            return button;
        }

    }

    // Both an immediate request and one waiting for Stop belong to the host and song that made it.
    struct MainWindow::SetlistSwitchTarget
    {
        seq::CommandContext Origin;
        std::weak_ptr<SetlistWindowState> List;
        uint64_t Identity;
        size_t Index;
        seq::SetlistEntry Entry;

        static std::shared_ptr<SetlistSwitchTarget const> Capture(_In_ MainWindow& window, _In_ size_t index, _In_ xaml::XamlRoot const& root);
        xaml::XamlRoot Resolve(_In_ MainWindow& window, _In_ bool newRequest = false) const;
    };

    // The window's setlist. Only the UI thread touches it.
    struct MainWindow::SetlistWindowState
    {
        static bool PrepareTransition(_In_ MainWindow& window)
        {
            auto const result = window.PrepareSongTransition();
            if (!result.IsDone() && !result.MessageShown)
            {
                window.ShowMessage(result.MessageKey.empty() ? res::GetString(seq::UnexpectedFailureMessageKey) : res::GetString(result.MessageKey));
            }
            return result.IsDone();
        }

        seq::Setlist List{};

        // The setlist's file, empty until it's saved.
        std::wstring Path{};
        bool Dirty{ false };

        // A setlist is open: opened, started new, or given a song.
        bool Active{ false };

        // Counts each time another setlist takes this one's place (New, Open, Close), so a save
        // still writing doesn't give the new one the old one's file.
        uint64_t Identity{ 0 };

        // The song opened from the setlist, and its place: its transpose and tempo are in effect
        // while it's the sequence open.
        std::wstring LoadedPath{};
        std::optional<size_t> Place{};

        // Where Next or Previous goes once the music stops, and whether it waits for the end of
        // the song.
        std::shared_ptr<SetlistSwitchTarget const> Waiting{};
        std::optional<size_t> WaitingIndex() const noexcept { return Waiting ? std::optional{ Waiting->Index } : std::nullopt; }
        bool WaitForSongEnd{ false };

        bool Switching{ false };
        std::weak_ptr<SetlistSwitchTarget const> LatestRequest{};
        bool WasPlaying{ false };

        // The song Next opens, read ahead of time.
        struct Preloaded
        {
            std::wstring Path{};
            std::filesystem::file_time_type WrittenAt{};
            seq::Sequence Doc{};
            seq::SequenceReadResult Result{};
            bool Ready{ false };
        };

        std::shared_ptr<Preloaded> Preload{};
        uint64_t PreloadGeneration{ 0 };

        // The stage view's card.
        controls::Border StageCard{ nullptr };
        controls::TextBlock StagePlace{ nullptr };
        controls::TextBlock StageSong{ nullptr };
        controls::TextBlock StageComing{ nullptr };
        controls::Button StagePrevious{ nullptr };
        controls::Button StageNext{ nullptr };

        std::weak_ptr<SetlistDialogState> Editor{};
    };

    struct MainWindow::SetlistDialogState
    {
        seq::CommandContext Origin{};
        std::weak_ptr<SetlistWindowState> List{};
        uint64_t Identity{};
        uint64_t OpenRequest{};
        bool WasShown{};
        bool Closed{};
        bool Invalid{};
        std::set<std::wstring> Missing{};
        std::shared_ptr<SetlistSwitchTarget const> Chosen{};
        winrt::weak_ref<controls::ContentDialog> Dialog{};

        // A command's answer, given once when the editor is done. The first reason it was refused
        // is kept, already reported, so the command doesn't say it twice.
        seq::CommandCompletion Complete{};
        std::optional<seq::CommandResult> Outcome{};

        void Settle(_In_ seq::CommandResult result)
        {
            if (!Outcome) { Outcome = std::move(result); }
        }

        static std::shared_ptr<SetlistDialogState> Capture(_In_ MainWindow& window, _In_ xaml::XamlRoot const& root)
        {
            auto state = std::make_shared<SetlistDialogState>();
            state->Identity = window.SetlistState().Identity;
            state->List = window.m_setlist;
            state->Origin.Document = window.m_document.Id();
            state->Origin.ShellTarget = window.m_shellCommandTargets.Capture(root);
            return state;
        }

        bool OwnsList(_In_ MainWindow const& window) const noexcept
        {
            return window.m_setlist && List.lock() == window.m_setlist && Identity == window.m_setlist->Identity;
        }

        seq::CommandResult Check(_In_ MainWindow& window, _Out_ xaml::XamlRoot& root) const
        {
            root = nullptr;
            if (window.m_closing) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
            if (!Origin.ShellTarget) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }
            auto captured = window.m_shellCommandTargets.Resolve(Origin.ShellTarget);
            if (!window.IsShellCommandTargetCurrent(Origin, captured)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
            if (window.m_document.Id() != Origin.Document) { return seq::CommandStale(seq::StaleReason::DocumentChanged); }
            if (!OwnsList(window)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
            root = std::move(captured);
            return seq::CommandDone();
        }

        xaml::XamlRoot Resolve(_In_ MainWindow& window)
        {
            if (Invalid) { return nullptr; }
            xaml::XamlRoot root{ nullptr };
            auto result = Check(window, root);
            if (!result.IsDone())
            {
                Invalid = true;
                window.ReportShellDialogResult(result);
                Settle(std::move(result));
                if (auto dialog = Dialog.get(); dialog && !Closed) { dialog.Hide(); }
            }
            return root;
        }

        seq::CommandResult PickSequenceFiles(_In_ MainWindow& window, _Out_ std::vector<std::wstring>& paths) const;
    };

    _Use_decl_annotations_
    seq::CommandResult MainWindow::SetlistDialogState::PickSequenceFiles(MainWindow& window, std::vector<std::wstring>& paths) const
    {
        paths.clear();
        try
        {
            xaml::XamlRoot root{ nullptr };
            auto const identity = Identity;
            auto const checkRequest = [&]()
            {
                if (auto result = Check(window, root); !result.IsDone()) { return result; }
                if (Closed) { return seq::CommandCanceled(seq::CanceledReason::Closing); }
                return identity == Identity ? seq::CommandDone() : seq::CommandCanceled(seq::CanceledReason::Superseded);
            };
            if (auto result = checkRequest(); !result.IsDone()) { return result; }
            auto const owner = winrt::Microsoft::UI::GetWindowFromWindowId(root.ContentIslandEnvironment().AppWindowId());
            if (!owner || !::IsWindow(owner)) { return seq::CommandNotAvailable(L"ShellHostUnavailable"); }

            auto const dialog = wil::CoCreateInstance<IFileOpenDialog>(CLSID_FileOpenDialog, CLSCTX_INPROC_SERVER);
            FILEOPENDIALOGOPTIONS options{};
            THROW_IF_FAILED(dialog->GetOptions(&options));
            THROW_IF_FAILED(dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST));
            auto const type = res::GetString(L"FileTypeSequence");
            COMDLG_FILTERSPEC const spec{ type.c_str(), L"*.midisequence" };
            THROW_IF_FAILED(dialog->SetFileTypes(1, &spec));
            THROW_IF_FAILED(dialog->SetFileTypeIndex(1));
            auto unloaded = root.Content().as<xaml::FrameworkElement>().Unloaded(winrt::auto_revoke, [dialog](auto&&, auto&&) noexcept
            {
                LOG_IF_FAILED(dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED)));
            });
            if (auto result = checkRequest(); !result.IsDone()) { return result; }
            auto const shown = dialog->Show(owner);
            unloaded.revoke();
            if (auto result = checkRequest(); !result.IsDone()) { return result; }
            if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) { return seq::CommandCanceled(seq::CanceledReason::Person); }
            THROW_IF_FAILED(shown);

            wil::com_ptr<IShellItemArray> items{};
            THROW_IF_FAILED(dialog->GetResults(&items));
            THROW_HR_IF(E_UNEXPECTED, !items);
            DWORD count{};
            THROW_IF_FAILED(items->GetCount(&count));
            THROW_HR_IF(E_UNEXPECTED, !count);
            std::vector<std::wstring> selected{};
            for (DWORD i = 0; i < count; ++i)
            {
                wil::com_ptr<IShellItem> item{};
                wil::unique_cotaskmem_string path{};
                THROW_IF_FAILED(items->GetItemAt(i, &item));
                THROW_HR_IF(E_UNEXPECTED, !item);
                THROW_IF_FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path));
                THROW_HR_IF(E_UNEXPECTED, !path);
                selected.emplace_back(path.get());
            }
            if (auto result = checkRequest(); !result.IsDone()) { return result; }
            paths = std::move(selected);
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick the setlist's sequence files.")
        return seq::CommandFailed(L"CommandFailedFileDialog", L"The setlist multi-file dialog failed.");
    }

    _Use_decl_annotations_
    std::shared_ptr<MainWindow::SetlistSwitchTarget const> MainWindow::SetlistSwitchTarget::Capture(MainWindow& window, size_t index, xaml::XamlRoot const& root)
    {
        auto const list = window.m_setlist;
        if (window.m_closing) { return {}; }
        if (!list || index >= list->List.Entries.size())
        {
            window.ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::ObjectGone)));
            return {};
        }
        auto const identity = list->Identity;
        auto entry = list->List.Entries[index];
        seq::CommandContext origin{ .Document = window.m_document.Id(), .ShellTarget = window.m_shellCommandTargets.Capture(root) };
        if (!window.IsShellCommandTargetCurrent(origin, root))
        {
            window.ShowMessage(res::GetString(L"ShellHostUnavailable"));
            return {};
        }
        return std::make_shared<SetlistSwitchTarget const>(SetlistSwitchTarget{
            std::move(origin), list, identity, index, std::move(entry) });
    }

    _Use_decl_annotations_
    xaml::XamlRoot MainWindow::SetlistSwitchTarget::Resolve(MainWindow& window, bool newRequest) const
    {
        if (window.m_closing) { return nullptr; }
        auto root = window.m_shellCommandTargets.Resolve(Origin.ShellTarget);
        if (!window.IsShellCommandTargetCurrent(Origin, root))
        {
            window.ShowMessage(res::GetString(L"ShellHostUnavailable"));
            return nullptr;
        }
        if (Origin.Document != window.m_document.Id())
        {
            window.ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::DocumentChanged)));
            return nullptr;
        }
        auto const list = List.lock();
        if (!list || list != window.m_setlist || Identity != list->Identity || Index >= list->List.Entries.size() ||
            Entry != list->List.Entries[Index])
        {
            window.ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::ObjectGone)));
            return nullptr;
        }
        // A request from another host may have taken this one's place while a dialog was open.
        if (!newRequest && list->LatestRequest.lock().get() != this) { return nullptr; }
        return root;
    }

    MainWindow::SetlistWindowState& MainWindow::SetlistState()
    {
        if (m_setlist == nullptr)
        {
            m_setlist = std::make_shared<SetlistWindowState>();
        }

        return *m_setlist;
    }

    // ---------------------------------------------------------------- where the set is

    std::optional<size_t> MainWindow::SetlistPlace() const noexcept
    {
        if (m_setlist == nullptr)
        {
            return std::nullopt;
        }

        return seq::SetlistPositionOf(m_setlist->List, m_path, m_setlist->Place);
    }

    bool MainWindow::PlaysSetlistSong() const noexcept
    {
        return m_setlist != nullptr && !m_setlist->LoadedPath.empty() && seq::SameSequencePath(m_setlist->LoadedPath, m_path);
    }

    // ---------------------------------------------------------------- Next and Previous

    _Use_decl_annotations_
    void MainWindow::ShowSetlist(xaml::XamlRoot const&, seq::CommandContext context, seq::CommandCompletion complete) noexcept
    {
        try
        {
            // The host and song the command captured, not whatever is current now.
            auto state = std::make_shared<SetlistDialogState>();
            state->Identity = SetlistState().Identity;
            state->List = m_setlist;
            state->Origin.Document = context.Document != seq::NoDocument ? context.Document : m_document.Id();
            state->Origin.ShellTarget = std::move(context.ShellTarget);
            state->Complete = complete;
            ShowSetlistDialog(std::move(state));
            return;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        // The editor didn't start. A completion it already answered ignores this.
        try
        {
            complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting the setlist editor failed."));
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void MainWindow::OnSetlistPreviousClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try { StepSetlistInRoot(false, sender.as<xaml::FrameworkElement>().XamlRoot()); }
        MIDIAPP_CATCH_AND_LOG(L"Unable to get the previous setlist button's host.")
    }

    _Use_decl_annotations_
    void MainWindow::OnSetlistNextClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try { StepSetlistInRoot(true, sender.as<xaml::FrameworkElement>().XamlRoot()); }
        MIDIAPP_CATCH_AND_LOG(L"Unable to get the next setlist button's host.")
    }

    _Use_decl_annotations_
    void MainWindow::StepSetlist(bool forward) noexcept
    {
        // The window's own remote receiver and pre-shell keyboard have no floating UI origin.
        try
        {
            auto const content = Content();
            StepSetlistInRoot(forward, content ? content.XamlRoot() : nullptr);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to get the setlist receiver's host.")
    }

    _Use_decl_annotations_
    void MainWindow::StepSetlistInRoot(bool forward, xaml::XamlRoot const& root) noexcept
    {
        try
        {
            if (m_closing) { return; }
            if (m_setlist == nullptr || !m_setlist->Active || m_setlist->List.Entries.empty())
            {
                ShowMessage(res::GetString(L"SetlistNoneOpen"));
                return;
            }

            auto& state = *m_setlist;
            auto const place = SetlistPlace();
            auto const from = state.Waiting ? state.WaitingIndex() : place;
            auto const to = seq::SetlistStep(state.List, from, forward);

            if (!to.has_value())
            {
                ShowMessage(res::GetString(forward ? L"SetlistLastSong" : L"SetlistFirstSong"));
                return;
            }

            auto const target = SetlistSwitchTarget::Capture(*this, *to, root);
            if (!target) { return; }

            // Back to the song that's playing: nothing waits any more.
            if (state.Waiting && place.has_value() && *to == *place && m_engine != nullptr && m_engine->IsPlaying())
            {
                state.Waiting.reset();
                ShowMessage(res::GetString(L"SetlistSwitchCanceled"));
                UpdateSetlistViews();
                PreloadSetlistEntryAsync();
                return;
            }

            GoToSetlistEntry(target);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to step through the setlist.")
    }

    _Use_decl_annotations_
    void MainWindow::GoToSetlistEntry(std::shared_ptr<SetlistSwitchTarget const> const& target) noexcept
    {
        try
        {
            if (!target || !target->Resolve(*this, true)) { return; }
            auto& state = *m_setlist;
            auto const name = FileStem(target->Entry.Path);
            auto const playing = m_engine != nullptr && m_engine->IsPlaying();
            if (!playing && state.Switching) { return; }
            state.LatestRequest = target;

            // While the music plays, the song waits for Stop, or for the end of the song.
            if (playing)
            {
                state.Waiting = target;
                state.WaitForSongEnd = state.List.SwitchAtSongEnd;
                ShowMessage(res::FormatString(state.WaitForSongEnd ? L"SetlistQueuedEndFormat" : L"SetlistQueuedFormat", name));
                UpdateSetlistViews();
                PreloadSetlistEntryAsync();
                return;
            }

            SwitchToSetlistEntryAsync(target);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to go to a song in the setlist.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::SwitchToSetlistEntryAsync(std::shared_ptr<SetlistSwitchTarget const> target)
    {
        auto strong = get_strong();
        auto const keep = m_setlist;

        try
        {
            if (!keep || keep->Switching || !target)
            {
                co_return;
            }

            keep->Switching = true;
            auto switching = wil::scope_exit([keep]() noexcept { keep->Switching = false; });

            // Taken off the wait now: if the person cancels below, it doesn't ask again.
            keep->Waiting.reset();
            UpdateSetlistViews();

            if (!target->Resolve(*this)) { co_return; }
            auto const index = target->Index;
            auto const& entry = target->Entry;
            auto const name = FileStem(entry.Path);

            seq::Sequence doc{};
            seq::SequenceReadResult result{};
            std::shared_ptr<SetlistWindowState::Preloaded> ahead{};

            // The song is read, or its read-ahead checked, before the song that's open is touched.
            // One from a newer version can't be opened, so nothing is saved, put away or replaced
            // for it. What's read here is what opens, so a file changing while the person is asked
            // about saving doesn't change the answer.
            if (auto const preload = keep->Preload; preload != nullptr && preload->Ready && seq::SameSequencePath(preload->Path, entry.Path))
            {
                // Only while the file is as it was when it was read.
                std::filesystem::file_time_type writtenAt{};
                auto there{ false };
                auto const path = entry.Path;

                co_await ::midisequencer::RunOnBackgroundAsync([&]()
                {
                    std::error_code error{};
                    writtenAt = std::filesystem::last_write_time(std::filesystem::path{ path }, error);
                    there = !error;
                });

                if (!target->Resolve(*this)) { co_return; }

                if (there && writtenAt == preload->WrittenAt && keep->Preload == preload)
                {
                    ahead = preload;
                }
                else if (keep->Preload == preload)
                {
                    keep->Preload.reset();
                }
            }

            if (ahead == nullptr)
            {
                auto read{ false };
                auto const path = entry.Path;

                co_await ::midisequencer::RunOnBackgroundAsync([&]()
                {
                    read = ReadSongFile(path, doc, result);
                });

                if (!target->Resolve(*this))
                {
                    co_return;
                }

                if (!read)
                {
                    ShowMessage(res::FormatString(L"SetlistSongOpenFailedFormat", name));
                    co_return;
                }

                if (!result.Succeeded())
                {
                    SwitchSong(seq::SongSource::Setlist, {}, path, result);
                    co_return;
                }
            }

            // The sequence open now is saved, or the person says not to, or nothing happens.
            auto const savedBefore = m_savedAt;

            if (!co_await KeepWorkBeforeSwitchAsync(target) || !target->Resolve(*this))
            {
                co_return;
            }

            auto const keptVersion = m_version;

            // Play pressed while the window asked: the song waits for Stop again.
            if (m_engine != nullptr && m_engine->IsPlaying())
            {
                switching.reset();
                GoToSetlistEntry(target);
                co_return;
            }

            // What a performance being recorded still has goes in with the song it was played on.
            DrainPerformance();

            if (m_savedAt != savedBefore && !m_path.empty() && seq::SameSequencePath(m_path, entry.Path))
            {
                // A save wrote the song asked for while the person was asked, so its file isn't as
                // it was read. What was written is this version's own format. When nothing was
                // written, what was read is what opens.
                if (keep->Preload == ahead)
                {
                    keep->Preload.reset();
                }

                ahead.reset();
                auto read{ false };
                auto const path = entry.Path;

                co_await ::midisequencer::RunOnBackgroundAsync([&]()
                {
                    read = ReadSongFile(path, doc, result);
                });

                if (!target->Resolve(*this))
                {
                    co_return;
                }

                if (!read)
                {
                    ShowMessage(res::FormatString(L"SetlistSongOpenFailedFormat", name));
                    co_return;
                }

                if (!result.Succeeded())
                {
                    SwitchSong(seq::SongSource::Setlist, {}, path, result);
                    co_return;
                }
            }

            if (ahead != nullptr)
            {
                doc = std::move(ahead->Doc);
                result = ahead->Result;

                if (keep->Preload == ahead)
                {
                    keep->Preload.reset();
                }
            }

            if (m_engine != nullptr && m_engine->IsPlaying())
            {
                switching.reset();
                GoToSetlistEntry(target);
                co_return;
            }

            // Edits made while the song was read are kept the same way. Nothing waits between
            // this and opening the song.
            if (!SetlistWindowState::PrepareTransition(*this))
            {
                co_return;
            }
            if (m_version != keptVersion)
            {
                if (!co_await KeepWorkBeforeSwitchAsync(target) || !target->Resolve(*this))
                {
                    co_return;
                }

                if (m_engine != nullptr && m_engine->IsPlaying())
                {
                    switching.reset();
                    GoToSetlistEntry(target);
                    co_return;
                }
            }

            if (!target->Resolve(*this) || !SwitchSong(seq::SongSource::Setlist, std::move(doc), entry.Path, result).IsDone())
            {
                co_return;
            }

            keep->LoadedPath = entry.Path;
            keep->Place = index;
            keep->Waiting.reset();

            // The setlist's tempo for this song, as a live tempo: the file doesn't change.
            m_setlistTempo = entry.BeatsPerMinute;

            if (m_setlistTempo > 0 && m_engine != nullptr)
            {
                m_engine->SetSequence(PlayableSequence());
            }

            ApplySetlistTranspose();
            UpdateDisplays(0);
            UpdateSetlistViews();
            UpdateStageView();

            if (!result.JsonChangedOutside && !result.FromNewerVersion && !result.SkippedItems)
            {
                ShowMessage(res::FormatString(L"SetlistLoadedFormat", index + 1, keep->List.Entries.size(), name));
            }

            switching.reset();
            PreloadSetlistEntryAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open a song from the setlist.")
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::KeepWorkBeforeSwitchAsync(std::shared_ptr<SetlistSwitchTarget const> target)
    {
        auto strong = get_strong();

        try
        {
            // A save writing now finishes first.
            for (int32_t wait = 0; m_saving && wait < 100 && !m_closing; ++wait)
            {
                co_await ::midisequencer::RunOnBackgroundAsync([]() { ::Sleep(50); });
            }

            if (!target->Resolve(*this))
            {
                co_return false;
            }

            if (m_saving)
            {
                ShowMessage(res::GetString(L"SetlistStillSaving"));
                co_return false;
            }

            if (!SetlistWindowState::PrepareTransition(*this))
            {
                co_return false;
            }
            FlushGeneratorText();
            auto const root = target->Resolve(*this);
            if (!root) { co_return false; }
            if (!m_dirty)
            {
                co_return true;
            }

            auto const inPlace = !m_path.empty() && !m_readOnly;

            // A sequence that saves itself as it goes saves the rest now, as closing does.
            if (inPlace && seq::AppSettings::Current().AutoSave())
            {
                co_return co_await WriteSequenceForSwitchAsync(m_path);
            }

            auto const name = m_doc.Name.empty() ? std::wstring{ res::GetString(L"UntitledSequence") } : m_doc.Name;

            controls::ContentDialog dialog{};
            dialog.XamlRoot(root);
            dialog.Title(winrt::box_value(res::FormatString(L"SetlistSaveChangesTitleFormat", name)));
            dialog.Content(winrt::box_value(res::GetString(L"SetlistSaveChangesBody")));
            dialog.PrimaryButtonText(res::GetString(L"SaveChangesSave"));
            dialog.SecondaryButtonText(res::GetString(L"SaveChangesDiscard"));
            dialog.CloseButtonText(res::GetString(L"SaveChangesCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);
            dialog.RequestedTheme(root.Content().as<xaml::FrameworkElement>().ActualTheme());

            xaml::FrameworkElement::Unloaded_revoker hostUnloaded{};
            if (auto const host = root.Content().try_as<xaml::FrameworkElement>())
            {
                hostUnloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
                {
                    try
                    {
                        if (auto const shown = weakDialog.get()) { shown.Hide(); }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss the setlist save prompt after its host unloaded.")
                });
            }

            auto const askedVersion = m_version;
            controls::ContentDialogResult answer{ controls::ContentDialogResult::None };

            try
            {
                answer = co_await dialog.ShowAsync();
                hostUnloaded.revoke();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                if (target->Resolve(*this)) { ShowMessage(res::GetString(L"SetlistCloseDialogFirst")); }
                co_return false;
            }

            if (!target->Resolve(*this))
            {
                co_return false;
            }
            if (!SetlistWindowState::PrepareTransition(*this))
            {
                co_return false;
            }
            if (m_version != askedVersion)
            {
                ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::VersionChanged)));
                co_return false;
            }

            if (answer == controls::ContentDialogResult::Secondary)
            {
                co_return true;
            }

            if (answer != controls::ContentDialogResult::Primary)
            {
                co_return false;
            }

            auto path = m_path;

            // A new sequence, or a file from a newer version, is saved under a name of its own.
            if (!inPlace)
            {
                auto const picked = ShowFileDialogInRoot(root, true, SafeFileName(name) + L".midisequence", {
                    { std::wstring{ res::GetString(L"FileTypeSequence") }, L"*.midisequence" } }, path);

                // The picker reports failures itself; a person canceling it needs no message.
                if (!picked.IsDone() || !target->Resolve(*this))
                {
                    co_return false;
                }
            }

            if (!SetlistWindowState::PrepareTransition(*this))
            {
                co_return false;
            }
            if (m_version != askedVersion)
            {
                ShowMessage(res::GetString(seq::StaleMessageKey(seq::StaleReason::VersionChanged)));
                co_return false;
            }
            if (!target->Resolve(*this)) { co_return false; }
            co_return co_await WriteSequenceForSwitchAsync(path);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        co_return false;
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::WriteSequenceForSwitchAsync(std::wstring path)
    {
        auto strong = get_strong();
        auto const document = m_document.Id();

        try
        {
            if (m_saving)
            {
                co_return false;
            }

            if (m_doc.Name.empty())
            {
                m_doc.Name = FileStem(path);
            }

            StampProvenance();

            // Edits made while it writes are written too, a few times at most.
            for (int32_t pass = 0; pass < 3; ++pass)
            {
                auto const version = m_version;
                auto const snapshot = seq::SnapshotSequenceFile(m_doc);
                auto const protectedOriginal = m_readOnly ? m_path : std::wstring{};
                auto saved{ false };
                bool converted{};

                m_saving = true;
                auto writing = wil::scope_exit([this]() noexcept { m_saving = false; });
                co_await ::midisequencer::RunOnBackgroundAsync([&]() { saved = seq::SaveSequenceFile(path, snapshot, converted, protectedOriginal); });
                writing.reset();

                if (m_closing || document != m_document.Id())
                {
                    FinishPendingSaveAfterWrite(document, saved);
                    CloseIfAsked();
                    co_return false;
                }

                if (!saved)
                {
                    ShowMessage(res::FormatString(!protectedOriginal.empty() && seq::SameSequencePath(path, protectedOriginal) ?
                        L"SequenceSaveNewerOriginal" : L"SaveFailedFormat", FileStem(path)));
                    RunPendingSave();
                    CloseIfAsked();
                    co_return false;
                }

                if (converted) { ShowMessage(res::GetString(L"SequencePackConverted")); }
                auto prepared = PrepareSongTransition();
                if (!prepared.IsDone())
                {
                    ReportShellDialogResult(prepared);
                    CompleteWindowCloseRequest(prepared);
                    CompletePendingSave(std::move(prepared));
                    co_return false;
                }

                m_path = path;
                m_readOnly = false;
                m_closeSaveFailed = false;
                m_savedAt = std::chrono::system_clock::now();
                m_autosaved = false;
                m_dirty = version != m_version;

                if (!m_dirty)
                {
                    break;
                }
            }

            UpdateTitle();
            UpdateSavedState();
            RememberRecentSequence(path);

            auto const closeRequested = m_closeRequested;
            auto const pendingFinished = FinishPendingSaveAfterWrite(document, true);

            // Closing the window while it wrote wins over the switch, as it would over a save.
            if (closeRequested || m_closeRequested)
            {
                CloseIfAsked();
                co_return false;
            }

            co_return pendingFinished && !m_saving && !m_closing && document == m_document.Id() && !m_dirty;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        RunPendingSave();
        CloseIfAsked();
        co_return false;
    }

    // ---------------------------------------------------------------- reading ahead

    winrt::fire_and_forget MainWindow::PreloadSetlistEntryAsync()
    {
        auto strong = get_strong();
        auto const keep = m_setlist;

        try
        {
            if (keep == nullptr || !keep->Active || m_closing)
            {
                co_return;
            }

            // The song waiting for Stop, or the one Next opens.
            auto const target = keep->Waiting ? keep->WaitingIndex() : seq::SetlistStep(keep->List, SetlistPlace(), true);

            if (!target.has_value() || *target >= keep->List.Entries.size())
            {
                keep->Preload.reset();
                co_return;
            }

            auto const path = keep->List.Entries[*target].Path;

            if (OnNetworkShare(path))
            {
                keep->Preload.reset();
                ++keep->PreloadGeneration;
                co_return;
            }

            if (keep->Preload != nullptr && seq::SameSequencePath(keep->Preload->Path, path))
            {
                co_return;
            }

            auto const generation = ++keep->PreloadGeneration;
            auto const preload = std::make_shared<SetlistWindowState::Preloaded>();
            preload->Path = path;
            keep->Preload = preload;

            seq::Sequence doc{};
            seq::SequenceReadResult result{};
            std::filesystem::file_time_type writtenAt{};
            auto read{ false };

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                std::error_code error{};
                writtenAt = std::filesystem::last_write_time(std::filesystem::path{ path }, error);

                if (error)
                {
                    return;
                }

                // A file from a newer version reads as not succeeding, so nothing is kept for it and
                // nothing is said until the song is asked for.
                auto const parsed = seq::ReadSequenceFile(path, MaximumSequenceBytes, doc);

                if (!parsed.has_value())
                {
                    return;
                }

                result = *parsed;
                read = true;
            });

            // Another song was asked for, or the setlist went, while this one was read.
            if (m_closing || generation != keep->PreloadGeneration || keep->Preload != preload)
            {
                co_return;
            }

            if (!read || !result.Succeeded())
            {
                // Opening it says why, when it's asked for.
                keep->Preload.reset();
                co_return;
            }

            preload->Doc = std::move(doc);
            preload->Result = result;
            preload->WrittenAt = writtenAt;
            preload->Ready = true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the setlist's next song ahead of time.")
    }

    // ---------------------------------------------------------------- with the transport

    void MainWindow::ApplySetlistTranspose() noexcept
    {
        try
        {
            if (m_engine == nullptr || m_engine->IsPlaying() || !PlaysSetlistSong())
            {
                return;
            }

            auto const place = SetlistPlace();

            if (!place.has_value())
            {
                return;
            }

            auto const amount = m_setlist->List.Entries[*place].Transpose;

            if (amount != m_engine->TransposeAmount())
            {
                // While stopped, the amount the next Play starts with.
                m_engine->SetTransposeAmount(0, amount, true);
                UpdateLiveTransposeButton();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set the setlist's transpose.")
    }

    void MainWindow::SetlistTransportChanged() noexcept
    {
        try
        {
            if (m_setlist == nullptr)
            {
                return;
            }

            auto& state = *m_setlist;
            auto const playing = m_engine != nullptr && m_engine->IsPlaying();
            auto const stopped = state.WasPlaying && !playing;
            state.WasPlaying = playing;

            // Stop goes back to no transpose; a song from the setlist goes back to its own.
            if (stopped)
            {
                ApplySetlistTranspose();
            }

            // A song waiting opens once the music isn't playing, however it stopped. The switch
            // takes it off the wait as it starts, so this asks once.
            if (!playing && state.Waiting && !state.Switching)
            {
                auto const target = state.Waiting;

                // Not from inside UpdateTransport, which much of the window calls.
                if (!DispatcherQueue().TryEnqueue([weak = get_weak(), target]()
                {
                    if (auto strong = weak.get(); strong != nullptr && strong->m_setlist != nullptr && strong->m_setlist->Waiting == target &&
                        !(strong->m_engine != nullptr && strong->m_engine->IsPlaying()))
                    {
                        strong->SwitchToSetlistEntryAsync(target);
                    }
                }))
                {
                    LOG_HR(E_ABORT);
                }
            }

            UpdateSetlistViews();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to follow the transport for the setlist.")
    }

    _Use_decl_annotations_
    void MainWindow::SetlistStopAtSongEndIfDue(int64_t previous) noexcept
    {
        try
        {
            // The same end of the song as Stop at the end of the song, whatever that setting says.
            if (m_setlist == nullptr || !m_setlist->Waiting || !m_setlist->WaitForSongEnd ||
                m_engine == nullptr || !m_engine->IsPlaying() || m_engine->IsFollowing() || m_recording || m_slotTake.has_value())
            {
                return;
            }

            auto const launched = std::any_of(m_launchViews.begin(), m_launchViews.end(), [](auto const& entry)
            {
                return entry.second.Mode != seq::TrackPlayMode::Timeline;
            });

            auto const end = seq::SequenceEndTick(m_doc);

            if (launched || end <= 0 || previous >= end || m_position < end)
            {
                return;
            }

            if (LoopToggle().IsChecked().GetBoolean() && m_loopEnd > m_loopStart && previous < m_loopEnd)
            {
                return;
            }

            auto const waiting = m_setlist->Waiting;
            if (!waiting->Resolve(*this))
            {
                if (m_setlist && m_setlist->Waiting == waiting)
                {
                    m_setlist->Waiting.reset();
                    UpdateSetlistViews();
                }
                return;
            }
            Stop();
            SetPosition(end);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop at the end of the song for the setlist.")
    }

    // ---------------------------------------------------------------- what shows

    void MainWindow::UpdateSetlistViews() noexcept
    {
        try
        {
            auto const active = m_setlist != nullptr && m_setlist->Active;
            SetShown(SetlistBar(), active);

            if (m_setlist != nullptr && m_setlist->StageCard != nullptr)
            {
                SetShown(m_setlist->StageCard, active);
            }

            if (!active)
            {
                return;
            }

            auto const& state = *m_setlist;
            auto const& entries = state.List.Entries;
            auto const place = SetlistPlace();
            auto const waiting = state.WaitingIndex();
            auto const from = waiting.has_value() ? waiting : place;
            auto const canGoBack = seq::SetlistStep(state.List, from, false).has_value();
            auto const canGoOn = seq::SetlistStep(state.List, from, true).has_value();
            auto const setlistName = state.List.Name.empty() ? std::wstring{ res::GetString(L"UntitledSetlist") } : state.List.Name;

            winrt::hstring text{};

            if (waiting.has_value() && *waiting < entries.size())
            {
                text = res::FormatString(state.WaitForSongEnd ? L"SetlistBarWaitingEndFormat" : L"SetlistBarWaitingFormat", FileStem(entries[*waiting].Path));
            }
            else if (place.has_value())
            {
                text = res::FormatString(L"SetlistBarFormat", *place + 1, entries.size(), FileStem(entries[*place].Path));
            }
            else
            {
                text = res::FormatString(L"SetlistBarNotStartedFormat", setlistName);
            }

            SetText(SetlistBarText(), text);
            auto const tip = res::FormatString(L"SetlistBarTipFormat", setlistName, text);
            automation::AutomationProperties::SetName(SetlistBarButton(), tip);
            controls::ToolTipService::SetToolTip(SetlistBarButton(), winrt::box_value(tip));

            SetlistPreviousButton().IsEnabled(canGoBack);
            SetlistNextButton().IsEnabled(canGoOn);

            if (state.StageCard == nullptr)
            {
                return;
            }

            SetText(state.StagePlace, place.has_value()
                ? res::FormatString(L"StageSetlistPlaceFormat", *place + 1, entries.size())
                : res::GetString(L"StageSetlistNotStarted"));
            SetText(state.StageSong, place.has_value() ? winrt::hstring{ FileStem(entries[*place].Path) } : winrt::hstring{ setlistName });

            winrt::hstring coming{};

            if (waiting.has_value() && *waiting < entries.size())
            {
                coming = res::FormatString(state.WaitForSongEnd ? L"StageSetlistWaitingEndFormat" : L"StageSetlistWaitingFormat", FileStem(entries[*waiting].Path));
            }
            else if (auto const next = seq::SetlistStep(state.List, place, true); next.has_value())
            {
                coming = res::FormatString(L"StageSetlistNextFormat", FileStem(entries[*next].Path));
            }
            else
            {
                coming = res::GetString(L"StageSetlistLast");
            }

            SetText(state.StageComing, coming);
            state.StagePrevious.IsEnabled(canGoBack);
            state.StageNext.IsEnabled(canGoOn);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the setlist.")
    }

    void MainWindow::FillStageSetlist()
    {
        auto const side = StageSidePanel();
        auto& state = SetlistState();
        auto weak = get_weak();

        controls::StackPanel panel{};
        panel.Spacing(6);

        controls::TextBlock caption{};
        caption.Text(res::GetString(L"StageSetlistName"));
        caption.FontSize(18);
        automation::AutomationProperties::SetAccessibilityView(caption, automation::Peers::AccessibilityView::Raw);
        panel.Children().Append(caption);

        state.StagePlace = controls::TextBlock{};
        state.StagePlace.FontSize(18);
        panel.Children().Append(state.StagePlace);

        state.StageSong = controls::TextBlock{};
        state.StageSong.FontSize(28);
        state.StageSong.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        state.StageSong.TextWrapping(xaml::TextWrapping::Wrap);
        panel.Children().Append(state.StageSong);

        state.StageComing = controls::TextBlock{};
        state.StageComing.FontSize(18);
        state.StageComing.TextWrapping(xaml::TextWrapping::Wrap);
        midiapp::MakeLiveStatusRegion(state.StageComing);
        panel.Children().Append(state.StageComing);

        controls::Grid buttons{};
        buttons.ColumnSpacing(8);

        for (int32_t i = 0; i < 2; ++i)
        {
            controls::ColumnDefinition column{};
            column.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
            buttons.ColumnDefinitions().Append(column);
        }

        auto const bigButton = [](controls::Button const& button, wchar_t const* textKey, wchar_t const* tipKey)
        {
            button.Content(winrt::box_value(res::GetString(textKey)));
            button.MinHeight(56);
            button.MinWidth(64);
            button.FontSize(18);
            button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            Describe(button, res::GetString(tipKey), res::GetString(tipKey));
        };

        state.StagePrevious = controls::Button{};
        bigButton(state.StagePrevious, L"StageSetlistPrevious", L"SetlistPreviousTip");
        state.StagePrevious.Click([weak](auto const& sender, auto const& args)
        {
            if (auto window = weak.get()) { window->OnSetlistPreviousClick(sender, args); }
        });
        buttons.Children().Append(state.StagePrevious);

        state.StageNext = controls::Button{};
        bigButton(state.StageNext, L"StageSetlistNext", L"SetlistNextTip");
        controls::Grid::SetColumn(state.StageNext, 1);
        state.StageNext.Click([weak](auto const& sender, auto const& args)
        {
            if (auto window = weak.get()) { window->OnSetlistNextClick(sender, args); }
        });
        buttons.Children().Append(state.StageNext);

        panel.Children().Append(buttons);

        controls::Border card{};
        card.Padding(xaml::Thickness{ 16, 12, 16, 12 });
        card.CornerRadius(xaml::CornerRadius{ 8, 8, 8, 8 });
        card.BorderThickness(xaml::Thickness{ 1, 1, 1, 1 });
        card.BorderBrush(BrushFor(m_palette.Divider));
        card.Child(panel);
        automation::AutomationProperties::SetName(card, res::GetString(L"StageSetlistName"));
        state.StageCard = card;

        // The set comes first: it's what a performer looks for between songs.
        side.Children().InsertAt(0, card);
        UpdateSetlistViews();
        UpdateStageSlots();
    }

    // ---------------------------------------------------------------- the bar's menu

    _Use_decl_annotations_
    void MainWindow::OnSetlistBarClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
    {
        try
        {
            auto const anchor = sender.try_as<xaml::FrameworkElement>();

            if (anchor == nullptr || m_setlist == nullptr)
            {
                return;
            }

            auto const origin = SetlistDialogState::Capture(*this, anchor.XamlRoot());
            if (!origin->Resolve(*this)) { return; }
            auto const getWindow = [weak = get_weak(), origin]() -> winrt::com_ptr<MainWindow>
            {
                auto window = weak.get();
                return window && origin->Resolve(*window.get()) ? window : nullptr;
            };
            controls::MenuFlyout menu{};

            controls::MenuFlyoutItem edit{};
            edit.Text(res::GetString(L"SetlistMenuEdit"));
            edit.Click([getWindow, origin](auto&&, auto&&)
            {
                try { if (auto strong = getWindow()) { strong->ShowSetlistDialog(origin); } }
                MIDIAPP_CATCH_AND_LOG(L"Unable to edit the setlist from its bar.")
            });
            menu.Items().Append(edit);

            if (m_setlist->Waiting)
            {
                menu.Items().Append(controls::MenuFlyoutSeparator{});

                controls::ToggleMenuFlyoutItem atEnd{};
                atEnd.Text(res::GetString(L"SetlistMenuAtSongEnd"));
                atEnd.IsChecked(m_setlist->WaitForSongEnd);
                atEnd.Click([getWindow](foundation::IInspectable const& item, auto&&)
                {
                    try
                    {
                        auto strong = getWindow();
                        auto const toggle = item.try_as<controls::ToggleMenuFlyoutItem>();

                        if (strong != nullptr && toggle != nullptr && strong->m_setlist != nullptr)
                        {
                            strong->m_setlist->WaitForSongEnd = toggle.IsChecked();
                            strong->UpdateSetlistViews();
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to change when the next song opens.")
                });
                menu.Items().Append(atEnd);

                controls::MenuFlyoutItem cancel{};
                cancel.Text(res::GetString(L"SetlistMenuCancel"));
                cancel.Click([getWindow](auto&&, auto&&)
                {
                    try
                    {
                        if (auto strong = getWindow())
                        {
                            strong->m_setlist->Waiting.reset();
                            strong->ShowMessage(res::GetString(L"SetlistSwitchCanceled"));
                            strong->UpdateSetlistViews();
                            strong->PreloadSetlistEntryAsync();
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to cancel the queued setlist song.")
                });
                menu.Items().Append(cancel);
            }

            menu.Items().Append(controls::MenuFlyoutSeparator{});

            controls::MenuFlyoutItem close{};
            close.Text(res::GetString(L"SetlistMenuClose"));
            close.Click([getWindow](auto&&, auto&&)
            {
                try
                {
                    auto strong = getWindow();

                    if (strong == nullptr || strong->m_setlist == nullptr)
                    {
                        return;
                    }

                    // A setlist with a file keeps its changes there.
                    if (strong->m_setlist->Dirty && !strong->m_setlist->Path.empty())
                    {
                        strong->SaveSetlistAsync(strong->m_setlist->Path);
                    }

                    // The song playing keeps its tempo and transpose until another opens.
                    auto& state = *strong->m_setlist;
                    state.Active = false;
                    state.List = seq::Setlist{};
                    state.Path.clear();
                    state.Dirty = false;
                    state.Waiting.reset();
                    state.Place.reset();
                    state.Preload.reset();
                    ++state.PreloadGeneration;
                    ++state.Identity;
                    strong->UpdateSetlistViews();
                    strong->UpdateStageSlots();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to close the setlist.")
            });
            menu.Items().Append(close);

            menu.ShowAt(anchor);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the setlist's menu.")
    }

    // ---------------------------------------------------------------- files

    _Use_decl_annotations_
    std::vector<seq::RecentSequence> MainWindow::EditRecentSetlists(std::function<void(std::vector<seq::RecentSequence>&)> const& edit) noexcept
    {
        try
        {
            wil::unique_handle mutex{ ::CreateMutexW(nullptr, FALSE, RecentSetlistsMutexName) };
            auto owned{ false };

            if (mutex)
            {
                auto const wait = ::WaitForSingleObject(mutex.get(), RecentSetlistsWaitMilliseconds);
                owned = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
            }

            auto const release = wil::scope_exit([&]()
            {
                if (owned)
                {
                    ::ReleaseMutex(mutex.get());
                }
            });

            auto& settings = seq::AppSettings::Current();
            auto list = seq::ReadRecentSequences(settings.RecentSetlistsText());

            if (edit)
            {
                edit(list);
                settings.RecentSetlistsText(seq::WriteRecentSequences(list));
            }

            return list;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return {};
        }
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::OpenSetlistFileAsync(std::wstring path, std::shared_ptr<SetlistDialogState> origin)
    {
        auto strong = get_strong();

        try
        {
            if (origin->Closed || !origin->Resolve(*this)) { co_return false; }
            auto const keep = m_setlist;
            auto const identity = origin->Identity;
            auto const request = ++origin->OpenRequest;
            auto const current = [&]() { return !origin->Closed && origin->OpenRequest == request && origin->Identity == identity && origin->Resolve(*this); };

            // Changes to the setlist open now stay in its file.
            if (keep->Dirty && !keep->Path.empty())
            {
                if (!co_await SaveSetlistAsync(keep->Path) || !current()) { co_return false; }
                if (keep->Dirty)
                {
                    auto result = seq::CommandCanceled(seq::CanceledReason::Superseded);
                    ReportShellDialogResult(result);
                    co_return false;
                }
            }

            auto const before = keep->List;
            auto const beforePath = keep->Path;
            seq::Setlist list{};
            seq::SetlistReadResult result{};
            auto read{ false };
            auto const folder = FolderOf(path);

            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                auto file = midiapp::ReadFileBytes(path, seq::MaximumSetlistFileBytes);

                if (!file.Succeeded())
                {
                    return;
                }

                result = seq::ReadSetlistJson(TextFromBytes(file.Bytes), folder, list);
                read = true;
            });

            if (!current()) { co_return false; }
            if (before != keep->List || beforePath != keep->Path)
            {
                auto changed = seq::CommandCanceled(seq::CanceledReason::Superseded);
                ReportShellDialogResult(changed);
                co_return false;
            }

            if (!read)
            {
                ShowMessage(res::FormatString(L"SetlistOpenFailedFormat", FileStem(path)));
                co_return false;
            }

            if (!result.Succeeded())
            {
                ShowMessage(res::FormatString(L"SetlistNotASetlistFormat", FileStem(path)));
                co_return false;
            }

            if (list.Name.empty())
            {
                list.Name = FileStem(path);
            }

            auto& now = SetlistState();
            now.List = std::move(list);
            now.Path = path;
            now.Dirty = false;
            now.Active = true;
            now.Waiting.reset();
            now.Preload.reset();
            ++now.PreloadGeneration;
            ++now.Identity;
            origin->Identity = now.Identity;

            // The sequence open now may be one of its songs; it's only the place, not the song's
            // transpose or tempo, until the song is opened from the setlist.
            now.Place = seq::SetlistPositionOf(now.List, m_path, std::nullopt);

            if (!PlaysSetlistSong())
            {
                now.LoadedPath.clear();
            }

            EditRecentSetlists([&path](std::vector<seq::RecentSequence>& recent)
            {
                seq::RememberSequence(recent, path, Now());
            });

            if (result.SkippedEntries > 0)
            {
                ShowMessage(res::FormatString(L"SetlistSkippedFormat", result.SkippedEntries));
            }

            UpdateSetlistViews();
            UpdateStageSlots();

            // The person chose this setlist, so the song Next opens can be read now.
            PreloadSetlistEntryAsync();
            co_return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        co_return false;
    }

    _Use_decl_annotations_
    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::SaveSetlistAsync(std::wstring path, std::shared_ptr<seq::CommandResult> failure)
    {
        auto strong = get_strong();
        auto const keep = m_setlist;

        try
        {
            if (!keep || path.empty())
            {
                MIDIAPP_LOG_WARNING(L"No setlist or destination was supplied for the write.");
                co_return false;
            }

            if (keep->List.Name.empty())
            {
                keep->List.Name = FileStem(path);
            }

            auto const text = seq::ToUtf8(seq::WriteSetlistJson(keep->List, FolderOf(path)));
            auto const written = keep->List;
            auto const identity = keep->Identity;
            auto saved{ false };

            co_await ::midisequencer::RunOnBackgroundAsync([&]() { saved = midiapp::WriteFileBytes(path, text.data(), text.size()).Succeeded(); });

            if (!saved)
            {
                if (!m_closing)
                {
                    ShowMessage(res::FormatString(L"SetlistSaveFailedFormat", FileStem(path)));
                    if (failure) { failure->MessageShown = true; }
                }
                co_return false;
            }

            EditRecentSetlists([&path](std::vector<seq::RecentSequence>& recent)
            {
                seq::RememberSequence(recent, path, Now());
            });

            // Another setlist took its place while it wrote: that one keeps its own file.
            if (keep != m_setlist || keep->Identity != identity)
            {
                co_return true;
            }

            keep->Path = path;

            // Changes made while it wrote still need saving.
            keep->Dirty = !(written == keep->List);

            UpdateSetlistViews();
            co_return true;
        }
        catch (winrt::hresult_canceled const&)
        {
            MIDIAPP_LOG_INFO(L"Saving the setlist was canceled.");
            if (failure)
            {
                *failure = seq::CommandCanceled(m_closing ? seq::CanceledReason::Closing : seq::CanceledReason::Person);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        co_return false;
    }

    // ---------------------------------------------------------------- File > Setlist…

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ShowSetlistDialog(std::shared_ptr<SetlistDialogState> dialogState)
    {
        auto strong = get_strong();

        // A command gets one answer on every way out: the reason kept below or by Resolve, or a
        // failure if something threw first.
        auto const answer = wil::scope_exit([this, dialogState]() noexcept
        {
            try
            {
                if (dialogState && dialogState->Complete)
                {
                    dialogState->Complete(dialogState->Outcome.value_or(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The setlist editor stopped without an answer.")));
                }
            }
            CATCH_LOG()
        });

        try
        {
            if (!dialogState->Resolve(*this)) { co_return; }
            auto const keep = m_setlist;
            if (auto other = keep->Editor.lock(); other && !other->Closed && other->Resolve(*this))
            {
                ShowMessage(res::GetString(L"SetlistCloseDialogFirst"));
                auto busy = seq::CommandNotAvailable(L"SetlistCloseDialogFirst");
                busy.MessageShown = true;
                dialogState->Settle(std::move(busy));
                co_return;
            }
            keep->Editor = dialogState;
            auto const close = wil::scope_exit([dialogState]() noexcept { dialogState->Closed = true; });

            // The songs' files that aren't there now. A network drive can be slow to answer.
            std::vector<std::wstring> paths{};

            for (auto const& entry : keep->List.Entries)
            {
                if (!OnNetworkShare(entry.Path))
                {
                    paths.push_back(entry.Path);
                }
            }

            std::set<std::wstring> missing{};

            co_await ::midisequencer::RunOnBackgroundAsync([&paths, &missing]()
            {
                for (auto const& path : paths)
                {
                    std::error_code error{};

                    if (!std::filesystem::is_regular_file(std::filesystem::path{ path }, error))
                    {
                        missing.insert(path);
                    }
                }
            });

            auto const root = dialogState->Resolve(*this);
            if (!root)
            {
                co_return;
            }

            dialogState->Missing = std::move(missing);

            // What the song playing now starts with, to see whether it changes.
            auto const placeBefore = SetlistPlace();
            std::optional<seq::SetlistEntry> entryBefore{};

            if (placeBefore.has_value() && PlaysSetlistSong())
            {
                entryBefore = keep->List.Entries[*placeBefore];
            }

            auto const secondary = BrushFor(m_palette.Text2);
            auto const tertiary = BrushFor(m_palette.Text3);
            auto const accent = BrushFor(m_palette.Accent);
            auto const warning = ThemeBrush(L"SeqWarnTextBrush");
            auto const subtle = RootGrid().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>();
            auto const small = RootGrid().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>();

            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Width(SetlistDialogWidth);

            // ---- the file
            controls::StackPanel files{};
            files.Orientation(controls::Orientation::Horizontal);
            files.Spacing(6);

            auto const fileButton = [&small](wchar_t const* key)
            {
                controls::Button button{};
                button.Style(small);
                button.Content(winrt::box_value(res::GetString(key)));
                return button;
            };

            auto const newButton = fileButton(L"SetlistNew");
            auto const openButton = fileButton(L"SetlistOpen");
            auto const saveButton = fileButton(L"SetlistSave");
            auto const saveAsButton = fileButton(L"SetlistSaveAs");

            controls::DropDownButton recentButton{};
            recentButton.Style(small);
            recentButton.Content(winrt::box_value(res::GetString(L"SetlistRecent")));
            controls::MenuFlyout recentMenu{};
            recentButton.Flyout(recentMenu);

            files.Children().Append(newButton);
            files.Children().Append(openButton);
            files.Children().Append(recentButton);
            files.Children().Append(saveButton);
            files.Children().Append(saveAsButton);
            panel.Children().Append(files);

            // ---- the name
            controls::TextBox name{};
            name.Header(winrt::box_value(res::GetString(L"SetlistNameHeader")));
            name.PlaceholderText(res::GetString(L"SetlistNamePlaceholder"));
            name.MaxLength(static_cast<int32_t>(seq::MaximumSetlistNameLength));
            panel.Children().Append(name);

            // ---- the songs
            controls::Grid headings{};
            headings.ColumnSpacing(4);
            auto const columns = { xaml::GridLength{ 32, xaml::GridUnitType::Pixel }, xaml::GridLength{ 1, xaml::GridUnitType::Star },
                xaml::GridLength{ 112, xaml::GridUnitType::Pixel }, xaml::GridLength{ 112, xaml::GridUnitType::Pixel }, xaml::GridLength{ 140, xaml::GridUnitType::Pixel } };

            for (auto const width : columns)
            {
                controls::ColumnDefinition column{};
                column.Width(width);
                headings.ColumnDefinitions().Append(column);
            }

            int32_t headingColumn{ 1 };

            for (auto const key : { L"SetlistColumnSong", L"SetlistColumnTranspose", L"SetlistColumnTempo" })
            {
                controls::TextBlock heading{};
                heading.Text(res::GetString(key));
                heading.FontSize(12);
                heading.Foreground(secondary);
                automation::AutomationProperties::SetAccessibilityView(heading, automation::Peers::AccessibilityView::Raw);
                PlaceIn(headings, heading, headingColumn++);
            }

            panel.Children().Append(headings);

            controls::StackPanel rows{};
            rows.Spacing(2);

            controls::ScrollViewer scroller{};
            scroller.Content(rows);
            scroller.MaxHeight(400);
            scroller.Padding(xaml::Thickness{ 0, 0, 14, 0 });
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
            panel.Children().Append(scroller);

            controls::StackPanel adds{};
            adds.Orientation(controls::Orientation::Horizontal);
            adds.Spacing(6);
            auto const addFiles = fileButton(L"SetlistAddSequences");
            auto const addCurrent = fileButton(L"SetlistAddCurrent");
            adds.Children().Append(addFiles);
            adds.Children().Append(addCurrent);
            panel.Children().Append(adds);

            controls::CheckBox atEnd{};
            atEnd.Content(winrt::box_value(res::GetString(L"SetlistSwitchAtSongEnd")));
            controls::ToolTipService::SetToolTip(atEnd, winrt::box_value(res::GetString(L"SetlistSwitchAtSongEndTip")));
            panel.Children().Append(atEnd);

            panel.Children().Append(Note(res::GetString(L"SetlistHelp"), tertiary));

            auto const note = Note(L"", warning);
            note.Visibility(xaml::Visibility::Collapsed);
            panel.Children().Append(note);

            controls::ContentDialog dialog{};
            dialog.XamlRoot(root);
            dialog.Title(winrt::box_value(res::GetString(L"SetlistDialogTitle")));
            dialog.Content(panel);
            dialog.Resources().Insert(winrt::box_value(L"ContentDialogMaxWidth"), winrt::box_value(SetlistDialogWidth + 80.0));
            dialog.CloseButtonText(res::GetString(L"DialogClose"));
            dialog.DefaultButton(controls::ContentDialogButton::None);
            auto const host = root.Content().as<xaml::FrameworkElement>();
            dialog.RequestedTheme(host.ActualTheme());

            auto const getWindow = [weak = get_weak(), dialogState]() -> winrt::com_ptr<MainWindow>
            {
                auto window = weak.get();
                return window && !dialogState->Closed && dialogState->Resolve(*window.get()) ? window : nullptr;
            };
            auto const weakState = std::weak_ptr{ dialogState };
            auto const weakNote = winrt::make_weak(note);
            auto const rebuild = std::make_shared<std::function<void()>>();
            auto const weakRebuild = std::weak_ptr<std::function<void()>>{ rebuild };

            // A message under the list, or none.
            auto const say = [weakNote](winrt::hstring const& text)
            {
                if (auto const block = weakNote.get())
                {
                    block.Text(text);
                    block.Visibility(text.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                }
            };

            // A change to the list: kept, and shown in the bar and the stage view.
            auto const changed = [getWindow]()
            {
                if (auto const window = getWindow())
                {
                    window->m_setlist->Dirty = true;
                    window->m_setlist->Active = true;
                    window->UpdateSetlistViews();
                    window->UpdateStageSlots();
                }
            };

            // The order changed: a song waiting has another place now, so it doesn't wait.
            auto const reordered = [getWindow]()
            {
                if (auto const window = getWindow())
                {
                    auto& state = *window->m_setlist;
                    state.Waiting.reset();
                    state.Place = state.LoadedPath.empty() ? std::nullopt : seq::SetlistPositionOf(state.List, state.LoadedPath, std::nullopt);
                }
            };

            *rebuild = [getWindow, weakState, weakRows = winrt::make_weak(rows), weakName = winrt::make_weak(name), weakAtEnd = winrt::make_weak(atEnd),
                weakRebuild, secondary, tertiary, accent, warning, subtle, changed, reordered, say]()
            {
                try
                {
                    auto const window = getWindow();
                    auto const current = weakState.lock();
                    auto const host = weakRows.get();

                    if (!window || !current || !host || window->m_setlist == nullptr)
                    {
                        return;
                    }

                    auto& state = *window->m_setlist;

                    if (auto const box = weakName.get(); box != nullptr && box.Text() != state.List.Name)
                    {
                        box.Text(winrt::hstring{ state.List.Name });
                    }

                    if (auto const check = weakAtEnd.get(); check != nullptr && IsChecked(check) != state.List.SwitchAtSongEnd)
                    {
                        check.IsChecked(state.List.SwitchAtSongEnd);
                    }

                    host.Children().Clear();

                    auto const place = window->SetlistPlace();
                    auto const count = state.List.Entries.size();

                    for (size_t index = 0; index < count; ++index)
                    {
                        auto const& entry = state.List.Entries[index];
                        auto const path = entry.Path;
                        auto const song = FileStem(path);
                        auto const missingFile = current->Missing.contains(path);
                        auto const isPlace = place.has_value() && *place == index;
                        auto const isWaiting = state.WaitingIndex() == index;

                        controls::Grid row{};
                        row.ColumnSpacing(4);

                        for (auto const width : { xaml::GridLength{ 32, xaml::GridUnitType::Pixel }, xaml::GridLength{ 1, xaml::GridUnitType::Star },
                            xaml::GridLength{ 112, xaml::GridUnitType::Pixel }, xaml::GridLength{ 112, xaml::GridUnitType::Pixel },
                            xaml::GridLength{ 32, xaml::GridUnitType::Pixel }, xaml::GridLength{ 32, xaml::GridUnitType::Pixel },
                            xaml::GridLength{ 32, xaml::GridUnitType::Pixel }, xaml::GridLength{ 32, xaml::GridUnitType::Pixel } })
                        {
                            controls::ColumnDefinition column{};
                            column.Width(width);
                            row.ColumnDefinitions().Append(column);
                        }

                        // ---- its place, in the accent color for the song open now
                        controls::TextBlock number{};
                        number.Text(winrt::hstring{ std::to_wstring(index + 1) });
                        number.FontSize(13);
                        number.VerticalAlignment(xaml::VerticalAlignment::Center);
                        number.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                        if (isPlace)
                        {
                            number.Foreground(accent);
                            number.FontWeight(winrt::Microsoft::UI::Text::FontWeights::Bold());
                        }

                        automation::AutomationProperties::SetAccessibilityView(number, automation::Peers::AccessibilityView::Raw);
                        PlaceIn(row, number, 0);

                        // ---- the song
                        controls::StackPanel words{};
                        words.VerticalAlignment(xaml::VerticalAlignment::Center);

                        controls::TextBlock title{};
                        title.Text(winrt::hstring{ song });
                        title.FontSize(13);
                        title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                        title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                        words.Children().Append(title);

                        controls::TextBlock where{};
                        auto const folder = FolderOf(path);
                        where.Text(missingFile ? res::FormatString(L"SetlistMissingFormat", folder)
                            : isWaiting ? res::FormatString(L"SetlistRowWaitingFormat", folder)
                            : isPlace ? res::FormatString(L"SetlistRowOpenFormat", folder)
                            : winrt::hstring{ folder });
                        where.FontSize(11);
                        where.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                        where.Foreground(missingFile ? warning : tertiary);
                        words.Children().Append(where);

                        controls::ToolTipService::SetToolTip(words, winrt::box_value(winrt::hstring{ path }));
                        PlaceIn(row, words, 1);

                        // ---- the transpose it starts with
                        controls::NumberBox transpose{};
                        transpose.Minimum(-seq::MaximumSetlistTranspose);
                        transpose.Maximum(seq::MaximumSetlistTranspose);
                        transpose.SmallChange(1);
                        transpose.LargeChange(12);
                        transpose.SpinButtonPlacementMode(controls::NumberBoxSpinButtonPlacementMode::Compact);
                        transpose.Value(entry.Transpose);
                        transpose.VerticalAlignment(xaml::VerticalAlignment::Center);
                        Describe(transpose, res::FormatString(L"SetlistTransposeNameFormat", song), res::GetString(L"SetlistTransposeTip"));
                        transpose.ValueChanged([getWindow, index, path, identity = state.Identity, changed](controls::NumberBox const& sender, auto&&)
                        {
                            try
                            {
                                auto const window = getWindow();

                                if (!window || window->m_setlist->Identity != identity || index >= window->m_setlist->List.Entries.size())
                                {
                                    return;
                                }

                                auto& target = window->m_setlist->List.Entries[index];

                                if (!seq::SameSequencePath(target.Path, path))
                                {
                                    return;
                                }

                                auto const value = sender.Value();
                                auto const amount = std::isfinite(value) ? static_cast<int32_t>(std::clamp(std::round(value), -48.0, 48.0)) : 0;

                                if (amount != target.Transpose)
                                {
                                    target.Transpose = amount;
                                    changed();
                                }
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to change a setlist song's transpose.")
                        });
                        PlaceIn(row, transpose, 2);

                        // ---- its tempo, or the song's own when empty
                        controls::NumberBox tempo{};
                        tempo.Minimum(seq::MinimumBeatsPerMinute);
                        tempo.Maximum(seq::MaximumBeatsPerMinute);
                        tempo.SmallChange(1);
                        tempo.LargeChange(10);
                        tempo.PlaceholderText(res::GetString(L"SetlistTempoPlaceholder"));
                        tempo.Value(entry.BeatsPerMinute > 0 ? entry.BeatsPerMinute : std::numeric_limits<double>::quiet_NaN());
                        tempo.VerticalAlignment(xaml::VerticalAlignment::Center);
                        Describe(tempo, res::FormatString(L"SetlistTempoNameFormat", song), res::GetString(L"SetlistTempoTip"));
                        tempo.ValueChanged([getWindow, index, path, identity = state.Identity, changed](controls::NumberBox const& sender, auto&&)
                        {
                            try
                            {
                                auto const window = getWindow();

                                if (!window || window->m_setlist->Identity != identity || index >= window->m_setlist->List.Entries.size())
                                {
                                    return;
                                }

                                auto& target = window->m_setlist->List.Entries[index];

                                if (!seq::SameSequencePath(target.Path, path))
                                {
                                    return;
                                }

                                auto const value = sender.Value();
                                auto const beatsPerMinute = std::isfinite(value) && value > 0 ? std::clamp(value, seq::MinimumBeatsPerMinute, seq::MaximumBeatsPerMinute) : 0.0;

                                if (beatsPerMinute != target.BeatsPerMinute)
                                {
                                    target.BeatsPerMinute = beatsPerMinute;
                                    changed();
                                }
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to change a setlist song's tempo.")
                        });
                        PlaceIn(row, tempo, 3);

                        // ---- up, down, off the list, and go to it
                        auto const move = [getWindow, weakRebuild, index, path, identity = state.Identity, changed, reordered](bool up)
                        {
                            try
                            {
                                auto const window = getWindow();
                                auto const again = weakRebuild.lock();

                                if (!window || !again || window->m_setlist->Identity != identity)
                                {
                                    return;
                                }

                                auto& entries = window->m_setlist->List.Entries;
                                auto const other = up ? index - 1 : index + 1;

                                if ((up && index == 0) || index >= entries.size() || other >= entries.size() || !seq::SameSequencePath(entries[index].Path, path))
                                {
                                    return;
                                }

                                std::swap(entries[index], entries[other]);
                                reordered();
                                changed();
                                (*again)();
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to move a song in the setlist.")
                        };

                        auto const up = GlyphButton(subtle, L"\uE70E", res::FormatString(L"SetlistUpFormat", song));
                        up.IsEnabled(index > 0);
                        up.Click([move](auto&&, auto&&) { move(true); });
                        PlaceIn(row, up, 4);

                        auto const down = GlyphButton(subtle, L"\uE70D", res::FormatString(L"SetlistDownFormat", song));
                        down.IsEnabled(index + 1 < count);
                        down.Click([move](auto&&, auto&&) { move(false); });
                        PlaceIn(row, down, 5);

                        auto const remove = GlyphButton(subtle, L"\uE711", res::FormatString(L"SetlistRemoveFormat", song));
                        remove.Click([getWindow, weakRebuild, index, path, identity = state.Identity, changed, reordered](auto&&, auto&&)
                        {
                            try
                            {
                                auto const window = getWindow();
                                auto const again = weakRebuild.lock();

                                if (!window || !again || window->m_setlist->Identity != identity || index >= window->m_setlist->List.Entries.size())
                                {
                                    return;
                                }

                                auto& entries = window->m_setlist->List.Entries;
                                if (!seq::SameSequencePath(entries[index].Path, path)) { return; }
                                entries.erase(entries.begin() + static_cast<ptrdiff_t>(index));
                                reordered();
                                changed();
                                (*again)();
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to take a song off the setlist.")
                        });
                        PlaceIn(row, remove, 6);

                        auto const go = GlyphButton(subtle, L"\uE768", res::FormatString(L"SetlistGoFormat", song));
                        go.IsEnabled(!missingFile);
                        go.Click([getWindow, weakState, identity = state.Identity, index, path, say](foundation::IInspectable const& sender, auto&&)
                        {
                            try
                            {
                                auto const window = getWindow();
                                auto const current = weakState.lock();
                                if (window && current)
                                {
                                    current->Chosen = SetlistSwitchTarget::Capture(*window, index, sender.as<xaml::FrameworkElement>().XamlRoot());
                                    if (current->Chosen)
                                    {
                                        if (current->Chosen->Identity != identity || !seq::SameSequencePath(current->Chosen->Entry.Path, path))
                                        {
                                            current->Chosen.reset();
                                            say(res::GetString(seq::StaleMessageKey(seq::StaleReason::ObjectGone)));
                                            return;
                                        }
                                        say(winrt::hstring{});
                                        if (auto const shown = current->Dialog.get()) { shown.Hide(); }
                                    }
                                }
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to choose a song from the setlist.")
                        });
                        PlaceIn(row, go, 7);

                        if (isPlace || isWaiting)
                        {
                            automation::AutomationProperties::SetItemStatus(row, res::GetString(isWaiting ? L"SetlistWaitingStatus" : L"SetlistOpenStatus"));
                        }

                        host.Children().Append(row);
                    }

                    if (count == 0)
                    {
                        host.Children().Append(Note(res::GetString(L"SetlistEmpty"), tertiary));
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show the setlist's songs.")
            };

            dialogState->Dialog = winrt::make_weak(dialog);

            name.TextChanged([getWindow](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    auto const window = getWindow();
                    auto const box = sender.try_as<controls::TextBox>();

                    if (window && box && window->m_setlist != nullptr && window->m_setlist->List.Name != std::wstring_view{ box.Text() })
                    {
                        window->m_setlist->List.Name = std::wstring{ box.Text() };
                        window->m_setlist->Dirty = true;
                        window->m_setlist->Active = true;
                        window->UpdateSetlistViews();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to name the setlist.")
            });

            atEnd.Click([getWindow, changed](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    auto const window = getWindow();
                    auto const check = sender.try_as<controls::CheckBox>();

                    if (window && check && window->m_setlist != nullptr)
                    {
                        window->m_setlist->List.SwitchAtSongEnd = IsChecked(check);
                        changed();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change when the setlist's next song opens.")
            });

            addFiles.Click([getWindow, dialogState, weakRebuild, changed, say](auto&&, auto&&)
            {
                try
                {
                    auto const window = getWindow();
                    auto const again = weakRebuild.lock();

                    if (!window || !again || window->m_setlist == nullptr)
                    {
                        return;
                    }

                    std::vector<std::wstring> picked{};
                    auto pickedResult = dialogState->PickSequenceFiles(*window.get(), picked);
                    if (!pickedResult.IsDone())
                    {
                        if (dialogState->Resolve(*window.get())) { window->ReportShellDialogResult(pickedResult); }
                        return;
                    }

                    auto& entries = window->m_setlist->List.Entries;
                    size_t skipped{ 0 };
                    auto full{ false };

                    for (auto const& path : picked)
                    {
                        if (entries.size() >= seq::MaximumSetlistEntries)
                        {
                            full = true;
                            break;
                        }

                        // The same rules a setlist file's songs follow.
                        if (auto const usable = seq::ResolveSetlistPath(path, std::wstring_view{}); usable.has_value())
                        {
                            entries.push_back(seq::SetlistEntry{ *usable });
                        }
                        else
                        {
                            ++skipped;
                        }
                    }

                    try
                    {
                        seq::AppSettings::Current().LastFolder(FolderOf(picked.front()));
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to remember the setlist's sequence folder.")

                    say(full ? res::FormatString(L"SetlistFullFormat", seq::MaximumSetlistEntries)
                        : skipped > 0 ? res::FormatString(L"SetlistAddSkippedFormat", skipped, seq::MaximumSetlistPathLength)
                        : winrt::hstring{});

                    changed();
                    (*again)();
                    window->PreloadSetlistEntryAsync();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to add sequences to the setlist.")
            });

            addCurrent.Click([getWindow, weakRebuild, changed, say](auto&&, auto&&)
            {
                try
                {
                    auto const window = getWindow();
                    auto const again = weakRebuild.lock();

                    if (!window || !again || window->m_setlist == nullptr)
                    {
                        return;
                    }

                    if (window->m_path.empty())
                    {
                        say(res::GetString(L"SetlistAddCurrentNoFile"));
                        return;
                    }

                    auto& entries = window->m_setlist->List.Entries;

                    if (entries.size() >= seq::MaximumSetlistEntries)
                    {
                        say(res::FormatString(L"SetlistFullFormat", seq::MaximumSetlistEntries));
                        return;
                    }

                    auto const usable = seq::ResolveSetlistPath(window->m_path, std::wstring_view{});

                    if (!usable.has_value())
                    {
                        say(res::FormatString(L"SetlistAddSkippedFormat", 1, seq::MaximumSetlistPathLength));
                        return;
                    }

                    entries.push_back(seq::SetlistEntry{ *usable });
                    say(winrt::hstring{});
                    changed();
                    (*again)();
                    window->PreloadSetlistEntryAsync();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to add this sequence to the setlist.")
            });

            newButton.Click([getWindow, dialogState, weakRebuild, say](auto&&, auto&&)
            {
                try
                {
                    auto const window = getWindow();
                    auto const again = weakRebuild.lock();

                    if (!window || !again || window->m_setlist == nullptr)
                    {
                        return;
                    }

                    // A setlist with a file keeps its changes there.
                    if (window->m_setlist->Dirty && !window->m_setlist->Path.empty())
                    {
                        window->SaveSetlistAsync(window->m_setlist->Path);
                    }

                    auto& state = *window->m_setlist;
                    state.List = seq::Setlist{};
                    state.Path.clear();
                    state.Dirty = false;
                    state.Active = true;
                    state.Waiting.reset();
                    state.Place.reset();
                    state.Preload.reset();
                    ++state.PreloadGeneration;
                    ++state.Identity;
                    dialogState->Identity = state.Identity;
                    dialogState->Missing.clear();
                    say(winrt::hstring{});
                    window->UpdateSetlistViews();
                    window->UpdateStageSlots();
                    (*again)();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to start a new setlist.")
            });

            // After a setlist is read, the rows show it, with its missing songs marked.
            auto const opened = [getWindow, weakState, weakRebuild](winrt::Windows::Foundation::IAsyncOperation<bool> const& operation)
            {
                operation.Completed([getWindow, weakState, weakRebuild](auto const& completed, auto status)
                {
                    try
                    {
                        if (status == foundation::AsyncStatus::Canceled || !completed.GetResults()) { return; }
                        auto const window = getWindow();
                        auto const current = weakState.lock();
                        auto const again = weakRebuild.lock();

                        if (!window || !current || !again || window->m_setlist == nullptr)
                        {
                            return;
                        }

                        // Checked here rather than off the UI thread: a list just opened is shown
                        // right away, and a missing song's Go button can't be used either way.
                        current->Missing.clear();

                        for (auto const& entry : window->m_setlist->List.Entries)
                        {
                            std::error_code error{};

                            if (!OnNetworkShare(entry.Path) && !std::filesystem::is_regular_file(std::filesystem::path{ entry.Path }, error))
                            {
                                current->Missing.insert(entry.Path);
                            }
                        }

                        (*again)();
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to show the setlist that was opened.")
                });
            };

            openButton.Click([getWindow, dialogState, opened](auto&&, auto&&)
            {
                try
                {
                    auto const window = getWindow();
                    if (!window) { return; }
                    auto const identity = dialogState->Identity;
                    auto const owner = dialogState->Resolve(*window.get());
                    if (!owner) { return; }
                    std::wstring path{};
                    auto const result = window->ShowFileDialogInRoot(owner, false, {}, {
                        { std::wstring{ res::GetString(L"FileTypeSetlist") }, L"*.midisetlist" } }, path);
                    if (result.IsDone() && identity == dialogState->Identity && getWindow())
                    {
                        opened(window->OpenSetlistFileAsync(std::move(path), dialogState));
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to open a setlist.")
            });

            recentMenu.Opening([getWindow, dialogState, opened, weakMenu = winrt::make_weak(recentMenu)](auto&&, auto&&)
            {
                try
                {
                    auto const window = getWindow();
                    auto const menu = weakMenu.get();

                    if (!window || !menu)
                    {
                        return;
                    }

                    menu.Items().Clear();
                    auto const recent = seq::RecentSequencesForDisplay(window->EditRecentSetlists(nullptr));

                    for (size_t i = 0; i < recent.size() && i < RecentSetlistsShown; ++i)
                    {
                        auto const path = recent[i].Path;

                        controls::MenuFlyoutItem item{};
                        item.Text(winrt::hstring{ FileStem(path) });
                        controls::ToolTipService::SetToolTip(item, winrt::box_value(winrt::hstring{ path }));
                        item.Click([getWindow, dialogState, identity = dialogState->Identity, opened, path](auto&&, auto&&)
                        {
                            try
                            {
                                if (auto const again = getWindow(); again && identity == dialogState->Identity)
                                {
                                    opened(again->OpenSetlistFileAsync(path, dialogState));
                                }
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to open the recent setlist.")
                        });
                        menu.Items().Append(item);
                    }

                    if (menu.Items().Size() == 0)
                    {
                        controls::MenuFlyoutItem none{};
                        none.Text(res::GetString(L"SetlistRecentEmpty"));
                        none.IsEnabled(false);
                        menu.Items().Append(none);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to list the recent setlists.")
            });

            auto const save = [getWindow, dialogState, opened](bool chooseName)
            {
                try
                {
                    auto const window = getWindow();
                    if (!window) { return; }
                    auto const& state = *window->m_setlist;
                    auto path = state.Path;
                    if (chooseName || path.empty())
                    {
                        auto const identity = dialogState->Identity;
                        auto const owner = dialogState->Resolve(*window.get());
                        if (!owner) { return; }
                        auto const name = SafeFileName(state.List.Name.empty() ? std::wstring{ res::GetString(L"UntitledSetlist") } : state.List.Name);
                        auto const result = window->ShowFileDialogInRoot(owner, true, name + seq::SetlistFileExtension, {
                            { std::wstring{ res::GetString(L"FileTypeSetlist") }, L"*.midisetlist" } }, path);
                        if (!result.IsDone() || identity != dialogState->Identity || !getWindow()) { return; }
                    }
                    opened(window->SaveSetlistAsync(std::move(path)));
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to save the setlist from its editor.")
            };
            saveButton.Click([save](auto&&, auto&&) { save(false); });
            saveAsButton.Click([save](auto&&, auto&&) { save(true); });

            (*rebuild)();

            dialog.Opened([dialogState](auto&&, auto&&) noexcept { dialogState->WasShown = true; });
            dialog.Closing([dialogState](auto&&, auto&&) noexcept { dialogState->Closed = true; });
            auto unloaded = host.Unloaded(winrt::auto_revoke, [dialogState](auto&&, auto&&) noexcept
            {
                try
                {
                    dialogState->Closed = true;
                    if (auto shown = dialogState->Dialog.get()) { shown.Hide(); }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to dismiss the setlist editor after its host unloaded.")
            });
            if (!dialogState->Resolve(*this)) { co_return; }
            bool completed{ false };
            try
            {
                co_await dialog.ShowAsync();
                completed = true;
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                if (!dialogState->WasShown)
                {
                    if (dialogState->Resolve(*this))
                    {
                        ShowMessage(res::GetString(L"SetlistCloseDialogFirst"));
                        auto busy = seq::CommandNotAvailable(L"SetlistCloseDialogFirst");
                        busy.MessageShown = true;
                        dialogState->Settle(std::move(busy));
                    }
                    co_return;
                }
            }
            unloaded.revoke();
            dialogState->Closed = true;

            if (m_closing)
            {
                dialogState->Settle(seq::CommandCanceled(seq::CanceledReason::Closing));
                co_return;
            }

            if (!dialogState->OwnsList(*this))
            {
                dialogState->Settle(seq::CommandStale(seq::StaleReason::ObjectGone));
                co_return;
            }

            // Edits to this named list still need writing if its host went away. Never open a picker here.
            if (keep->Dirty && !keep->Path.empty())
            {
                auto const failure = std::make_shared<seq::CommandResult>(
                    seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The setlist couldn't be saved after its editor closed."));
                try
                {
                    if (!co_await SaveSetlistAsync(keep->Path, failure))
                    {
                        auto result = m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) : std::move(*failure);
                        // Settle can retain an earlier result from a host that went away.
                        ReportShellDialogResult(result);
                        dialogState->Settle(std::move(result));
                        co_return;
                    }
                }
                catch (winrt::hresult_canceled const&)
                {
                    dialogState->Settle(seq::CommandCanceled(m_closing ? seq::CanceledReason::Closing : seq::CanceledReason::Person));
                    co_return;
                }
            }

            if (!dialogState->Resolve(*this)) { co_return; }

            if (!completed)
            {
                dialogState->Settle(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"The setlist editor failed after it was shown."));
                co_return;
            }

            // The song open now from the setlist takes a changed tempo or transpose.
            if (auto const place = SetlistPlace(); place.has_value() && PlaysSetlistSong())
            {
                auto const& entry = keep->List.Entries[*place];

                if (!entryBefore.has_value() || entryBefore->BeatsPerMinute != entry.BeatsPerMinute)
                {
                    m_setlistTempo = entry.BeatsPerMinute;

                    if (m_engine != nullptr)
                    {
                        m_engine->SetSequence(PlayableSequence());
                    }

                    UpdateDisplays(m_position);
                }

                if (!entryBefore.has_value() || entryBefore->Transpose != entry.Transpose)
                {
                    ApplySetlistTranspose();
                }
            }

            UpdateSetlistViews();
            UpdateStageSlots();
            PreloadSetlistEntryAsync();

            // The editor's work is done. A song chosen in it opens on its own and says if it can't.
            dialogState->Settle(seq::CommandDone());

            if (dialogState->Chosen)
            {
                GoToSetlistEntry(dialogState->Chosen);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the setlist.")
    }

    // ---------------------------------------------------------------- fitting the transport

    _Use_decl_annotations_
    void MainWindow::OnTransportSizeChanged(foundation::IInspectable const&, xaml::SizeChangedEventArgs const&)
    {
        FitTransport();
    }

    void MainWindow::FitTransport() noexcept
    {
        QueueShellToolbarRows();
    }
}