// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"
#include "ChoiceList.h"
#include "GeneratorControls.h"
#include "SequencerResources.h"
#include "StringResources.h"
#include <winrt/Windows.Globalization.NumberFormatting.h>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    ClipEditorController::ClipEditorController() = default;
    ClipEditorController::~ClipEditorController() { DisconnectPaneAppearance(); }

    MainWindow& ClipEditorController::App() const noexcept
    {
        return m_owner ? *m_owner : static_cast<MainWindow&>(*const_cast<ClipEditorController*>(this));
    }

    ClipEditorWeak ClipEditorController::WeakEditor() const noexcept
    {
        ClipEditorWeak weak;
        weak.m_owner = winrt::make_weak(App().get_strong().as<xaml::Window>());
        weak.m_separate = m_owner != nullptr;
        weak.m_view = m_self;
        return weak;
    }

    ClipEditorRef ClipEditorWeak::get() const noexcept
    {
        auto window = m_owner.get();
        if (!window) { return {}; }
        auto& owner = *winrt::get_self<MainWindow>(window.as<winrt::midisequencer::MainWindow>());
        if (owner.m_closing) { return {}; }
        if (!m_separate) { return { std::move(window), {}, &owner }; }
        auto view = m_view.lock();
        if (!view || view->m_retired || !owner.m_clipEditors.FindTarget(view->m_target)) { return {}; }
        auto ptr = view.get();
        return { std::move(window), std::move(view), ptr };
    }

    ClipEditorRef ClipEditorController::KeepEditor() const noexcept { return WeakEditor().get(); }

    ClipEditorWidgets& ClipEditorController::Widgets() const
    {
        if (!m_widgets) { m_widgets = std::make_unique<ClipEditorWidgets>(App()); }
        return *m_widgets;
    }

    std::wstring const& ClipEditorController::ClipId() const noexcept
    {
        return m_owner ? m_target.Context.ClipId : App().m_editorClipId;
    }

    std::wstring const& ClipEditorController::TrackId() const noexcept
    {
        return m_owner ? m_target.Context.TrackId : App().m_editorTrackId;
    }

    controls::Grid ClipEditorController::ResourceRoot() const { return App().RootGrid(); }
    xaml::FrameworkElement ClipEditorController::EditorContent() const { return Widgets().EditorPanel; }
    winrt::Microsoft::UI::Dispatching::DispatcherQueue ClipEditorController::EditorQueue() const { return App().DispatcherQueue(); }
    xaml::FrameworkElement ClipEditorController::Root() const noexcept { return m_widgets ? m_widgets->EditorPanel : nullptr; }

    _Use_decl_annotations_
    std::shared_ptr<ClipEditorController> ClipEditorController::Create(MainWindow& owner, seq::ClipEditorTarget const& target)
    {
        auto stage = L"validateTarget";
        seq::TraceOperation(L"clip.editor.create", L"begin");
        try
        {
            if (!owner.m_clipEditors.FindTarget(target)) { winrt::throw_hresult(RO_E_CLOSED); }

            stage = L"createController";
            auto view = std::make_shared<ClipEditorController>();
            view->m_owner = &owner;
            view->m_self = view;
            view->m_target = target;

            stage = L"loadTemplateDictionary";
            xaml::ResourceDictionary templates{};
            templates.Source(foundation::Uri{ L"ms-appx:///ClipEditorTemplate.xaml" });
            stage = L"mergeTemplateResources";
            auto const resources = owner.RootGrid().Resources();
            view->m_templates = templates;
            view->m_templateResources = seq::CopySequencerResources(resources);
            templates.MergedDictionaries().Append(view->m_templateResources);
            stage = L"findTemplate";
            auto const editorTemplate = templates.Lookup(winrt::box_value(L"ClipEditorPaneTemplate")).as<xaml::DataTemplate>();
            stage = L"loadTemplateContent";
            auto const contents = editorTemplate.LoadContent().as<controls::Grid>();
            stage = L"mergeContentResources";
            view->m_contentResources = seq::CopySequencerResources(resources);
            contents.Resources().MergedDictionaries().Append(view->m_contentResources);
            stage = L"bindWidgets";
            view->m_widgets = std::make_unique<ClipEditorWidgets>(contents, target.Context.ClipId);
            stage = L"initializePane";
            view->InitializePane();
            seq::TraceOperation(L"clip.editor.create", L"complete");
            return view;
        }
        catch (winrt::hresult_error const& ex)
        {
            seq::TraceOperationFailure(L"clip.editor.create", stage, static_cast<HRESULT>(ex.code()));
            MIDIAPP_LOG_HRESULT_EXCEPTION(ex, L"Unable to create a clip editor pane.");
            throw;
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"clip.editor.create", stage, LOG_CAUGHT_EXCEPTION());
            throw;
        }
    }

    canvasXaml::CanvasControl ClipEditorController::MakeEditorCanvas()
    {
        auto const weak = WeakEditor();
        canvasXaml::CanvasControl editorCanvas{};
        editorCanvas.ClearColor(winrt::Microsoft::UI::Colors::Transparent());
        themeengine::KeepWholePixels(editorCanvas);
        editorCanvas.IsTabStop(true);
        automation::AutomationProperties::SetName(editorCanvas, res::GetString(L"EditorCanvasName"));
        automation::AutomationProperties::SetAutomationId(editorCanvas, winrt::hstring{ L"EditorCanvas@pane.clipEditor:" + ClipId() });
        editorCanvas.Draw([weak](auto const& sender, auto const& args)
        {
            if (auto view = weak.get())
            {
                try
                {
                    view->m_steadyEditor.Draw(sender, args, [&](canvas::CanvasDrawingSession const& ds)
                    {
                        auto const width = static_cast<float>(sender.ActualWidth());
                        auto const height = static_cast<float>(sender.ActualHeight());
                        if (view->EditorShowsPattern()) { view->m_pattern.Draw(ds, width, height); }
                        else { view->DrawNotesEditor(ds, width, height); }
                    });
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to draw a clip editor pane.")
            }
        });
        editorCanvas.PointerPressed([weak](auto&&, auto const& args) { if (auto v = weak.get()) { v->OnEditorPressed(args); } });
        editorCanvas.PointerMoved([weak](auto&&, auto const& args) { if (auto v = weak.get()) { v->OnEditorMoved(args); } });
        editorCanvas.PointerReleased([weak](auto&&, auto const& args) { if (auto v = weak.get()) { v->OnEditorReleased(args); } });
        editorCanvas.PointerCaptureLost([weak](auto&&, auto const& args) { if (auto v = weak.get()) { v->OnEditorReleased(args); } });
        editorCanvas.PointerExited([weak](auto&&, auto&&) { if (auto v = weak.get()) { v->UpdatePlayedHover({ -1, -1 }); } });
        editorCanvas.PointerWheelChanged([weak](auto&&, auto const& args) { if (auto v = weak.get()) { v->OnEditorWheel(args); } });
        editorCanvas.ContextRequested([weak](auto&&, auto const& args) { if (auto v = weak.get()) { v->OnEditorContextRequested(args); } });
        editorCanvas.KeyDown([weak](auto&&, auto const& args) { if (auto v = weak.get()) { v->OnEditorKeyDown(args); } });
        editorCanvas.SizeChanged([weak](auto&&, auto const& args)
        {
            if (auto view = weak.get())
            {
                if (args.NewSize().Height > 1 && std::exchange(view->m_waitingForEditorSize, false)) { view->RestoreClipEditorView(); }
                else { view->InvalidateEditor(); }
                view->QueueControlRows();
            }
        });
        WireRollViewCanvas(editorCanvas);

        // Replaced when it stops drawing while it's shown (ThemeCanvas.h).
        themeengine::WatchCanvas(editorCanvas, L"clipEditor", [weak](canvasXaml::CanvasControl const& stale)
        {
            try
            {
                auto const view = weak.get();
                if (!view || view->m_retired || stale != view->m_editorCanvas) { return themeengine::CanvasReplacement::NotNeeded; }

                // A new canvas would lose a drag on the notes, or a value being dragged.
                if (view->InGesture()) { return themeengine::CanvasReplacement::Deferred; }
                auto const fresh = view->MakeEditorCanvas();
                if (!themeengine::ReplaceCanvas(stale, fresh)) { return themeengine::CanvasReplacement::Failed; }
                view->m_editorCanvas = fresh;
                view->InvalidateEditor();
                return themeengine::CanvasReplacement::Replaced;
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to replace a clip editor's canvas.")
            return themeengine::CanvasReplacement::Failed;
        });
        BindEditorStatusHints(editorCanvas);
        return editorCanvas;
    }

    void ClipEditorController::InitializePane()
    {
        seq::TraceOperation(L"clip.editor.initialize", L"createCanvas");
        auto const weak = WeakEditor();
        m_editorCanvas = MakeEditorCanvas();
        AttachEditorStatusHints(EditorContent(), [](auto const& context) { return seq::status::Native(context).value_or(seq::status::Hints{}); }, false);
        Widgets().EditorCanvasHost.Children().Append(m_editorCanvas);
        seq::TraceOperation(L"clip.editor.initialize", L"configureRoll");
        m_roll.SetPalette(&App().m_palette);
        m_roll.SetSnap(seq::AppSettings::Current().SnapTicks());
        m_clipLanes.SetPalette(&App().m_palette);
        seq::RollStrings strings{};
        strings.Velocity = res::GetString(L"LaneVelocity");
        strings.RawVelocity = res::GetString(L"LaneVelocity16");
        strings.SevenBitVelocity = res::GetString(L"LaneVelocity7");
        strings.PercentVelocity = res::GetString(L"LaneVelocityPercent");
        strings.EmptyClip = res::GetString(L"EditorNoClip");
        strings.CopyNotes = res::GetString(L"UndoCopyNotes");
        strings.ResizeStart = res::GetString(L"UndoNoteStart");
        m_roll.SetStrings(strings);
        seq::TraceOperation(L"clip.editor.initialize", L"setUpRollView");
        SetUpRollView();
        seq::TraceOperation(L"clip.editor.initialize", L"initializePattern");
        InitializePatternEditor();
        seq::TraceOperation(L"clip.editor.initialize", L"initializeGenerator");
        InitializeGeneratorEditor();
        seq::TraceOperation(L"clip.editor.initialize", L"configureControls");
        AttachGeneratorControllerMenu(Widgets().GeneratorStepSizeCombo, seq::GeneratorControlRate);
        seq::TraceOperation(L"clip.editor.initialize", L"restoreView");
        RestoreClipEditorView();
        seq::TraceOperation(L"clip.editor.initialize", L"bindEvents");
        Widgets().Bind(*this);
        seq::TraceOperation(L"clip.editor.initialize", L"initializeControlRows");
        InitializeControlRows();
        Root().LostFocus([weak](auto&&, auto&&)
        {
            try { if (auto view = weak.get()) { view->ResumePaneRefresh(); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to resume a clip editor refresh.")
        });
        seq::TraceOperation(L"clip.editor.initialize", L"setUpAppearance");
        SetUpEditorPlates();
        ApplyEditorPlates();
        Root().ActualThemeChanged([weak](auto&&, auto&&)
        {
            // XAML is still passing the new theme down the pane. Restyling the header now changes
            // the tree it's walking, so the plates are applied once, just after.
            try
            {
                auto view = weak.get();
                if (!view || view->m_editorPlatesQueued) { return; }
                if (!view->EditorQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak]()
                {
                    try
                    {
                        if (auto pane = weak.get())
                        {
                            pane->m_editorPlatesQueued = false;
                            pane->ApplyEditorPlates();
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to change a clip editor's style.")
                }))
                {
                    MIDIAPP_LOG_WARNING(L"The dispatcher refused a clip editor style change.");
                    return;
                }
                view->m_editorPlatesQueued = true;
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change a clip editor's style.")
        });
        m_appearanceChanged = seq::AppSettings::Current().AppearanceApplied.add([weak](bool keysChanged)
        {
            try
            {
                if (auto view = weak.get())
                {
                    if (keysChanged) { view->RefreshPaneResources(); }
                    view->QueueControlRows(true);
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                if (auto view = weak.get()) { view->App().ReportShellEditorFailure(); }
            }
        });
        seq::TraceOperation(L"clip.editor.initialize", L"complete");
    }

    void ClipEditorController::RefreshPaneResources()
    {
        auto stage = L"copyResources";
        seq::TraceOperation(L"clip.editor.resources", L"begin");
        try
        {
            auto const root = Root();
            auto const source = ResourceRoot().Resources();
            auto nextTemplate = seq::CopySequencerResources(source);
            auto nextContent = seq::CopySequencerResources(source);
            auto const templates = m_templates.MergedDictionaries();
            auto const contents = root.Resources().MergedDictionaries();
            uint32_t templateIndex{};
            uint32_t contentIndex{};
            THROW_HR_IF(E_UNEXPECTED, !templates.IndexOf(m_templateResources, templateIndex) ||
                !contents.IndexOf(m_contentResources, contentIndex));

            stage = L"replaceTemplateResources";
            templates.SetAt(templateIndex, nextTemplate);
            m_templateResources = std::move(nextTemplate);
            stage = L"replaceContentResources";
            contents.SetAt(contentIndex, nextContent);
            m_contentResources = std::move(nextContent);

            stage = L"refreshThemeLookup";
            auto const requested = root.RequestedTheme();
            auto restoreTheme = wil::scope_exit([root, requested]() noexcept
            {
                try { root.RequestedTheme(requested); }
                MIDIAPP_CATCH_AND_LOG(L"Unable to restore a clip editor's requested theme.")
            });
            root.RequestedTheme(root.ActualTheme() == xaml::ElementTheme::Dark ? xaml::ElementTheme::Light : xaml::ElementTheme::Dark);
            root.RequestedTheme(requested);
            restoreTheme.release();
            seq::TraceOperation(L"clip.editor.resources", L"complete");
        }
        catch (winrt::hresult_error const& ex)
        {
            seq::TraceOperationFailure(L"clip.editor.resources", stage, static_cast<HRESULT>(ex.code()));
            MIDIAPP_LOG_HRESULT_EXCEPTION(ex, L"Unable to refresh a clip editor's resources.");
            throw;
        }
        catch (...)
        {
            seq::TraceOperationFailure(L"clip.editor.resources", stage, LOG_CAUGHT_EXCEPTION());
            throw;
        }
    }

    void ClipEditorController::DisconnectPaneAppearance() noexcept
    {
        auto const token = std::exchange(m_appearanceChanged, winrt::event_token{});
        if (!token) { return; }
        try { seq::AppSettings::Current().AppearanceApplied.remove(token); }
        MIDIAPP_CATCH_AND_LOG(L"Unable to disconnect a clip editor's appearance updates.")
    }

    seq::CommandResult ClipEditorController::Finish()
    {
        if (m_retired || !App().m_clipEditors.FindTarget(m_target)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
        if (InGesture()) { return seq::CommandNotAvailable(seq::GestureMessageKey); }
        auto const wasFinishing = std::exchange(m_finishingEdits, true);
        auto restore = wil::scope_exit([&] { m_finishingEdits = wasFinishing; });
        auto const root = Root().XamlRoot();
        auto const focused = root ? input::FocusManager::GetFocusedElement(root) : nullptr;
        if (focused && focused == m_editField.get() && m_finishField)
        {
            auto finishField = m_finishField;
            auto result = finishField();
            if (result.Status != seq::CommandStatus::Done) { return result; }
        }
        else if (focused && focused == Widgets().GeneratorSeedBox)
        {
            auto result = CommitGeneratorSeed();
            if (!result.IsDone()) { return result; }
        }
        else if (auto text = focused.try_as<controls::TextBox>(); text && !text.IsReadOnly() && text != m_wordsBox.get())
        {
            controls::NumberBox number{ nullptr };
            for (auto node = text.as<xaml::DependencyObject>(); node; node = media::VisualTreeHelper::GetParent(node))
            {
                if (!number) { number = node.try_as<controls::NumberBox>(); }
                if (node != Root()) { continue; }
                if (!number) { return seq::CommandNotAvailable(L"ClipEditorFinishField"); }

                // Value can lag the inner text until Enter or focus loss. Use the same parser as
                // the control, including its MIDI note/percent formatter, and fire ValueChanged once.
                auto const draft = text.Text();
                auto const formatter = number.NumberFormatter();
                if (std::isfinite(number.Value()) && formatter.FormatDouble(number.Value()) == draft) { break; }
                auto const parsed = formatter.as<winrt::Windows::Globalization::NumberFormatting::INumberParser>().ParseDouble(draft);
                if (!parsed) { return seq::CommandNotAvailable(L"ClipEditorFinishField"); }
                auto const value = parsed.Value();
                if (!std::isfinite(value) || value < number.Minimum() || value > number.Maximum())
                {
                    return seq::CommandNotAvailable(L"ClipEditorFinishField");
                }
                if (value != number.Value()) { number.Value(value); }
                break;
            }
        }
        if (m_retired || !App().m_clipEditors.FindTarget(m_target)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
        auto const sliders = m_sliderEdits;
        for (auto const& weak : sliders) { if (auto slider = weak.lock()) { slider->Finish(true); } }
        auto const words = WordsStillTyped(ClipId());
        m_pendingEdits.Finish();
        if (m_retired || !App().m_clipEditors.FindTarget(m_target)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
        FlushGeneratorText();
        if (m_retired || !App().m_clipEditors.FindTarget(m_target)) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
        if (words)
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());
            if (!clip || !clip->Generator || clip->Generator->Text != *words)
            {
                MIDIAPP_LOG_WARNING(L"The clip editor could not keep the pending generator text.");
                return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Pending generator text did not reach its clip.");
            }
        }
        SaveClipEditorView();
        return seq::CommandDone();
    }

    void ClipEditorController::Retire() noexcept
    {
        if (m_retired) { return; }
        m_retired = true;
        m_editorHintAttachments.clear();
        DisconnectPaneAppearance();
        m_scrollbarSizeChanged.revoke();
        m_controlRows.clear();
        try
        {
            if (m_controlRowsPointerReleased)
            {
                Root().RemoveHandler(xaml::UIElement::PointerReleasedEvent(), m_controlRowsPointerReleased);
                Root().RemoveHandler(xaml::UIElement::PointerCaptureLostEvent(), m_controlRowsPointerReleased);
                m_controlRowsPointerReleased = nullptr;
            }
            if (m_controlRowsKeyReleased)
            {
                Root().RemoveHandler(xaml::UIElement::KeyUpEvent(), m_controlRowsKeyReleased);
                m_controlRowsKeyReleased = nullptr;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to disconnect clip editor control layout events.")
        m_pendingEdits.Retire();
        m_finishField = {};
        try
        {
            for (auto const& weak : m_sliderEdits) { if (auto slider = weak.lock()) { slider->Finish(false); } }
            m_sliderEdits.clear();
            if (m_generatorTextTimer) { m_generatorTextTimer.Stop(); }
            if (m_ownedListenToken && m_ownedListenToken == App().m_noteListenToken) { App().StopNoteListen(); }
            if (App().m_controlLearnPane && App().m_controlLearnPane->m_view.lock().get() == this)
            {
                App().StopControllerLearn(false);
            }
            if (m_previewTimer) { m_previewTimer.Stop(); }
            if (m_auditionVoice) { AuditionNote(m_auditionVoice->Number, false); }
            m_generatorTextPending.reset();
            StopEditorPreview();
            ReleaseGeneratorCanvases(m_generatorCanvases);
            ReleaseGeneratorCanvases(m_generatorTiles);
            DropGeneratorRecovery();
            if (m_editorCanvas)
            {
                m_editorCanvas.ReleasePointerCaptures();
                m_editorCanvas.RemoveFromVisualTree();
            }
            m_generatorCanvases.clear();
            m_generatorTiles.clear();
            m_generatorFields.clear();
            m_fitGenerator = {};
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to release a clip editor pane.")
    }

    _Use_decl_annotations_
    void ClipEditorController::AuditionNote(uint8_t note, bool on) noexcept
    {
        if (!m_owner) { App().AuditionNote(note, on); return; }
        if (m_auditionVoice && (!on || m_auditionVoice->Number != note))
        {
            App().SendPreviewVoice(*m_auditionVoice, false);
            m_auditionVoice.reset();
        }
        if (auto track = EditorTrack(); on && track && !track->Destination.Endpoint.IsEmpty())
        {
            m_auditionVoice = seq::PreviewVoice{ track->Destination, note, 0xC000 };
            App().SendPreviewVoice(*m_auditionVoice, true);
        }
    }

    bool ClipEditorController::InGesture() const noexcept
    {
        return m_editorGesture || m_patternGesture || m_clipLaneGesture || m_editorPreviewing || m_ringDrag.Active || m_strumDrag.Active ||
            m_lifePaint.Active || m_rangeDrag.Active || m_velocityDrag.Active || m_roll.InGesture() ||
            m_pattern.InGesture() || m_clipLanes.InGesture() ||
            std::any_of(m_sliderEdits.begin(), m_sliderEdits.end(), [](auto const& weak) { auto slider = weak.lock(); return slider && slider->Held; });
    }

    bool ClipEditorController::HasFocusedField() const
    {
        auto const content = Root();
        auto const root = content ? content.XamlRoot() : nullptr;
        auto const focus = root ? input::FocusManager::GetFocusedElement(root) : nullptr;
        if (!focus || !focus.try_as<controls::TextBox>()) { return false; }
        for (auto node = focus.as<xaml::DependencyObject>(); node; node = media::VisualTreeHelper::GetParent(node))
        {
            if (node == content) { return true; }
        }
        return false;
    }

    _Use_decl_annotations_
    void ClipEditorController::BindGeneratorTextField(controls::TextBox const& box, std::function<bool(winrt::hstring const&)> commit)
    {
        auto const weak = WeakEditor();
        auto const field = winrt::make_weak(box);
        auto const kept = std::make_shared<winrt::hstring>(box.Text());
        m_generatorFields.push_back(GeneratorField{ field, kept });
        auto const finish = [weak, field, commit = std::move(commit), kept]()
        {
            try
            {
                auto view = weak.get();
                auto text = field.get();
                if (!view || !text) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                auto const draft = text.Text();
                if (*kept != draft)
                {
                    // A commit can rebuild the card and raise LostFocus inside this call.
                    auto previous = std::exchange(*kept, draft);
                    auto undo = wil::scope_exit([&] { *kept = std::move(previous); });
                    if (!commit(draft)) { return seq::CommandNotAvailable(L"ClipEditorFinishField"); }
                    undo.release();
                }
                return seq::CommandDone();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish a generator text field.")
            return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Finishing the generator text field threw.");
        };
        box.GotFocus([weak, field, finish](auto&&, auto&&)
        {
            try
            {
                if (auto view = weak.get()) { view->m_editField = field; view->m_finishField = finish; }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to focus a generator text field.")
        });
        box.LostFocus([finish](auto&&, auto&&) { finish(); });
        box.KeyDown([finish](auto&&, input::KeyRoutedEventArgs const& args)
        {
            if (args.Key() == winrt::Windows::System::VirtualKey::Enter) { args.Handled(true); finish(); }
        });
    }

    void ClipEditorController::ResumePaneRefresh()
    {
        if (m_controlRowsDeferred) { QueueControlRows(); }
        if (!m_refreshAfterField) { return; }
        if (!EditorQueue().TryEnqueue([weak = WeakEditor()]
        {
            if (auto view = weak.get(); view && view->m_refreshAfterField) { view->RefreshEditor(); }
        })) { MIDIAPP_LOG_WARNING(L"The dispatcher refused a clip editor refresh."); }
    }

    _Use_decl_annotations_
    bool ClipEditorController::QueueEditorEdit(std::function<void()> edit)
    {
        if (m_finishingEdits) { return m_pendingEdits.Add(std::move(edit)); }
        if (!EditorQueue().TryEnqueue([weak = WeakEditor()]
        {
            try
            {
                if (auto view = weak.get()) { view->m_pendingEdits.Finish(); }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to apply a pending clip editor change.")
        })) { return false; }
        return m_pendingEdits.Add(std::move(edit));
    }

    seq::FocusedPart ClipEditorController::Focus() const
    {
        auto const root = EditorContent().XamlRoot();
        if (root && input::FocusManager::GetFocusedElement(root) == m_editorCanvas)
        {
            return EditorShowsPattern() ? seq::FocusedPart::PatternEditor : seq::FocusedPart::ClipEditor;
        }
        return App().FocusedWindowPart(root);
    }

    seq::CommandContext ClipEditorController::CaptureContext() const
    {
        auto context = App().CaptureEditCommandContext(App().CaptureApplicationCommandContext());
        auto const target = App().m_clipEditors.Find(App().m_document.Id(), ClipId());
        if (!target || (m_owner && (m_retired || !App().m_clipEditors.FindTarget(m_target))))
        {
            context.Editor.reset();
            return context;
        }
        context.Editor = target->Context;
        context.GestureActive |= InGesture();
        context.FocusedPane = L"pane.clipEditor:" + ClipId();
        auto const root = EditorContent().XamlRoot();
        context.ShellTarget = App().m_shellCommandTargets.Capture(root);
        context.Focus = Focus();
        if (context.Focus == seq::FocusedPart::Text && App().m_nativeTextCommands)
        {
            context.NativeTextTarget = App().m_nativeTextCommands->Capture(root);
        }

        auto edit = std::make_shared<seq::EditCommandContext>(*context.Editing);
        if (m_owner) { edit->EditorTargetIsCurrent = WeakEditor(); }
        auto const clip = seq::FindClip(App().m_doc, ClipId());
        auto const placement = target->PlaybackPlacement(App().m_doc);
        edit->ClipSongTick = placement ? placement->Tick : 0;
        edit->ClipTick = RollPasteTick();
        edit->HasNotes = clip && !clip->Notes.empty();
        edit->NotesEditable = RollTakesPaste();
        edit->Notes = m_roll.Selection();
        edit->SelectedNoteCount = edit->Notes.size();
        edit->SelectedNotesEditor = context.Editor;
        edit->NoteLaneSelected = m_clipLanes.HasSelection();
        edit->PatternLaneId.clear();
        edit->PatternEventLaneId.clear();
        edit->PatternStep = 0;
        edit->PatternStepOn = false;
        edit->PatternCanAddLane = clip && clip->Pattern && clip->Pattern->Mode == seq::PatternMode::Drums &&
            clip->Pattern->Lanes.size() < seq::MaximumPatternLanes;
        edit->PatternCanAddEventLane = clip && clip->Pattern && clip->Pattern->EventLanes.size() < seq::MaximumPatternEventLanes;
        edit->PatternIsMelodic = clip && clip->Pattern && clip->Pattern->Mode == seq::PatternMode::Melodic;
        if (clip && clip->Pattern && m_pattern.HasSelection() && m_pattern.SelectedLane() < clip->Pattern->Lanes.size())
        {
            auto const& lane = clip->Pattern->Lanes[m_pattern.SelectedLane()];
            edit->PatternLaneId = lane.Id;
            edit->PatternStep = m_pattern.SelectedStep();
            edit->PatternStepOn = seq::FindStep(lane, edit->PatternStep) != nullptr;
        }
        else if (clip && clip->Pattern && m_pattern.HasEventSelection() && m_pattern.SelectedEventLane() < clip->Pattern->EventLanes.size())
        {
            // This editor's own event step, never the main editor's.
            auto const& lane = clip->Pattern->EventLanes[m_pattern.SelectedEventLane()];
            edit->PatternEventLaneId = lane.Id;
            edit->PatternStep = m_pattern.SelectedEventStep();
            edit->PatternStepOn = seq::FindEventStep(lane, edit->PatternStep) != nullptr;
        }
        context.Editing = std::move(edit);
        return context;
    }

    _Use_decl_annotations_
    seq::CommandResult ClipEditorController::ApplyRollEdit(std::optional<seq::RollEdit> edit)
    {
        if (!m_owner) { return App().ApplyRollEdit(std::move(edit)); }
        return App().ApplyRollEdit(std::move(edit), CaptureContext());
    }

    _Use_decl_annotations_
    seq::CommandResult ClipEditorController::ApplyPatternEdit(std::optional<seq::PatternEdit> edit)
    {
        return App().ApplyPatternEdit(std::move(edit), m_owner ? std::optional{ CaptureContext() } : std::nullopt);
    }

    _Use_decl_annotations_
    seq::CommandResult ClipEditorController::EditPattern(std::wstring const& name, std::function<void(seq::PatternSettings&)> const& edit)
    {
        return App().EditPattern(name, edit, m_owner ? std::optional{ CaptureContext() } : std::nullopt);
    }

    _Use_decl_annotations_
    void ClipEditorController::CopyPatternLaneSteps(size_t lane)
    {
        App().CopyPatternLaneSteps(lane, PatternLaneContext(lane));
    }

    _Use_decl_annotations_
    void ClipEditorController::PastePatternLaneSteps(size_t lane, bool asNewLane)
    {
        auto context = PatternLaneContext(lane);
        auto const addLane = asNewLane && !context.Editing->PatternIsMelodic;
        App().PastePatternLaneSteps(lane, addLane, std::move(context));
    }

    _Use_decl_annotations_
    seq::CommandContext ClipEditorController::PatternLaneContext(size_t lane) const
    {
        auto context = CaptureContext();
        context.Focus = seq::FocusedPart::PatternEditor;
        auto edit = std::make_shared<seq::EditCommandContext>(*context.Editing);
        auto const clip = seq::FindClip(App().m_doc, ClipId());
        edit->PatternLaneId = clip && clip->Pattern && lane < clip->Pattern->Lanes.size() ? clip->Pattern->Lanes[lane].Id : L"";
        // A note lane's menu acts on that lane even while an event step is selected.
        edit->PatternEventLaneId.clear();
        context.Editing = std::move(edit);
        return context;
    }

    _Use_decl_annotations_
    seq::CommandContext ClipEditorController::PatternEventLaneContext(size_t lane) const
    {
        auto context = CaptureContext();
        context.Focus = seq::FocusedPart::PatternEditor;
        auto edit = std::make_shared<seq::EditCommandContext>(*context.Editing);
        auto const clip = seq::FindClip(App().m_doc, ClipId());
        edit->PatternLaneId.clear();
        edit->PatternEventLaneId = clip && clip->Pattern && lane < clip->Pattern->EventLanes.size() ? clip->Pattern->EventLanes[lane].Id : L"";
        context.Editing = std::move(edit);
        return context;
    }

    void ClipEditorController::CloseEditor()
    {
        if (m_owner) { App().RequestCloseClipEditorPane(Root()); }
        else { App().CloseEditor(); }
    }

    _Use_decl_annotations_
    void ClipEditorController::AttachGeneratorControllerMenu(xaml::UIElement const& element, std::wstring const& target)
    {
        App().AttachControllerMenu(element, target, m_owner ? std::optional{ WeakEditor() } : std::nullopt);
    }

    _Use_decl_annotations_
    void MainWindow::ForEachClipEditorPane(std::function<void(ClipEditorController&)> const& update)
    {
        auto const panes = m_editorPanes;
        for (auto const& pane : panes)
        {
            if (!pane->m_retired && m_clipEditors.FindTarget(pane->m_target)) { update(*pane); }
        }
    }

    void MainWindow::RefreshEditor() noexcept
    {
        ClipEditorController::RefreshEditor();
        try
        {
            ForEachClipEditorPane([](auto& pane) { pane.RefreshEditor(); });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the open clip editors.")
    }

    void MainWindow::InvalidateEditor() noexcept
    {
        ClipEditorController::InvalidateEditor();
        try
        {
            ForEachClipEditorPane([](auto& pane)
            {
                pane.RefreshArpeggiatorPanel();
                pane.InvalidateEditor();
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to redraw the open clip editors.")
    }

    _Use_decl_annotations_
    bool MainWindow::SelectEditedNotes(std::wstring const& clipId, std::vector<seq::Note> notes,
        seq::EditCommandContext const* editing)
    {
        auto view = KeepEditor();
        if (editing && editing->EditorTargetIsCurrent)
        {
            // Use the very same lease that validated the command, not a new lookup by clip ID.
            auto const captured = editing->EditorTargetIsCurrent.target<ClipEditorWeak>();
            if (!captured) { return false; }
            view = captured->get();
        }
        if (!view || view->ClipId() != clipId) { return false; }
        view->SelectNotes(std::move(notes));
        return true;
    }

    _Use_decl_annotations_
    void ClipEditorController::SelectNotes(std::vector<seq::Note> notes)
    {
        m_roll.SetSelection(std::move(notes));
        UpdateNoteInspector();
        InvalidateEditor();
    }

    _Use_decl_annotations_
    void MainWindow::SelectNoteInOpenEditors(std::wstring clipId, seq::Note note)
    {
        if (m_editorClipId == clipId) { SelectNotes({ note }); }
        ForEachClipEditorPane([&](auto& pane)
        {
            if (pane.ClipId() == clipId) { pane.SelectNotes({ note }); }
        });
    }

    bool MainWindow::ClipEditorPaneGestureActive() const noexcept
    {
        return std::any_of(m_editorPanes.begin(), m_editorPanes.end(), [](auto const& view) { return !view->m_retired && view->InGesture(); });
    }

    seq::CommandResult MainWindow::TryFinishClipEditorEdits()
    {
        auto const panes = m_editorPanes;
        for (auto const& pane : panes)
        {
            if (pane->m_retired) { continue; }
            auto result = pane->Finish();
            if (!result.IsDone()) { return result; }
        }
        return seq::CommandDone();
    }

    _Use_decl_annotations_
    bool MainWindow::ClipEditorHasPendingWords(bool changedOnly) const
    {
        return std::any_of(m_editorPanes.begin(), m_editorPanes.end(), [&](auto const& pane)
        {
            if (pane->m_retired || !m_clipEditors.FindTarget(pane->m_target)) { return false; }
            auto const words = pane->WordsStillTyped(pane->ClipId());
            if (!changedOnly) { return static_cast<bool>(words); }
            auto const clip = words ? seq::FindClip(m_doc, pane->ClipId()) : nullptr;
            return clip && clip->Generator && clip->Generator->Text != *words;
        });
    }

    _Use_decl_annotations_
    xaml::FrameworkElement MainWindow::CreateClipEditorPane(seq::ClipEditorTarget const& target)
    {
        if (!m_reconcileClipEditorPane)
        {
            MIDIAPP_LOG_WARNING(L"The shell must register for clip editor target changes before opening a pane.");
            winrt::throw_hresult(E_UNEXPECTED);
        }
        auto view = ClipEditorController::Create(*this, target);
        auto root = view->Root();
        m_editorPanes.push_back(std::move(view));
        return root;
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::FinishClipEditorPaneEdit(xaml::FrameworkElement const& content)
    {
        for (auto const& view : m_editorPanes)
        {
            if (view->Root() == content) { auto retained = view; return retained->Finish(); }
        }
        return seq::CommandStale(seq::StaleReason::ObjectGone);
    }

    _Use_decl_annotations_
    void MainWindow::RetireClipEditorPane(xaml::FrameworkElement const& content) noexcept
    {
        auto const found = std::find_if(m_editorPanes.begin(), m_editorPanes.end(), [&](auto const& view) { return view->Root() == content; });
        if (found != m_editorPanes.end())
        {
            auto view = std::move(*found);
            m_editorPanes.erase(found);
            view->Retire();
        }
    }

    _Use_decl_annotations_
    std::optional<seq::CommandContext> MainWindow::ReadClipEditorPaneContext(xaml::FrameworkElement const& content) const
    {
        for (auto const& view : m_editorPanes)
        {
            if (view->Root() == content && !view->m_retired && m_clipEditors.FindTarget(view->m_target))
            {
                return view->CaptureContext();
            }
        }
        return std::nullopt;
    }

    _Use_decl_annotations_
    bool MainWindow::ClipEditorPaneTakesKey(xaml::FrameworkElement const& content, winrt::Windows::System::VirtualKey key, bool control) const noexcept
    {
        try
        {
            for (auto const& view : m_editorPanes)
            {
                if (view->Root() == content && !view->m_retired && m_clipEditors.FindTarget(view->m_target))
                {
                    seq::FocusState focus{ seq::FocusArea::Main, view->Focus(), view->m_patternStepByKeys && view->m_pattern.HasAnySelection() };
                    return !seq::WindowHandlesKey(seq::RouteKey(focus, { static_cast<uint32_t>(key), control }));
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to find the focused clip editor.")
        return false;
    }
}
