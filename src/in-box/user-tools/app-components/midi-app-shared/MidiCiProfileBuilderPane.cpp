// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Profile Builder pane's frame: the instrument, group and channel at the top, the tabs, the
// status line and Apply at the bottom, opening and saving files, and MIDI Learn.

#include "pch.h"
#include "MidiCiProfileBuilderPaneState.h"
#include "ChoiceList.h"
#include "LiveRegion.h"
#include "MidiAppFileIo.h"
#include "MidiAppStrings.h"

#include <filesystem>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>

namespace wux = ::winrt::Microsoft::UI::Xaml;
namespace wuxc = ::winrt::Microsoft::UI::Xaml::Controls;

namespace midiapp::ci::builder
{
    namespace
    {
        constexpr wchar_t FileExtension[] = L".midici";

        std::wstring SafeFileName(_In_ std::wstring name)
        {
            for (auto& c : name)
            {
                if (c < 0x20 || std::wstring_view{ L"<>:\"/\\|?*" }.find(c) != std::wstring_view::npos)
                {
                    c = L'_';
                }
            }

            while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
            {
                name.pop_back();
            }

            return name.empty() ? std::wstring{ L"instrument" } : name;
        }

        void StartIn(_In_ IFileDialog* dialog, _In_ std::wstring const& folder) noexcept
        {
            if (folder.empty())
            {
                return;
            }

            std::error_code ec{};
            std::filesystem::create_directories(folder, ec);

            wil::com_ptr<IShellItem> folderItem{};

            if (SUCCEEDED(::SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(folderItem.put()))))
            {
                dialog->SetFolder(folderItem.get());
            }
        }

        std::filesystem::path ResultPath(_In_ IFileDialog* dialog)
        {
            wil::com_ptr<IShellItem> result{};
            THROW_IF_FAILED(dialog->GetResult(result.put()));

            wil::unique_cotaskmem_string path{};
            THROW_IF_FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, path.put()));

            return std::filesystem::path{ path.get() };
        }

        // The Win32 dialogs, synchronous on the UI thread like the rest of the tools'.
        std::filesystem::path AskWhereToSave(_In_opt_ HWND owner, _In_ std::wstring const& folder, _In_ std::wstring const& fileName)
        {
            try
            {
                auto dialog = wil::CoCreateInstance<IFileSaveDialog>(CLSID_FileSaveDialog);

                auto const filterName = std::wstring{ pane::Text(L"CiBuilderFileFilter") };
                auto const pattern = std::wstring{ L"*" } + FileExtension;
                COMDLG_FILTERSPEC const filters[]{ { filterName.c_str(), pattern.c_str() } };

                THROW_IF_FAILED(dialog->SetFileTypes(1, filters));
                THROW_IF_FAILED(dialog->SetDefaultExtension(FileExtension + 1));
                THROW_IF_FAILED(dialog->SetFileName(fileName.c_str()));

                StartIn(dialog.get(), folder);

                if (FAILED(dialog->Show(owner)))
                {
                    return {};
                }

                return ResultPath(dialog.get());
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the save dialog.")

            return {};
        }

        std::filesystem::path AskWhichFile(_In_opt_ HWND owner, _In_ std::wstring const& folder)
        {
            try
            {
                auto dialog = wil::CoCreateInstance<IFileOpenDialog>(CLSID_FileOpenDialog);

                auto const filterName = std::wstring{ pane::Text(L"CiBuilderFileFilter") };
                auto const pattern = std::wstring{ L"*" } + FileExtension;
                COMDLG_FILTERSPEC const filters[]{ { filterName.c_str(), pattern.c_str() } };

                THROW_IF_FAILED(dialog->SetFileTypes(1, filters));

                StartIn(dialog.get(), folder);

                if (FAILED(dialog->Show(owner)))
                {
                    return {};
                }

                return ResultPath(dialog.get());
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the open dialog.")

            return {};
        }

        HWND OwnerOf(_In_ BuilderState const& state) noexcept
        {
            try
            {
                return state.Host.WindowHandle ? state.Host.WindowHandle() : nullptr;
            }
            catch (...)
            {
                return nullptr;
            }
        }

        std::wstring FolderOf(_In_ BuilderState const& state)
        {
            return state.Host.DefaultFolder ? state.Host.DefaultFolder() : std::wstring{};
        }

        std::wstring ProfileName()
        {
            return std::wstring{ pane::Text(L"CiBuilderProfileName") };
        }

        bool IsDefaultControlChangeMapping(_In_ CiProfile const& profile) noexcept
        {
            return std::equal(DefaultControlChangeMappingId.begin(), DefaultControlChangeMappingId.end(), profile.Id.begin()) &&
                profile.Target == CiProfileTarget::Channel;
        }

        // The draft for the document, with the instrument's own numbers from the routes in place
        // now when the host has them.
        void LoadDocument(_In_ BuilderState& state, _In_ CiDocument const& document, _In_ std::wstring const& path, _In_ uint8_t channel)
        {
            auto const* instrument = pane::Instrument(state);
            auto const name = instrument != nullptr ? instrument->Name : state.Work.InstrumentName;

            DirectionPlan from{};
            DirectionPlan to{};
            auto const haveRoutes = instrument != nullptr && state.Host.CurrentRoutes && state.Host.CurrentRoutes(*instrument, state.Work.Group, from, to);

            state.Work = FromCiDocument(document, name, state.Work.Group, channel, haveRoutes ? &from : nullptr, haveRoutes ? &to : nullptr);
            state.Existing = document;
            state.FilePath = path;
            state.SelectedRowId = 0;
            state.TriedRowId = 0;

            {
                UpdateScope const updating{ state };
                state.ChannelBox.SelectedIndex(state.Work.Channel);
                state.GroupBox.SelectedIndex(state.Work.Group);
            }

            pane::Changed(state, true);
            state.Dirty = false;
        }

        // false when the file can't be used. The status says why.
        bool OpenPath(_In_ BuilderState& state, _In_ std::wstring const& path)
        {
            auto const fileName = std::filesystem::path{ path }.filename().wstring();
            auto const read = ReadFileBytes(path, MaximumCiFileBytes);

            if (!read.Succeeded())
            {
                pane::SetStatus(state, pane::Fill(L"CiBuilderStatusOpenFailed", fileName));
                return false;
            }

            std::vector<CiFileProblem> problems{};
            auto const document = ReadCiDocument(
                std::string_view{ reinterpret_cast<char const*>(read.Bytes.data()), read.Bytes.size() }, problems);

            if (!document.has_value())
            {
                pane::SetStatus(state, pane::Fill(L"CiBuilderStatusOpenNotMidiCi", fileName));
                return false;
            }

            // The channel shown now, unless the file claims the profile on another one only.
            auto channel = state.Work.Channel;
            auto found = FindProfile(*document, channel).has_value();

            if (!found)
            {
                for (auto const& profile : document->Profiles)
                {
                    if (IsDefaultControlChangeMapping(profile))
                    {
                        channel = static_cast<uint8_t>(profile.Channel & 0x0F);
                        found = true;
                        break;
                    }
                }
            }

            LoadDocument(state, *document, path, channel);

            if (!problems.empty())
            {
                pane::SetStatus(state, pane::Fill(L"CiBuilderStatusOpenedWithProblems", fileName));
            }
            else if (!found)
            {
                pane::SetStatus(state, pane::Fill(L"CiBuilderStatusOpenedNoProfile", fileName));
            }
            else
            {
                pane::SetStatus(state, pane::Fill(L"CiBuilderStatusOpened", fileName));
            }

            return true;
        }

        void OpenAsked(_In_ BuilderState& state)
        {
            pane::SetLearning(state, LearnMode::Off, 0);

            auto const path = AskWhichFile(OwnerOf(state), FolderOf(state));

            if (!path.empty())
            {
                OpenPath(state, path.wstring());
            }
        }

        void SaveAsked(_In_ BuilderState& state)
        {
            pane::SetLearning(state, LearnMode::Off, 0);

            state.Checked = Check(state.Work, state.Host.CanPauseClaim);

            if (!state.Checked.CanSave())
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusFixBeforeSaving"));
                pane::ShowTab(state, PaneTab::Check);
                return;
            }

            auto const document = ToCiDocument(state.Work, state.Checked, state.Existing, ProfileName(), state.Text);

            std::string bytes{};
            std::vector<CiFileProblem> problems{};

            if (!WriteCiDocument(document, bytes, problems))
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusSaveNotValid"));
                return;
            }

            auto suggested = state.FilePath.empty() ?
                SafeFileName(state.Work.InstrumentName) + FileExtension :
                std::filesystem::path{ state.FilePath }.filename().wstring();

            auto folder = state.FilePath.empty() ?
                FolderOf(state) :
                std::filesystem::path{ state.FilePath }.parent_path().wstring();

            auto const path = AskWhereToSave(OwnerOf(state), folder, suggested);

            if (path.empty())
            {
                return;
            }

            auto const fileName = path.filename().wstring();

            if (!WriteFileBytes(path.wstring(), bytes).Succeeded())
            {
                pane::SetStatus(state, pane::Fill(L"CiBuilderStatusSaveFailed", fileName));
                return;
            }

            state.Existing = document;
            state.FilePath = path.wstring();
            state.Dirty = false;

            pane::SetStatus(state, pane::Fill(
                state.Checked.Captured > 0 ? L"CiBuilderStatusSavedWithCaptured" : L"CiBuilderStatusSaved", fileName));
        }

        void ApplyAsked(_In_ BuilderState& state)
        {
            auto const* instrument = pane::Instrument(state);

            if (instrument == nullptr || !state.Host.Apply)
            {
                return;
            }

            pane::SetLearning(state, LearnMode::Off, 0);

            auto const plan = pane::PlanFor(state);

            if (!plan.has_value())
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusFixBeforeApplying"));
                pane::ShowTab(state, PaneTab::Check);
                return;
            }

            // A copy, because Apply makes the host refresh the list it points into.
            auto const chosen = *instrument;
            auto const outcome = state.Host.Apply(chosen, *plan);
            pane::SetStatus(state, winrt::hstring{ outcome.Message });

            if (outcome.Succeeded)
            {
                state.Existing = plan->Document;
                state.Dirty = false;

                if (state.Tab == PaneTab::Preview)
                {
                    pane::RefreshPreview(state);
                }
            }
        }

        void InstrumentChanged(_In_ BuilderState& state)
        {
            pane::SetLearning(state, LearnMode::Off, 0);
            pane::RefreshDirection(state);

            auto const* instrument = pane::Instrument(state);

            if (instrument == nullptr)
            {
                pane::Changed(state, true);
                return;
            }

            state.Work.InstrumentName = instrument->Name;

            // A draft nobody has touched follows the instrument; one with work in it keeps it.
            if (!state.Dirty)
            {
                auto const current = state.Host.CurrentFile ? state.Host.CurrentFile(*instrument, state.Work.Group) : std::wstring{};

                if (!current.empty() && OpenPath(state, current))
                {
                    return;
                }

                state.Work = NewDraft(instrument->Name, state.Work.Group, state.Work.Channel);
                state.Existing = CiDocument{};
                state.FilePath.clear();
                state.SelectedRowId = 0;
                state.TriedRowId = 0;
            }

            pane::Changed(state, true);
        }

        bool SameEndpoints(_In_ std::vector<BuilderEndpoint> const& left, _In_ std::vector<BuilderEndpoint> const& right) noexcept
        {
            if (left.size() != right.size())
            {
                return false;
            }

            for (size_t i = 0; i < left.size(); i++)
            {
                auto const& a = left[i];
                auto const& b = right[i];

                if (a.Key != b.Key || a.Name != b.Name || a.EndpointDeviceId != b.EndpointDeviceId ||
                    a.ImagePath != b.ImagePath || a.Midi2 != b.Midi2)
                {
                    return false;
                }
            }

            return true;
        }

        void FillEndpoints(_In_ BuilderState& state, _In_ std::vector<BuilderEndpoint> endpoints)
        {
            state.Endpoints = std::move(endpoints);

            {
                UpdateScope const updating{ state };

                auto items = state.InstrumentBox.Items();
                items.Clear();

                int32_t selected{ -1 };

                for (size_t i = 0; i < state.Endpoints.size(); i++)
                {
                    auto const& endpoint = state.Endpoints[i];

                    AppendEndpointOrNamedChoice(items, endpoint.Name, endpoint.EndpointDeviceId, endpoint.ImagePath, endpoint.Key);

                    if (endpoint.Key == state.InstrumentKey)
                    {
                        selected = static_cast<int32_t>(i);
                    }
                }

                state.InstrumentBox.SelectedIndex(selected);
            }
        }

        wuxc::ComboBox MakeNumberedPicker(_In_ std::wstring_view headerKey)
        {
            wuxc::ComboBox box{};
            box.FontSize(pane::TextSize);
            box.Header(winrt::box_value(pane::Text(headerKey)));
            box.MinWidth(60.0);
            pane::SetName(box, pane::Text(headerKey));

            for (int32_t i = 0; i < 16; i++)
            {
                AppendChoice(box.Items(), std::to_wstring(i + 1));
            }

            box.SelectedIndex(0);
            return box;
        }

        wux::UIElement MakeHeader(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::StackPanel header{};
            header.Spacing(8.0);

            state->InstrumentBox = wuxc::ComboBox{};
            state->InstrumentBox.FontSize(pane::TextSize);
            state->InstrumentBox.Header(winrt::box_value(pane::Text(L"CiBuilderInstrumentHeader")));
            state->InstrumentBox.PlaceholderText(pane::Text(L"CiBuilderInstrumentPlaceholder"));
            state->InstrumentBox.HorizontalAlignment(wux::HorizontalAlignment::Stretch);
            pane::SetName(state->InstrumentBox, pane::Text(L"CiBuilderInstrumentHeader"));
            ShowEndpointImages(state->InstrumentBox);

            state->InstrumentBox.SelectionChanged([weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    auto const index = self->InstrumentBox.SelectedIndex();
                    self->InstrumentKey = index >= 0 && static_cast<size_t>(index) < self->Endpoints.size() ?
                        self->Endpoints[static_cast<size_t>(index)].Key : std::wstring{};

                    InstrumentChanged(*self);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the Profile Builder's instrument.")
            });

            header.Children().Append(state->InstrumentBox);

            wuxc::StackPanel row{};
            row.Orientation(wuxc::Orientation::Horizontal);
            row.Spacing(6.0);

            state->GroupBox = MakeNumberedPicker(L"CiBuilderGroupHeader");
            state->ChannelBox = MakeNumberedPicker(L"CiBuilderChannelHeader");

            auto const onAddressChanged = [weak](auto&&, auto&&)
            {
                try
                {
                    auto const self = weak.lock();

                    if (self == nullptr || self->Updating)
                    {
                        return;
                    }

                    self->Work.Group = static_cast<uint8_t>((std::max)(0, self->GroupBox.SelectedIndex()) & 0x0F);
                    self->Work.Channel = static_cast<uint8_t>((std::max)(0, self->ChannelBox.SelectedIndex()) & 0x0F);
                    self->Dirty = true;

                    if (self->Learning != LearnMode::Off)
                    {
                        self->Matcher.Arm(self->Work.Group, self->Work.Channel);
                    }

                    pane::Changed(*self, false);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the Profile Builder's channel.")
            };

            state->GroupBox.SelectionChanged(onAddressChanged);
            state->ChannelBox.SelectionChanged(onAddressChanged);

            wuxc::StackPanel address{};
            address.Orientation(wuxc::Orientation::Horizontal);
            address.Spacing(row.Spacing());
            address.Children().Append(state->GroupBox);
            address.Children().Append(state->ChannelBox);
            row.Children().Append(address);

            auto open = pane::MakeButton(L"CiBuilderOpenButton");
            auto save = pane::MakeButton(L"CiBuilderSaveButton");

            for (auto const& button : { open, save })
            {
                button.VerticalAlignment(wux::VerticalAlignment::Bottom);
                button.Padding(wux::ThicknessHelper::FromLengths(8.0, 4.0, 8.0, 4.0));
            }

            open.Click([weak](auto&&, auto&&)
            {
                try
                {
                    if (auto const self = weak.lock())
                    {
                        OpenAsked(*self);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to open a MIDI-CI file in the Profile Builder.")
            });

            save.Click([weak](auto&&, auto&&)
            {
                try
                {
                    if (auto const self = weak.lock())
                    {
                        SaveAsked(*self);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to save the Profile Builder's MIDI-CI file.")
            });

            wuxc::StackPanel files{};
            files.Orientation(wuxc::Orientation::Horizontal);
            files.Spacing(row.Spacing());
            files.VerticalAlignment(wux::VerticalAlignment::Bottom);
            files.Children().Append(open);
            files.Children().Append(save);
            row.Children().Append(files);
            row.SizeChanged([address, files](winrt::Windows::Foundation::IInspectable const& sender, wux::SizeChangedEventArgs const& args)
            {
                try
                {
                    auto const panel = sender.as<wuxc::StackPanel>();
                    auto const fits = args.NewSize().Width >= address.DesiredSize().Width + panel.Spacing() + files.DesiredSize().Width;
                    panel.Orientation(fits ? wuxc::Orientation::Horizontal : wuxc::Orientation::Vertical);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to arrange the Profile Builder file buttons.")
            });

            header.Children().Append(row);
            return header;
        }

        wuxc::SelectorBar MakeTabs(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::SelectorBar tabs{};
            pane::SetName(tabs, pane::Text(L"CiBuilderTabsName"));

            auto const addTab = [&tabs](std::wstring_view key)
            {
                wuxc::SelectorBarItem tab{};
                tab.FontSize(pane::TextSize);
                tab.Text(pane::Text(key));
                pane::SetName(tab, pane::Text(key));
                tabs.Items().Append(tab);
                return tab;
            };

            addTab(L"CiBuilderTabControls");
            addTab(L"CiBuilderTabCheck");

            if (state->Host.Preview)
            {
                state->PreviewTab = addTab(L"CiBuilderTabPreview");
            }

            tabs.SelectedItem(tabs.Items().GetAt(0));

            tabs.SelectionChanged([weak](wuxc::SelectorBar const& sender, auto&&)
            {
                try
                {
                    auto const self = weak.lock();
                    uint32_t index{ 0 };

                    if (self == nullptr || self->Updating || sender.SelectedItem() == nullptr ||
                        !sender.Items().IndexOf(sender.SelectedItem(), index))
                    {
                        return;
                    }

                    pane::ShowTab(*self, index == 0 ? PaneTab::Controls : index == 1 ? PaneTab::Check : PaneTab::Preview);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the Profile Builder's tab.")
            });

            return tabs;
        }

        wux::UIElement MakeFooter(_In_ std::shared_ptr<BuilderState> const& state)
        {
            std::weak_ptr<BuilderState> weak = state;

            wuxc::Grid footer{};
            footer.ColumnSpacing(12.0);
            footer.ColumnDefinitions().Append(wuxc::ColumnDefinition{});

            wuxc::ColumnDefinition buttonColumn{};
            buttonColumn.Width(wux::GridLengthHelper::Auto());
            footer.ColumnDefinitions().Append(buttonColumn);

            state->Status = pane::MakeText(pane::Text(state->Host.Apply ? L"CiBuilderStatusDraftPatch" : L"CiBuilderStatusDraftFile"));
            state->Status.VerticalAlignment(wux::VerticalAlignment::Center);
            pane::SetName(state->Status, pane::Text(L"CiBuilderStatusName"));
            MakeLiveStatusRegion(state->Status);
            footer.Children().Append(state->Status);

            if (state->Host.Apply)
            {
                state->ApplyButton = pane::MakeButton(L"CiBuilderApplyButton");
                state->ApplyButton.Style(wux::Application::Current().Resources().Lookup(winrt::box_value(L"AccentButtonStyle")).as<wux::Style>());
                wuxc::Grid::SetColumn(state->ApplyButton, 1);

                state->ApplyButton.Click([weak](auto&&, auto&&)
                {
                    try
                    {
                        if (auto const self = weak.lock())
                        {
                            ApplyAsked(*self);
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to apply the Profile Builder's draft.")
                });

                footer.Children().Append(state->ApplyButton);
            }

            return footer;
        }

        bool SameFamily(_In_ Controller const& left, _In_ Controller const& right) noexcept
        {
            if (IsPerNote(left.Kind) || IsPerNote(right.Kind))
            {
                return left == right;
            }

            return IsParameter(left.Kind) == IsParameter(right.Kind);
        }

        void HandleLearned(_In_ BuilderState& state, _In_ LearnResult const& learned)
        {
            auto const observe = [&learned](ControlRow& row)
            {
                // A relative change isn't a position, so there's no range to show.
                if (!learned.Relative)
                {
                    Observe(row.Seen, learned.Value, learned.Bits);
                }
            };

            if (state.Learning == LearnMode::OneRow)
            {
                auto* row = FindRow(state.Work, state.LearnRowId);

                if (row == nullptr)
                {
                    pane::SetLearning(state, LearnMode::Off, 0);
                    return;
                }

                if (row->Outer == learned.Number)
                {
                    observe(*row);
                    pane::RefreshDetail(state);
                    return;
                }

                row->Outer = learned.Number;
                row->Seen = ObservedValues{};

                if (row->Source != RowSource::Captured)
                {
                    row->Source = RowSource::Learned;
                }

                // Hearing a number isn't proof the synth does the right thing with it.
                if (row->Standard)
                {
                    row->Answer = Response::NotChecked;
                }
                else if (!SameFamily(row->Inner, learned.Number))
                {
                    // A control change can't become an RPN, and a per-note controller keeps its
                    // number, so the app side follows what was heard.
                    row->Inner = learned.Number;
                }

                observe(*row);

                state.Dirty = true;
                pane::Changed(state, true);
                pane::RefreshDetail(state);
                return;
            }

            // MIDI Learn in the header: a control already listed is selected, a new one gets a
            // captured row that nothing uses until it's accepted.
            for (auto& row : state.Work.Rows)
            {
                if (row.Way == state.Way && row.Outer == learned.Number)
                {
                    observe(row);

                    if (state.SelectedRowId != row.Id)
                    {
                        pane::SelectRow(state, state.Way, row.Id);
                    }
                    else
                    {
                        pane::RefreshDetail(state);
                    }

                    return;
                }
            }

            auto* added = AddRow(state.Work, state.Way, learned.Number);

            if (added == nullptr)
            {
                pane::SetStatus(state, pane::Text(L"CiBuilderStatusFull"));
                return;
            }

            added->Source = RowSource::Captured;
            observe(*added);

            auto const id = added->Id;

            state.Dirty = true;
            pane::Changed(state, true);
            pane::SelectRow(state, state.Way, id);
            pane::SetStatus(state, pane::Fill(L"CiBuilderStatusCaptured", pane::Label(state, learned.Number)));
        }
    }

    namespace pane
    {
        _Use_decl_annotations_
        winrt::hstring Text(std::wstring_view key) noexcept
        {
            return ::midiapp::resources::GetString(key);
        }

        _Use_decl_annotations_
        winrt::hstring Fill(std::wstring_view key, std::wstring_view first, std::wstring_view second) noexcept
        {
            try
            {
                return winrt::hstring{ FillText(Text(key), first, second) };
            }
            catch (...)
            {
                return Text(key);
            }
        }

        _Use_decl_annotations_
        void SetName(wux::DependencyObject const& element, winrt::hstring const& name) noexcept
        {
            try
            {
                wux::Automation::AutomationProperties::SetName(element, name);
            }
            catch (...)
            {
            }
        }

        _Use_decl_annotations_
        wuxc::TextBlock MakeText(winrt::hstring const& text, bool wrap)
        {
            wuxc::TextBlock block{};
            block.FontSize(TextSize);
            block.Text(text);

            if (wrap)
            {
                block.TextWrapping(wux::TextWrapping::Wrap);
            }

            return block;
        }

        _Use_decl_annotations_
        wuxc::TextBlock MakeHeading(winrt::hstring const& text)
        {
            auto block = MakeText(text);
            block.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            block.FontSize(HeadingSize);
            wux::Automation::AutomationProperties::SetHeadingLevel(block, wux::Automation::Peers::AutomationHeadingLevel::Level2);
            return block;
        }

        _Use_decl_annotations_
        wuxc::Button MakeButton(std::wstring_view key)
        {
            wuxc::Button button{};
            button.FontSize(TextSize);
            button.Content(winrt::box_value(Text(key)));
            SetName(button, Text(key));
            return button;
        }

        _Use_decl_annotations_
        wuxc::NumberBox MakeNumberBox(std::wstring_view nameKey, double minimum, double maximum)
        {
            wuxc::NumberBox box{};
            box.FontSize(TextSize);
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.SmallChange(1.0);
            box.LargeChange(16.0);
            box.SpinButtonPlacementMode(wuxc::NumberBoxSpinButtonPlacementMode::Compact);
            box.MinWidth(96.0);
            SetName(box, Text(nameKey));
            return box;
        }

        _Use_decl_annotations_
        void Show(wux::UIElement const& element, bool visible) noexcept
        {
            if (element != nullptr)
            {
                element.Visibility(visible ? wux::Visibility::Visible : wux::Visibility::Collapsed);
            }
        }

        _Use_decl_annotations_
        std::wstring RowTitle(BuilderState const& state, ControlRow const& row)
        {
            return ::midiapp::ci::builder::RowTitle(row, state.Text);
        }

        _Use_decl_annotations_
        std::wstring Label(BuilderState const& state, Controller const& controller)
        {
            return ControllerLabel(controller, state.Text);
        }

        _Use_decl_annotations_
        BuilderEndpoint const* Instrument(BuilderState const& state) noexcept
        {
            for (auto const& endpoint : state.Endpoints)
            {
                if (!state.InstrumentKey.empty() && endpoint.Key == state.InstrumentKey)
                {
                    return &endpoint;
                }
            }

            return nullptr;
        }

        _Use_decl_annotations_
        void SetStatus(BuilderState& state, winrt::hstring const& text) noexcept
        {
            try
            {
                if (state.Status != nullptr)
                {
                    state.Status.Text(text);
                }
            }
            catch (...)
            {
            }
        }

        _Use_decl_annotations_
        void Changed(BuilderState& state, bool rowsChanged) noexcept
        {
            try
            {
                state.Checked = Check(state.Work, state.Host.CanPauseClaim);

                if (rowsChanged)
                {
                    RebuildList(state);
                }
                else
                {
                    RefreshSelectedItem(state);
                }

                RefreshDetail(state);
                RefreshCheck(state);

                if (state.Tab == PaneTab::Preview)
                {
                    RefreshPreview(state);
                }

                if (state.ApplyButton != nullptr)
                {
                    state.ApplyButton.IsEnabled(Instrument(state) != nullptr && state.Checked.CanApply());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the Profile Builder.")
        }

        _Use_decl_annotations_
        void SetLearning(BuilderState& state, LearnMode mode, uint32_t rowId) noexcept
        {
            try
            {
                auto const was = state.Learning;
                auto const* instrument = Instrument(state);

                if (mode != LearnMode::Off && was == LearnMode::Off)
                {
                    auto const started = instrument != nullptr && !instrument->EndpointDeviceId.empty() &&
                        state.Host.StartLearn && state.Host.StartLearn(*instrument);

                    if (!started)
                    {
                        SetStatus(state, Text(L"CiBuilderStatusCantListen"));
                        mode = LearnMode::Off;
                    }
                }

                if (mode == LearnMode::Off && was != LearnMode::Off && state.Host.StopLearn)
                {
                    state.Host.StopLearn();
                }

                state.Learning = mode;
                state.LearnRowId = mode == LearnMode::OneRow ? rowId : 0;

                if (mode != LearnMode::Off)
                {
                    state.Matcher.Arm(state.Work.Group, state.Work.Channel);

                    if (mode == LearnMode::NewRows && instrument != nullptr)
                    {
                        SetStatus(state, Fill(L"CiBuilderStatusLearning", instrument->Name, std::to_wstring(state.Work.Channel + 1)));
                    }
                    else if (auto const* row = FindRow(state.Work, rowId))
                    {
                        SetStatus(state, Fill(L"CiBuilderStatusLearningRow", RowTitle(state, *row)));
                    }
                }
                else if (was != LearnMode::Off)
                {
                    SetStatus(state, Text(L"CiBuilderStatusLearnStopped"));
                }

                if (state.LearnButton != nullptr)
                {
                    {
                        UpdateScope const updating{ state };
                        state.LearnButton.IsChecked(mode == LearnMode::NewRows);
                    }
                }

                RefreshDetail(state);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change MIDI Learn in the Profile Builder.")
        }

        _Use_decl_annotations_
        void ShowTab(BuilderState& state, PaneTab tab) noexcept
        {
            try
            {
                if (tab == PaneTab::Preview && state.PreviewPage == nullptr)
                {
                    tab = PaneTab::Check;
                }

                state.Tab = tab;

                Show(state.ControlsPage, tab == PaneTab::Controls);
                Show(state.CheckPage, tab == PaneTab::Check);
                Show(state.PreviewPage, tab == PaneTab::Preview);

                auto const index = static_cast<uint32_t>(tab);

                if (state.Tabs != nullptr && index < state.Tabs.Items().Size())
                {
                    {
                        UpdateScope const updating{ state };
                        state.Tabs.SelectedItem(state.Tabs.Items().GetAt(index));
                    }
                }

                if (tab == PaneTab::Check)
                {
                    RefreshCheck(state);
                }
                else if (tab == PaneTab::Preview)
                {
                    RefreshPreview(state);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show a Profile Builder tab.")
        }

        _Use_decl_annotations_
        void SelectRow(BuilderState& state, Direction way, uint32_t rowId) noexcept
        {
            try
            {
                if (state.Tab != PaneTab::Controls)
                {
                    ShowTab(state, PaneTab::Controls);
                }

                if (state.Way != way)
                {
                    state.Way = way;
                    RefreshDirection(state);
                }

                // A filter that hides the row would leave nothing selected.
                if (!state.Filter.empty())
                {
                    state.Filter.clear();
                    {
                        UpdateScope const updating{ state };
                        state.Search.Text({});
                    }
                }

                state.SelectedRowId = rowId;
                RebuildList(state);
                RefreshDetail(state);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to select a Profile Builder row.")
        }
    }

    _Use_decl_annotations_
    BuilderPane BuilderPane::Create(BuilderHost host) noexcept
    {
        try
        {
            auto state = std::make_shared<BuilderState>();

            state->Host = std::move(host);
            state->Text = [](std::wstring_view key) { return std::wstring{ pane::Text(key) }; };
            state->Work = NewDraft({}, 0, 0);

            wuxc::Grid root{};
            root.RowSpacing(8.0);
            root.Padding(wux::ThicknessHelper::FromUniformLength(10.0));
            pane::SetName(root, pane::Text(L"CiBuilderPaneName"));

            for (auto const height : { wux::GridLengthHelper::Auto(), wux::GridLengthHelper::Auto(), wux::GridLength{ 1.0, wux::GridUnitType::Star }, wux::GridLengthHelper::Auto() })
            {
                wuxc::RowDefinition row{};
                row.Height(height);
                root.RowDefinitions().Append(row);
            }

            // Keep the list and detail view bounded. Below the usable size of the editor,
            // scroll the pane rather than clipping commands or squeezing a row down to zero.
            root.MinWidth(state->Host.Preview ? 292.0 : 232.0);
            root.MinHeight(600.0);
            state->Root = wuxc::ScrollViewer{};
            state->Root.HorizontalScrollMode(wuxc::ScrollMode::Enabled);
            state->Root.HorizontalScrollBarVisibility(wuxc::ScrollBarVisibility::Auto);
            state->Root.VerticalScrollBarVisibility(wuxc::ScrollBarVisibility::Auto);
            state->Root.Content(root);
            state->Root.SizeChanged([root](auto&&, wux::SizeChangedEventArgs const& args)
            {
                try
                {
                    root.Width(args.NewSize().Width);
                    root.MinHeight(args.NewSize().Width < 292.0 ? 664.0 : 600.0);
                    root.Height(args.NewSize().Height);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to size the Profile Builder.")
            });

            auto header = MakeHeader(state);
            root.Children().Append(header);

            state->Tabs = MakeTabs(state);
            wuxc::Grid::SetRow(state->Tabs, 1);
            root.Children().Append(state->Tabs);

            wuxc::Grid pages{};
            wuxc::Grid::SetRow(pages, 2);

            state->ControlsPage = pane::MakeControlsPage(state);
            state->CheckPage = pane::MakeCheckPage(state);
            pages.Children().Append(state->ControlsPage);
            pages.Children().Append(state->CheckPage);

            if (state->Host.Preview)
            {
                state->PreviewPage = pane::MakePreviewPage(state);
                pages.Children().Append(state->PreviewPage);
            }

            root.Children().Append(pages);

            auto footer = MakeFooter(state);
            wuxc::Grid::SetRow(footer.as<wux::FrameworkElement>(), 3);
            root.Children().Append(footer);

            FillEndpoints(*state, state->Host.Endpoints ? state->Host.Endpoints() : std::vector<BuilderEndpoint>{});

            // The first instrument, so the pane opens ready to use.
            if (state->InstrumentBox.SelectedIndex() < 0 && !state->Endpoints.empty())
            {
                state->InstrumentKey = state->Endpoints.front().Key;
                {
                    UpdateScope const updating{ *state };
                    state->InstrumentBox.SelectedIndex(0);
                }
            }

            InstrumentChanged(*state);
            pane::ShowTab(*state, PaneTab::Controls);
            state->Dirty = false;

            return BuilderPane{ state };
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the Profile Builder.")

        return BuilderPane{};
    }

    wux::FrameworkElement BuilderPane::Root() const noexcept
    {
        return m_state != nullptr ? m_state->Root : nullptr;
    }

    _Use_decl_annotations_
    void BuilderPane::Feed(std::span<uint32_t const> words) const noexcept
    {
        try
        {
            if (m_state == nullptr || m_state->Learning == LearnMode::Off)
            {
                return;
            }

            auto const learned = m_state->Matcher.Feed(words);

            switch (learned.Outcome)
            {
            case LearnOutcome::Control:
                HandleLearned(*m_state, learned);
                break;

            case LearnOutcome::OtherChannel:
                pane::SetStatus(*m_state, pane::Fill(L"CiBuilderStatusOtherChannel",
                    std::to_wstring(learned.Group + 1), std::to_wstring(learned.Channel + 1)));
                break;

            case LearnOutcome::ProgramChange:
                pane::SetStatus(*m_state, pane::Text(L"CiBuilderStatusProgramChange"));
                break;

            default:
                break;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to learn a control in the Profile Builder.")
    }

    void BuilderPane::RefreshEndpoints() const noexcept
    {
        try
        {
            if (m_state == nullptr)
            {
                return;
            }

            auto fresh = m_state->Host.Endpoints ? m_state->Host.Endpoints() : std::vector<BuilderEndpoint>{};

            // Called after every change to the host's document, so the list is only made again
            // when it's different. Otherwise an open list would close under the customer.
            if (SameEndpoints(fresh, m_state->Endpoints))
            {
                // What Apply would change depends on the host's document too.
                if (m_state->Tab == PaneTab::Preview)
                {
                    pane::RefreshPreview(*m_state);
                }

                return;
            }

            auto const before = pane::Instrument(*m_state) != nullptr;

            FillEndpoints(*m_state, std::move(fresh));

            if (before && pane::Instrument(*m_state) == nullptr)
            {
                InstrumentChanged(*m_state);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the Profile Builder's instruments.")
    }

    _Use_decl_annotations_
    void BuilderPane::SelectEndpoint(std::wstring_view key) const noexcept
    {
        try
        {
            if (m_state == nullptr || key == m_state->InstrumentKey)
            {
                return;
            }

            for (size_t i = 0; i < m_state->Endpoints.size(); i++)
            {
                if (m_state->Endpoints[i].Key == key)
                {
                    m_state->InstrumentKey = m_state->Endpoints[i].Key;
                    {
                        UpdateScope const updating{ *m_state };
                        m_state->InstrumentBox.SelectedIndex(static_cast<int32_t>(i));
                    }

                    InstrumentChanged(*m_state);
                    return;
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick the Profile Builder's instrument.")
    }

    _Use_decl_annotations_
    void BuilderPane::OpenFile(std::wstring const& path) const noexcept
    {
        try
        {
            if (m_state != nullptr && !path.empty())
            {
                pane::SetLearning(*m_state, LearnMode::Off, 0);
                OpenPath(*m_state, path);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open a MIDI-CI file in the Profile Builder.")
    }

    void BuilderPane::StopLearning() const noexcept
    {
        if (m_state != nullptr)
        {
            pane::SetLearning(*m_state, LearnMode::Off, 0);
        }
    }

    _Use_decl_annotations_
    void BuilderPane::SelectGroup(uint8_t group) const noexcept
    {
        try
        {
            if (m_state == nullptr || group > 15 || group == m_state->Work.Group)
            {
                return;
            }

            m_state->Work.Group = group;

            {
                UpdateScope const updating{ *m_state };
                m_state->GroupBox.SelectedIndex(group);
            }

            if (m_state->Learning != LearnMode::Off)
            {
                m_state->Matcher.Arm(m_state->Work.Group, m_state->Work.Channel);
            }

            pane::Changed(*m_state, false);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick the Profile Builder's group.")
    }

    bool BuilderPane::HasUnsavedWork() const noexcept
    {
        return m_state != nullptr && m_state->Dirty;
    }

    void BuilderPane::CouldNotListen() const noexcept
    {
        try
        {
            if (m_state != nullptr && m_state->Learning != LearnMode::Off)
            {
                pane::SetLearning(*m_state, LearnMode::Off, 0);
                pane::SetStatus(*m_state, pane::Text(L"CiBuilderStatusCantListen"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the Profile Builder's Learn.")
    }

    _Use_decl_annotations_
    void BuilderPane::SetCanPauseClaim(bool canPause) const noexcept
    {
        try
        {
            if (m_state == nullptr || m_state->Host.CanPauseClaim == canPause)
            {
                return;
            }

            m_state->Host.CanPauseClaim = canPause;

            if (m_state->ProgramWarning != nullptr)
            {
                m_state->ProgramWarning.Message(pane::Text(canPause ? L"CiBuilderProgramPauses" : L"CiBuilderProgramCantPause"));
            }

            // The check and the plan both depend on it.
            pane::Changed(*m_state, false);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update whether the Profile Builder can pause its claim.")
    }
}
