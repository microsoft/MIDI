// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "BeatDetect.h"
#include "ClipEditorTabs.h"
#include "ClipLaneStrip.h"
#include "GeneratorKinds.h"
#include "GeneratorView.h"
#include "LivePreview.h"
#include "NoteExpression.h"
#include "NoteField.h"
#include "NoteTools.h"
#include "PatternEditor.h"
#include "PianoRoll.h"
#include "PreviewVoices.h"
#include "SequenceEdits.h"
#include "SequenceArpeggiator.h"
#include "SequenceUndo.h"
#include "ThemeCanvas.h"
#include "ThemePlates.h"
#include "SequencerControlRow.h"
#include "StatusHints.h"

namespace winrt::midisequencer::implementation
{
    namespace seq = ::midisequencer;
    struct MainWindow;
    struct ClipEditorWidgets;
    class ClipEditorController;

    // The window owns the document. An event or coroutine can hold both it and its own
    // presenter without putting a strong reference to either in a XAML event delegate.
    struct ClipEditorRef
    {
        xaml::Window Window{ nullptr };
        std::shared_ptr<ClipEditorController> Pane;
        ClipEditorController* View{};

        explicit operator bool() const noexcept { return View != nullptr; }
        bool operator==(_In_ std::nullptr_t) const noexcept { return View == nullptr; }
        ClipEditorController* operator->() const noexcept { return View; }
        ClipEditorController& operator*() const noexcept { return *View; }
    };

    class ClipEditorWeak
    {
    public:
        ClipEditorRef get() const noexcept;
        bool operator()() const noexcept { return static_cast<bool>(get()); }
    private:
        friend class ClipEditorController;
        winrt::weak_ref<xaml::Window> m_owner{};
        std::weak_ptr<ClipEditorController> m_view{};
        bool m_separate{};
    };

    class ClipEditorController
    {
        friend struct MainWindow;
        friend struct ClipEditorWidgets;
        friend class ClipEditorWeak;

    public:
        ClipEditorController();
        ~ClipEditorController();
        ClipEditorController(_In_ ClipEditorController const&) = delete;
        ClipEditorController& operator=(_In_ ClipEditorController const&) = delete;

        static std::shared_ptr<ClipEditorController> Create(_In_ MainWindow& owner, _In_ seq::ClipEditorTarget const& target);
        seq::CommandResult Finish();
        void Retire() noexcept;
        xaml::FrameworkElement Root() const noexcept;
        seq::CommandContext CaptureContext() const;

#include "ClipEditorControllerMembers.h"

    private:
        MainWindow& App() const noexcept;
        ClipEditorWeak WeakEditor() const noexcept;
        ClipEditorRef KeepEditor() const noexcept;
        ClipEditorWidgets& Widgets() const;
        std::wstring const& ClipId() const noexcept;
        std::wstring const& TrackId() const noexcept;
        controls::Grid ResourceRoot() const;
        xaml::FrameworkElement EditorContent() const;
        winrt::Microsoft::UI::Dispatching::DispatcherQueue EditorQueue() const;
        void InitializePane();
        void BindEditorStatusHints(_In_ xaml::UIElement const& element);
        void AttachEditorStatusHints(_In_ xaml::UIElement const& element, _In_ docking::ui::ActionHintAttachment::ContextProvider provider, _In_ bool clipBound = true);
        seq::status::Hints EditorStatusHints(_In_ seq::status::Context const& context);
        std::vector<docking::ui::ActionHintAttachment> m_editorHintAttachments;
        void InitializeControlRows();
        void QueueControlRows(_In_ bool force = false) noexcept;
        void ArrangeControlRows(_In_ bool force);
        void AppendControlGroup(_In_ controls::StackPanel const& host, _In_ xaml::FrameworkElement const& control);
        struct ControlRow
        {
            controls::Panel Host{ nullptr };
            std::unique_ptr<seq::SequencerControlRow> Row;
            bool Tools{};
        };
        std::vector<ControlRow> m_controlRows;
        bool m_controlRowsQueued{};
        bool m_controlRowsForce{};
        bool m_controlRowsArranging{};
        bool m_controlRowsDeferred{};
        foundation::IInspectable m_controlRowsPointerReleased{ nullptr };
        foundation::IInspectable m_controlRowsKeyReleased{ nullptr };
        double m_controlHeaderWidth{};
        double m_controlToolsWidth{};
        double m_contentMinHeight{ 146 };
        xaml::FrameworkElement::SizeChanged_revoker m_scrollbarSizeChanged;
        void RefreshPaneResources();
        void DisconnectPaneAppearance() noexcept;
        xaml::ResourceDictionary m_templates{ nullptr };
        xaml::ResourceDictionary m_templateResources{ nullptr };
        xaml::ResourceDictionary m_contentResources{ nullptr };
        winrt::event_token m_appearanceChanged{};
        static bool IsExpressionTool(_In_ NoteTool tool) noexcept { return tool == NoteTool::Glide || tool == NoteTool::Vibrato; }
        bool InGesture() const noexcept;
        bool HasFocusedField() const;
        void ResumePaneRefresh();
        bool m_refreshAfterField{};
        bool m_waitingForEditorSize{ true };
        std::optional<uint64_t> m_selectionVersion;
        // After the High-resolution values setting changes.
        void RedrawValues();
        void SelectNotes(_In_ std::vector<seq::Note> notes);
        struct SliderEdit
        {
            bool Held{};
            std::function<void(bool)> Finish;
        };
        std::vector<std::weak_ptr<SliderEdit>> m_sliderEdits{};
        seq::FocusedPart Focus() const;
        void SetUpEditorPlates();
        void ApplyEditorPlates();
        bool m_editorPlatesQueued{};
        themeengine::PlateLayer m_noteToolPlates{};
        uint64_t m_ownedListenToken{};
        bool QueueEditorEdit(_In_ std::function<void()> edit);
        bool m_finishingEdits{};
        seq::ClipEditorPendingEdits m_pendingEdits{};
        void BindGeneratorTextField(_In_ controls::TextBox const& box, _In_ std::function<bool(winrt::hstring const&)> commit);
        winrt::weak_ref<controls::TextBox> m_editField{};
        winrt::weak_ref<controls::TextBox> m_wordsBox{};
        std::function<seq::CommandResult()> m_finishField{};
        void AuditionNote(_In_ uint8_t note, _In_ bool on) noexcept;
        std::optional<seq::PreviewVoice> m_auditionVoice{};

        void CloseEditor();
        void AttachGeneratorControllerMenu(_In_ xaml::UIElement const& element, _In_ std::wstring const& target);
        seq::CommandResult ApplyRollEdit(_In_ std::optional<seq::RollEdit> edit);
        seq::CommandResult ApplyPatternEdit(_In_ std::optional<seq::PatternEdit> edit);
        seq::CommandResult EditPattern(_In_ std::wstring const& name, _In_ std::function<void(seq::PatternSettings&)> const& edit);
        void CopyPatternLaneSteps(_In_ size_t lane);
        void PastePatternLaneSteps(_In_ size_t lane, _In_ bool asNewLane);
        seq::CommandContext PatternLaneContext(_In_ size_t lane) const;
        seq::CommandContext PatternEventLaneContext(_In_ size_t lane) const;

        MainWindow* m_owner{};
        bool m_retired{};
        seq::ClipEditorTarget m_target{};
        std::weak_ptr<ClipEditorController> m_self{};
        mutable std::unique_ptr<ClipEditorWidgets> m_widgets;
    };
}
