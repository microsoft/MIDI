// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Event List pane uses the same content as MIDI Player's standalone window.
// SequenceEventList owns the mapping between the snapshot's rows and editable song objects.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "EventListWindow.h"
#include "SequenceEventList.h"
#include "StringResources.h"
#include "resource.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    struct EventListState
    {
        std::shared_ptr<midiapp::EventListWindow> Window{};
        std::shared_ptr<seq::SequenceEventList> List{};
        std::vector<docking::ui::ActionHintAttachment> HintAttachments;

        // The document version and tracks the list was built from. An edit is only made from a
        // list that matches the document.
        uint64_t BuiltVersion{ UINT64_MAX };
        seq::DocumentId BuiltDocument{};
        std::vector<std::wstring> BuiltTracks{};

        // A change waits for others to settle before the list is built again.
        uint64_t SeenVersion{ UINT64_MAX };
        std::vector<std::wstring> SeenTracks{};
        std::chrono::steady_clock::time_point ChangedAt{};

        int32_t Scope{ 0 };

        bool Matches(_In_ seq::AppDocument const& document) const noexcept
        {
            return BuiltVersion == document.Version && BuiltDocument == document.Id();
        }
    };

    namespace
    {
        constexpr wchar_t ScopeSetting[] = L"EventListScope";

        constexpr int32_t ScopeSong = 0;
        constexpr int32_t ScopeTracks = 1;

        // How long the document has to be still before the list is built again.
        constexpr std::chrono::milliseconds RebuildDelay{ 300 };

        std::wstring_view FieldNameKey(_In_ seq::EventField field) noexcept
        {
            switch (field)
            {
            case seq::EventField::Time:       return L"EventListFieldTime";
            case seq::EventField::Channel:    return L"EventListFieldChannel";
            case seq::EventField::Note:       return L"EventListFieldNote";
            case seq::EventField::Controller: return L"EventListFieldController";
            case seq::EventField::Program:    return L"EventListFieldProgram";
            case seq::EventField::Velocity:   return L"EventListFieldVelocity";
            case seq::EventField::Value:      return L"EventListFieldValue";
            case seq::EventField::Length:     return L"EventListFieldLength";
            default:                          return L"EventListFieldTempo";
            }
        }

        // Where each value is typed in its row, and its short name there.
        midiapp::EventListColumn FieldColumn(_In_ seq::EventField field) noexcept
        {
            switch (field)
            {
            case seq::EventField::Time:    return midiapp::EventListColumn::Time;
            case seq::EventField::Channel: return midiapp::EventListColumn::Channel;
            case seq::EventField::Length:  return midiapp::EventListColumn::Length;
            default:                       return midiapp::EventListColumn::Details;
            }
        }

        std::wstring_view CellNameKey(_In_ seq::EventField field) noexcept
        {
            switch (field)
            {
            case seq::EventField::Time:     return L"EventListColumnTime";
            case seq::EventField::Channel:  return L"EventListColumnChannel";
            case seq::EventField::Velocity: return L"EventListCellVelocity";
            case seq::EventField::Length:   return L"EventListColumnLength";
            case seq::EventField::Tempo:    return L"EventListCellTempo";
            default:                        return FieldNameKey(field);
            }
        }

        std::wstring_view ReadOnlyKey(_In_ seq::EventSourceKind kind) noexcept
        {
            switch (kind)
            {
            case seq::EventSourceKind::Generated: return L"EventListReadOnlyGenerated";
            case seq::EventSourceKind::Startup:   return L"EventListReadOnlyStartup";
            case seq::EventSourceKind::LanePoint: return L"EventListReadOnlyAutomation";
            case seq::EventSourceKind::Lyric:     return L"EventListReadOnlyLyric";
            case seq::EventSourceKind::Meter:
            case seq::EventSourceKind::Key:
            case seq::EventSourceKind::Chord:     return L"EventListReadOnlyRow";
            default:                              return L"EventListProblemReadOnly";
            }
        }
    }

    void MainWindow::ShowEventList() noexcept
    {
        try
        {
            if (ShellPanesReady())
            {
                auto result = OpenShellPane(L"pane.eventList");
                ReportShellDialogResult(result);
                return;
            }
            if (m_eventList != nullptr && m_eventList->Window != nullptr && m_eventList->Window->IsOpen())
            {
                m_eventList->Window->Activate();
                return;
            }
            InitializeEventList(true);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the event list.")
    }

    xaml::FrameworkElement MainWindow::CreateEventListPane()
    {
        if (!m_eventList || !m_eventList->Window || !m_eventList->Window->IsOpen())
        {
            InitializeEventList(false);
        }
        auto body = m_eventList->Window->Content();
        if (!body || body.Parent() || media::VisualTreeHelper::GetParent(body))
        {
            throw winrt::hresult_illegal_method_call();
        }
        return body;
    }

    bool MainWindow::TryFinishEventListEdits() noexcept
    {
        auto const state = m_eventList;
        return !state || !state->Window || state->Window->TryFinishEdits();
    }

    _Use_decl_annotations_
    void MainWindow::InitializeEventList(bool standalone)
    {
        try
        {
            auto state = std::make_shared<EventListState>();
            auto& settings = seq::AppSettings::Current();
            state->Scope = settings.ReadNamedValue(ScopeSetting, ScopeSong) == static_cast<uint32_t>(ScopeTracks) ? ScopeTracks : ScopeSong;
            m_eventList = state;

            midiapp::EventListOptions options{};
            options.Owner = standalone ? WindowHandle() : nullptr;
            options.Settings = &settings;
            options.IconResourceId = IDI_APPICON;
            options.Scopes = { res::GetString(L"EventListScopeSong"), res::GetString(L"EventListScopeTracks") };
            options.Scope = state->Scope;
            options.EditInRows = true;

            auto const weak = get_weak();

            midiapp::EventListCallbacks callbacks{};
            callbacks.AttachActionHelp = [weak, state = std::weak_ptr{ state }](xaml::UIElement const& element, midiapp::EventListActionQuery query)
            {
                auto owner = weak.get();
                auto target = state.lock();
                if (owner && target && owner->m_actionHints)
                {
                    target->HintAttachments.emplace_back(owner->m_actionHints, element, [weak, state, query = std::move(query)](auto const& context)
                    {
                        auto window = weak.get();
                        auto current = state.lock();
                        if (!window || !current || window->m_eventList != current || !current->Matches(window->m_document)) { return seq::status::Hints{}; }
                        auto const actions = query(context.Source);
                        using seq::status::Gesture;
                        seq::status::Hints hints;
                        if (actions.CellEditor)
                        {
                            hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintSelectText"));
                            if (actions.CellEditorFocused)
                            {
                                hints.push_back(Gesture(L"ActionHintEnter", L"ActionHintSaveCell"));
                                hints.push_back(Gesture(L"ActionHintEscape", L"ActionHintCancelCell"));
                                hints.push_back(Gesture(context.Shift ? L"ActionHintShiftTab" : L"ActionHintTab",
                                    context.Shift ? L"ActionHintPreviousCell" : L"ActionHintNextCell"));
                                hints.push_back(Gesture(L"ActionHintUpDown", L"ActionHintAnotherRow"));
                            }
                            return hints;
                        }
                        if (actions.Row)
                        {
                            hints.push_back(Gesture(L"ActionHintClick", L"ActionHintSelectEvent"));
                            if (actions.EditCell || actions.Jump)
                            {
                                hints.push_back(Gesture(L"ActionHintDoubleClick", actions.EditCell ? L"ActionHintEditEventValue" : L"ActionHintJumpEvent"));
                            }
                            if (context.FocusWithin && actions.Selected)
                            {
                                if (actions.EditRow) { hints.push_back(Gesture(L"ActionHintEnterF2", L"ActionHintEditEventValue")); }
                                if (actions.Jump) { hints.push_back(Gesture(actions.EditRow ? L"ActionHintCtrlEnter" : L"ActionHintEnter", L"ActionHintJumpEvent")); }
                                if (actions.Delete) { hints.push_back(Gesture(L"ActionHintDelete", L"ActionHintDeleteEvents")); }
                            }
                        }
                        if (context.FocusWithin) { hints.push_back(Gesture(L"ActionHintCtrlF", L"ActionHintFindEvents")); }
                        return hints;
                    });
                }
            };

            callbacks.CurrentTick = [weak]() -> std::optional<int64_t>
            {
                if (auto const strong = weak.get())
                {
                    return strong->m_position;
                }

                return std::nullopt;
            };

            callbacks.Jump = [weak](midiapp::EventListRow const& row)
            {
                if (auto const strong = weak.get(); strong && strong->m_eventList && strong->m_eventList->Matches(strong->m_document))
                {
                    strong->SetPosition(row.Tick);
                }
            };

            // Picking a note shows it picked in the piano roll too, when its clip is open there.
            callbacks.Selected = [weak](midiapp::EventListRow const& row)
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_eventList == nullptr || strong->m_eventList->List == nullptr ||
                    !strong->m_eventList->Matches(strong->m_document))
                {
                    return;
                }

                auto const& sources = strong->m_eventList->List->Sources;

                if (row.Source >= sources.size())
                {
                    return;
                }

                auto const& source = sources[row.Source];

                if (source.Kind != seq::EventSourceKind::Note || source.Clip >= strong->m_doc.Clips.size())
                {
                    return;
                }

                auto const& clip = strong->m_doc.Clips[source.Clip];

                if (source.Item >= clip.Notes.size())
                {
                    return;
                }

                strong->SelectNoteInOpenEditors(clip.Id, clip.Notes[source.Item]);
            };

            callbacks.EditFields = [weak](midiapp::EventListRow const& row)
            {
                midiapp::EventListEditFields fields{};
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_eventList == nullptr || strong->m_eventList->List == nullptr)
                {
                    return fields;
                }

                auto const& state = *strong->m_eventList;

                if (!state.Matches(strong->m_document) || row.Source >= state.List->Sources.size())
                {
                    fields.ReadOnlyReason = res::GetString(L"EventListReadOnlyStale");
                    return fields;
                }

                auto const& source = state.List->Sources[row.Source];

                for (auto const& field : seq::EditableEventFields(strong->m_doc, source))
                {
                    fields.Fields.push_back(midiapp::EventListEditField{
                        static_cast<uint32_t>(field.Field),
                        res::GetString(FieldNameKey(field.Field)),
                        winrt::hstring{ field.Text },
                        FieldColumn(field.Field),
                        res::GetString(CellNameKey(field.Field)) });
                }

                if (fields.Fields.empty())
                {
                    fields.ReadOnlyReason = res::GetString(ReadOnlyKey(source.Kind));
                }

                return fields;
            };

            callbacks.ApplyEdit = [weak](midiapp::EventListRow const& row, std::vector<midiapp::EventListFieldValue> const& values) -> std::wstring
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_eventList == nullptr || strong->m_eventList->List == nullptr)
                {
                    return {};
                }

                auto const state = strong->m_eventList;

                if (!state->Matches(strong->m_document) || row.Source >= state->List->Sources.size())
                {
                    strong->RefreshEventList();
                    return std::wstring{ res::GetString(L"EventListProblemGone") };
                }

                std::vector<seq::EventFieldText> typed{};

                for (auto const& value : values)
                {
                    typed.push_back(seq::EventFieldText{ static_cast<seq::EventField>(value.Id), value.Text });
                }

                auto const source = state->List->Sources[row.Source];
                auto result = seq::EditEvent(strong->m_doc, source, typed);

                switch (result.Problem)
                {
                case seq::EventEditProblem::None:
                    break;

                case seq::EventEditProblem::NothingChanged:
                    return {};

                case seq::EventEditProblem::Gone:
                    strong->RefreshEventList();
                    return std::wstring{ res::GetString(L"EventListProblemGone") };

                case seq::EventEditProblem::NotANumber:
                    if (result.Field == seq::EventField::Time)
                    {
                        return std::wstring{ res::GetString(L"EventListProblemTime") };
                    }

                    return std::wstring{ res::FormatString(L"EventListProblemNotANumberFormat", std::wstring{ res::GetString(FieldNameKey(result.Field)) }) };

                case seq::EventEditProblem::OutOfRange:
                    return std::wstring{ res::FormatString(L"EventListProblemOutOfRangeFormat", std::wstring{ res::GetString(FieldNameKey(result.Field)) }) };

                case seq::EventEditProblem::OutsideClip:
                    return std::wstring{ res::GetString(L"EventListProblemOutsideClip") };

                default:
                    return std::wstring{ res::GetString(L"EventListProblemReadOnly") };
                }

                if (strong->m_readOnly)
                {
                    strong->ShowMessage(res::GetString(L"ReadOnlyEdit"));
                }

                for (auto const& change : result.Changes)
                {
                    change->Apply(strong->m_doc);
                }

                strong->Commit(std::wstring{ res::GetString(L"UndoEditEvent") }, std::move(result.Changes));
                strong->RefreshEventList();

                // Picks the edited event again, where it is now: the same note or message, not
                // another one at the same time.
                if (state->List != nullptr && state->Window != nullptr)
                {
                    if (auto const found = seq::FindEditedEventRow(strong->m_doc, *state->List, source, result))
                    {
                        state->Window->SelectRow(found.value());
                    }
                }

                return {};
            };

            callbacks.DeleteRows = [weak](std::vector<midiapp::EventListRow> const& rows) -> std::wstring
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_eventList == nullptr || strong->m_eventList->List == nullptr)
                {
                    return {};
                }

                auto const state = strong->m_eventList;

                if (!state->Matches(strong->m_document))
                {
                    strong->RefreshEventList();
                    return std::wstring{ res::GetString(L"EventListProblemGone") };
                }

                std::vector<seq::EventSource> sources{};

                for (auto const& row : rows)
                {
                    if (row.Source < state->List->Sources.size())
                    {
                        sources.push_back(state->List->Sources[row.Source]);
                    }
                }

                auto result = seq::DeleteEvents(strong->m_doc, sources);

                if (result.Changes.empty())
                {
                    return std::wstring{ res::GetString(L"EventListNothingDeleted") };
                }

                if (strong->m_readOnly)
                {
                    strong->ShowMessage(res::GetString(L"ReadOnlyEdit"));
                }

                for (auto const& change : result.Changes)
                {
                    change->Apply(strong->m_doc);
                }

                strong->Commit(std::wstring{ res::GetString(L"UndoDeleteEvents") }, std::move(result.Changes));
                strong->RefreshEventList();

                return result.Skipped == 0
                    ? std::wstring{ res::FormatString(L"EventListDeletedFormat", result.Deleted) }
                    : std::wstring{ res::FormatString(L"EventListDeletedSkippedFormat", result.Deleted, result.Skipped) };
            };

            callbacks.ScopeChanged = [weak](int32_t scope)
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_eventList == nullptr)
                {
                    return;
                }

                strong->m_eventList->Scope = scope == ScopeTracks ? ScopeTracks : ScopeSong;
                seq::AppSettings::Current().WriteNamedValue(ScopeSetting, static_cast<uint32_t>(strong->m_eventList->Scope));
                strong->RefreshEventList();
            };

            // Builds the list again once the document or the selected tracks stop changing.
            callbacks.Heartbeat = [weak]()
            {
                auto const strong = weak.get();

                if (strong == nullptr || strong->m_eventList == nullptr)
                {
                    return;
                }

                auto& state = *strong->m_eventList;
                auto tracks = state.Scope == ScopeTracks ? strong->SelectedTrackIds() : std::vector<std::wstring>{};

                if (state.Matches(strong->m_document) && state.BuiltTracks == tracks)
                {
                    return;
                }

                auto const now = std::chrono::steady_clock::now();

                if (state.SeenVersion != strong->m_version || state.SeenTracks != tracks)
                {
                    state.SeenVersion = strong->m_version;
                    state.SeenTracks = std::move(tracks);
                    state.ChangedAt = now;
                    return;
                }

                // Not while a drag is still changing things, or while a value is typed in a row:
                // new rows would take its box away.
                if (now - state.ChangedAt >= RebuildDelay && !strong->GestureActive() &&
                    (state.Window == nullptr || !state.Window->IsEditing()))
                {
                    strong->RefreshEventList();
                }
            };

            callbacks.Closed = [weak]()
            {
                auto const strong = weak.get();

                if (strong == nullptr)
                {
                    return;
                }

                // Later: the window is still raising its own Closed event.
                strong->DispatcherQueue().TryEnqueue([weak]()
                {
                    if (auto const inner = weak.get(); inner != nullptr && inner->m_eventList != nullptr &&
                        (inner->m_eventList->Window == nullptr || !inner->m_eventList->Window->IsOpen()))
                    {
                        inner->m_eventList = nullptr;
                    }
                });
            };

            state->Window = std::make_shared<midiapp::EventListWindow>();

            auto strings = midiapp::MakeEventListStrings([](std::wstring_view key) { return res::GetString(key); });
            bool const opened = standalone ? state->Window->Open(std::move(options), std::move(strings), std::move(callbacks)) :
                state->Window->CreateContent(std::move(options), std::move(strings), std::move(callbacks)) != nullptr;
            if (!opened)
            {
                m_eventList = nullptr;
                throw winrt::hresult_error(E_FAIL);
            }

            if (m_actionHints)
            {
                state->HintAttachments.emplace_back(m_actionHints, state->Window->Content(),
                    [](seq::status::Context const& context) { return seq::status::Native(context).value_or(seq::status::Hints{}); });
            }
            RefreshEventList();
        }
        catch (...)
        {
            CloseEventList();
            throw;
        }
    }

    void MainWindow::RefreshEventList() noexcept
    {
        try
        {
            if (m_eventList == nullptr || m_eventList->Window == nullptr || !m_eventList->Window->IsOpen())
            {
                return;
            }

            auto& state = *m_eventList;
            auto tracks = state.Scope == ScopeTracks ? SelectedTrackIds() : std::vector<std::wstring>{};

            seq::EventListWords words{};
            words.TempoRow = res::GetString(L"EventListTempoRow");
            words.HarmonyRow = res::GetString(L"EventListHarmonyRow");
            words.LyricsRow = res::GetString(L"EventListLyricsRow");
            words.TypeTempo = res::GetString(L"EventListTypeTempo");
            words.TypeMeter = res::GetString(L"EventListTypeMeter");
            words.TypeKey = res::GetString(L"EventListTypeKey");
            words.TypeChord = res::GetString(L"EventListTypeChord");
            words.TypeLyric = res::GetString(L"EventListTypeLyric");
            words.TypeAutomation = res::GetString(L"EventListTypeAutomation");
            words.TempoFormat = res::GetString(L"EventListTempoFormat");
            words.TempoRampFormat = res::GetString(L"EventListTempoRampFormat");
            words.Startup = res::GetString(L"EventListStartup");
            words.AutomationFormat = res::GetString(L"EventListAutomationFormat");
            words.Note = res::GetString(L"EventListSequencerNote");
            words.KeyName = [this](seq::KeyChange const& key) { return std::wstring{ KeyDisplayName(key) }; };
            words.LaneName = [this](seq::AutomationLane const& lane, seq::Track const& track) { return LaneName(lane, &track); };
            words.LengthText = [](int64_t ticks) { return seq::LengthLabel(ticks); };

            auto list = std::make_shared<seq::SequenceEventList>(seq::BuildEventList(m_doc, tracks, words));

            // The words that call back into this window aren't needed after the build.
            list->Snapshot.LengthText = [](int64_t ticks) { return seq::LengthLabel(ticks); };

            state.List = list;
            state.BuiltVersion = m_version;
            state.BuiltDocument = m_document.Id();
            state.SeenVersion = m_version;
            state.BuiltTracks = tracks;
            state.SeenTracks = std::move(tracks);

            state.Window->SetSnapshot(std::shared_ptr<midiapp::EventListSnapshot const>(list, &list->Snapshot));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fill the event list.")
    }

    void MainWindow::CloseEventList() noexcept
    {
        try
        {
            if (auto const state = std::exchange(m_eventList, nullptr); state != nullptr && state->Window != nullptr)
            {
                state->Window->Close();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the event list.")
    }
}
