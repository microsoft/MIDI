// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "SequencerSettingsPages.h"
#include "SequencerSettingsCatalog.h"
#include "SettingsView.h"
#include "StringResources.h"
#include "ChoiceList.h"
#include "AppearanceFlyout.h"
#include "HighResolutionValuePanel.h"
#include "MiddleC.h"
#include "NoteSpelling.h"
#include "ThemeDefinition.h"

#include <utility>

namespace midisequencer::settingspages
{
    namespace res = ::midisequencer::resources;

    // Theme and Background, each this wide, on one row when there's room for both.
    constexpr double ThemeChoiceWidth{ 260 };
    constexpr double ThemeRowSpacing{ 16 };

    AppearanceSettingDefinition const& Definition(_In_ AppearanceSetting setting)
    {
        for (auto const& definition : AppearanceSettingsCatalog())
        {
            if (definition.Setting == setting) { return definition; }
        }
        winrt::throw_hresult(E_INVALIDARG);
    }

    uint32_t Number(_In_ AppearanceSettingsAdapter const& adapter, _In_ AppearanceSetting setting)
    {
        auto value = AppearanceSettingNumber(adapter.Current(setting));
        THROW_HR_IF(E_INVALIDARG, !value);
        return *value;
    }

    void SetAutomation(
        _In_ xaml::FrameworkElement const& element,
        _In_ std::wstring_view id,
        _In_ winrt::hstring const& name)
    {
        automation::AutomationProperties::SetAutomationId(element, winrt::hstring{ id });
        automation::AutomationProperties::SetName(element, name);
    }

    controls::TextBlock Text(_In_ std::wstring_view key)
    {
        // As wide as the Settings window lets it be, so it wraps only at the window's edge.
        controls::TextBlock text;
        text.Text(res::GetString(key));
        text.TextWrapping(xaml::TextWrapping::Wrap);
        text.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        return text;
    }

    controls::InfoBar Warning()
    {
        controls::InfoBar bar;
        bar.IsClosable(false);
        bar.Severity(controls::InfoBarSeverity::Warning);
        bar.IsOpen(false);
        bar.Visibility(xaml::Visibility::Collapsed);
        return bar;
    }

    void ShowWarning(_In_ controls::InfoBar const& bar, _In_ winrt::hstring const& message)
    {
        bar.Message(message);
        bar.IsOpen(!message.empty());
        bar.Visibility(message.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    }

    bool IsInside(_In_opt_ xaml::DependencyObject node, _In_ xaml::DependencyObject const& parent)
    {
        for (; node; node = media::VisualTreeHelper::GetParent(node))
        {
            if (node == parent) { return true; }
        }
        return false;
    }

    struct State final
    {
        struct Gesture
        {
            std::shared_ptr<AppearanceSettingsAdapter> Adapter;
            AppearanceEditToken Token;
            uint64_t Owner;
            uint64_t Serial;
        };

        explicit State(_In_ SequencerSettingsPagesHost host) : Host(std::move(host))
        {
            THROW_HR_IF(E_INVALIDARG, !Host.Adapter || !Host.Outputs || !Host.Report ||
                !Host.InvalidateCommands || !Host.Styles || !Host.MakeStylePreview ||
                !Host.UsualPerformanceFolder || !Host.PickPerformanceFolder);
        }

        std::shared_ptr<AppearanceSettingsAdapter> Adapter() const
        {
            THROW_HR_IF(RO_E_CLOSED, Closed);
            auto adapter = Host.Adapter();
            THROW_HR_IF(RO_E_CLOSED, !adapter);
            return adapter;
        }

        void Publish(_In_ CommandResult const& result) const noexcept
        {
            try
            {
                // Reporting may close the host. Still invalidate with the callback captured here.
                auto report = Host.Report;
                auto invalidate = Host.InvalidateCommands;
                try { if (report) { report(result); } }
                MIDIAPP_CATCH_AND_LOG(L"Unable to report a Settings page result.")
                try { if (invalidate) { invalidate(); } }
                MIDIAPP_CATCH_AND_LOG(L"Unable to invalidate Settings page command state.")
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to capture Settings page result callbacks.")
        }

        template<typename Operation>
        CommandResult Run(_In_ Operation&& operation)
        {
            if (Busy) { return CommandNotAvailable(GestureMessageKey); }
            Busy = true;
            auto restore = wil::scope_exit([this]() noexcept { Busy = false; });
            CommandResult result;
            try { result = operation(); }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                result = CommandFailed(UnexpectedFailureMessageKey, L"Unable to apply a Settings page edit.");
            }
            if (Edit && (!Edit->Adapter->ColorEditActive() || result.Status == CommandStatus::Stale))
            {
                Edit.reset();
            }
            Busy = false;
            restore.release();
            if (std::exchange(CancelPending, false) && Edit)
            {
                auto canceled = Finish(false);
                if (!canceled.IsDone()) { result = std::move(canceled); }
            }
            Publish(result);
            if (Closed && !Edit) { Host = {}; }
            return result;
        }

        CommandResult Change(_In_ AppearanceSetting setting, _In_ std::wstring_view value)
        {
            if (Closed) { return CommandCanceled(CanceledReason::Closing); }
            if (Edit)
            {
                auto finished = Finish(true);
                if (!finished.IsDone()) { return finished; }
            }
            // Hold the lease through reporting and command-state invalidation, not just Change.
            auto adapter = Adapter();
            return Run([&]() { return adapter->Change(Definition(setting).Key, value); });
        }

        CommandResult Begin(_In_ uint64_t owner, _Out_opt_ uint64_t* serial = nullptr)
        {
            if (serial) { *serial = 0; }
            if (Closed) { return CommandCanceled(CanceledReason::Closing); }
            if (Edit)
            {
                if (serial && Edit->Owner == owner) { *serial = Edit->Serial; }
                return Edit->Owner == owner ? CommandDone() : CommandNotAvailable(GestureMessageKey);
            }
            auto adapter = Adapter();
            return Run([&]()
            {
                AppearanceEditToken token;
                auto result = adapter->BeginColorEdit(token);
                if (result.IsDone())
                {
                    Edit = Gesture{ adapter, std::move(token), owner, ++NextGesture };
                    if (serial) { *serial = Edit->Serial; }
                }
                return result;
            });
        }

        CommandResult Preview(_In_ uint64_t owner, _In_ uint32_t argb)
        {
            uint64_t serial{};
            auto begun = Begin(owner, &serial);
            if (!begun.IsDone()) { Publish(begun); return begun; }
            if (Closed) { return CommandCanceled(CanceledReason::Closing); }
            // Begin reports its result before returning; that callback can replace the page/edit.
            if (!Edit || Edit->Owner != owner || Edit->Serial != serial)
            {
                auto result = CommandCanceled(CanceledReason::Superseded);
                Publish(result);
                return result;
            }
            auto edit = *Edit;
            return Run([&]() { return edit.Adapter->PreviewColor(edit.Token, argb); });
        }

        CommandResult Finish(_In_ bool commit)
        {
            if (!Edit) { return CommandDone(); }
            if (Busy)
            {
                // A preview can rebuild/unload its own page. Cancel after its apply unwinds.
                CancelPending |= !commit;
                return CommandNotAvailable(GestureMessageKey);
            }
            auto edit = *Edit;
            return Run([&]()
            {
                auto result = commit ? edit.Adapter->CommitColorEdit(edit.Token) : edit.Adapter->CancelColorEdit(edit.Token);
                if (result.Status != CommandStatus::NotAvailable) { Edit.reset(); }
                return result;
            });
        }

        CommandResult FinishFor(_In_ uint64_t owner, _In_ bool commit)
        {
            return Edit && Edit->Owner == owner ? Finish(commit) : CommandDone();
        }

        void Close() noexcept
        {
            Closed = true;
            if (Busy) { CancelPending = true; return; }
            try
            {
                auto result = Finish(false);
                if (!result.IsDone())
                {
                    MIDIAPP_LOG_WARNING(DescribeForLog(L"settings.color.cancel", result).c_str());
                }
                if (!Edit) { Host = {}; }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to shut down Settings page color editing.")
        }

        SequencerSettingsPagesHost Host;
        std::optional<Gesture> Edit;
        uint64_t NextPage{ 0 };
        uint64_t NextGesture{ 0 };
        bool Busy{ false };
        bool CancelPending{ false };
        bool Closed{ false };
    };

    controls::TextBlock Heading(_In_ std::wstring_view key)
    {
        auto heading = Text(key);
        heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level2);
        return heading;
    }

    enum class PageKind { Style, NoteNames, DefaultOutput, Performance };

    class Tab final : public settingskit::ui::CustomTab, public std::enable_shared_from_this<Tab>
    {
    public:
        Tab(_In_ std::shared_ptr<State> const& state, _Inout_ settingskit::ui::SettingsPage& page, _In_ PageKind kind) :
            m_state(state), m_page(page.weak_from_this()), m_tabId(page.GetTab().id), m_kind(kind), m_id(++state->NextPage)
        {
            THROW_HR_IF(E_INVALIDARG, m_page.expired());
        }

        ~Tab() noexcept override
        {
            try { if (auto state = m_state.lock()) { (void)state->FinishFor(m_id, false); } }
            MIDIAPP_CATCH_AND_LOG(L"Unable to cancel a removed Settings page's color edit.")
        }

        void Build() override
        {
            auto page = m_page.lock();
            auto state = m_state.lock();
            THROW_HR_IF(RO_E_CLOSED, !page || !state || state->Closed);
            (void)state->FinishFor(m_id, false);
            ++m_generation;
            m_refreshQueued = false;
            m_targets.clear();
            m_panel = controls::StackPanel{};
            m_panel.Spacing(16);
            m_panel.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            m_forceCustom = false;
            if (m_kind == PageKind::Style)
            {
                SetAutomation(m_panel, L"SettingsStylePane", res::GetString(L"AppearanceStyle"));
                BuildStyle(*state);
            }
            else if (m_kind == PageKind::NoteNames)
            {
                SetAutomation(m_panel, L"SettingsNoteNamesPane", res::GetString(L"NoteNamesHeader"));
                BuildNotes();
            }
            else if (m_kind == PageKind::Performance)
            {
                SetAutomation(m_panel, L"SettingsPerformancePane", res::GetString(L"PerformanceSettingsTitle"));
                BuildPerformance();
            }
            else
            {
                SetAutomation(m_panel, L"SettingsDefaultOutputPane", res::GetString(L"DefaultOutputHeader"));
                BuildOutput();
            }
            page->Body().Children().Append(m_panel);
            auto weak = weak_from_this();
            auto generation = m_generation;
            m_panel.SizeChanged([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State&) { tab.Arrange(); });
            });
            m_panel.Unloaded([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State& owner) { (void)owner.FinishFor(tab.m_id, false); });
            });
            m_panel.Loaded([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State&) { tab.Refresh(); });
            });
            m_panel.ActualThemeChanged([weak, generation](auto&&, auto&&)
            {
                // XAML is still passing the new theme down the tree. Replacing the style
                // previews now would change the tree it's walking, so they're redrawn after.
                Event(weak, generation, [](Tab& tab, State&) { tab.RefreshLater(); });
            });
            Refresh();
        }

        bool ShowsResetTab() const override
        {
            // The all-tools Middle C default has no safe reset operation.
            return m_kind != PageKind::NoteNames;
        }

        void SettingChanged(_In_ std::wstring const& id) override
        {
            if (m_targets.contains(id))
            {
                Event(weak_from_this(), m_generation, [](Tab& tab, State&) { tab.Refresh(); });
            }
        }

        void Highlight(_In_ std::wstring const& setting) override
        {
            Event(weak_from_this(), m_generation, [&](Tab& tab, State&)
            {
                auto found = tab.m_targets.find(setting);
                if (found == tab.m_targets.end()) { return; }
                if (setting == Definition(AppearanceSetting::NoteNamesCustomFlats).Key)
                {
                    tab.m_forceCustom = true;
                    tab.Refresh();
                }
                found->second.StartBringIntoView();
                found->second.Focus(xaml::FocusState::Keyboard);
            });
        }

    private:
        template<typename Action>
        static void Event(_In_ std::weak_ptr<Tab> const& weak, _In_ uint64_t generation, _In_ Action&& action) noexcept
        {
            auto tab = weak.lock();
            auto state = tab ? tab->m_state.lock() : nullptr;
            if (!tab || !state || state->Closed || generation != tab->m_generation) { return; }
            try { action(*tab, *state); }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                try
                {
                    (void)state->FinishFor(tab->m_id, false);
                    state->Publish(CommandFailed(UnexpectedFailureMessageKey, L"Unable to update a Settings page."));
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to report a Settings page failure.")
            }
        }

        void Track(_In_ AppearanceSetting setting, _In_ controls::Control const& control)
        {
            m_targets.emplace(std::wstring{ Definition(setting).Key }, control);
        }

        // Style, theme, backdrop and the custom color restyle every window, this one and the
        // control being used included. Applied from inside that control's own event, the restyle
        // re-enters it while XAML is still delivering the event, so it's applied just after.
        static bool RestylesWindows(_In_ AppearanceSetting setting) noexcept
        {
            return setting == AppearanceSetting::Style || setting == AppearanceSetting::Theme ||
                setting == AppearanceSetting::Backdrop || setting == AppearanceSetting::UseCustomBackgroundColor;
        }

        void ChangeAfterEvent(_In_ AppearanceSetting setting, _In_ std::wstring value)
        {
            auto weak = weak_from_this();
            auto generation = m_generation;
            THROW_HR_IF(E_UNEXPECTED, !m_panel.DispatcherQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal,
                [weak, generation, setting, value = std::move(value)]() noexcept
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        (void)owner.Change(setting, value);
                        tab.Refresh();
                    });
                }));
        }

        // Once per burst: a theme change reaches the page once for each window it restyles.
        void RefreshLater()
        {
            if (m_refreshQueued) { return; }
            auto weak = weak_from_this();
            auto generation = m_generation;
            THROW_HR_IF(E_UNEXPECTED, !m_panel.DispatcherQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                [weak, generation]() noexcept
                {
                    Event(weak, generation, [](Tab& tab, State&)
                    {
                        tab.m_refreshQueued = false;
                        tab.Refresh();
                    });
                }));
            m_refreshQueued = true;
        }

        std::wstring SettingAutomationId(_In_ AppearanceSetting setting, _In_ std::wstring_view item = {}) const
        {
            auto id = L"settings.set@settings:" + m_tabId + L":" + std::wstring{ Definition(setting).Key };
            if (!item.empty()) { id += L":"; id += item; }
            return id;
        }

        controls::ComboBox Choice(
            _In_ AppearanceSetting setting, _In_ std::wstring_view header, _In_ double width)
        {
            controls::ComboBox box;
            box.Header(winrt::box_value(res::GetString(header)));
            SetAutomation(box, SettingAutomationId(setting), res::GetString(header));
            box.Width(width);
            box.MaxWidth(width);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            for (auto const& choice : Definition(setting).Choices)
            {
                midiapp::AppendKeyedChoice(box.Items(), res::GetString(choice.NameResourceKey), choice.Value);
            }
            auto weak = weak_from_this();
            auto generation = m_generation;
            box.SelectionChanged([weak, generation, setting](auto&& sender, auto&&)
            {
                Event(weak, generation, [&](Tab& tab, State& owner)
                {
                    if (tab.m_updating) { return; }
                    auto picker = sender.template as<controls::ComboBox>();
                    if (!picker.SelectedItem()) { return; }
                    if (RestylesWindows(setting))
                    {
                        tab.ChangeAfterEvent(setting, std::wstring{ midiapp::ChoiceKey(picker.SelectedItem()) });
                        return;
                    }
                    auto result = owner.Change(setting, midiapp::ChoiceKey(picker.SelectedItem()));
                    if (setting == AppearanceSetting::MiddleCDefault || setting == AppearanceSetting::MiddleCOverride)
                    {
                        ShowWarning(tab.m_middleCSaveFailure,
                            result.Status == CommandStatus::Failed ? res::GetString(L"MiddleCSaveFailed") : winrt::hstring{});
                    }
                    tab.Refresh();
                });
            });
            Track(setting, box);
            return box;
        }

        static std::wstring StyleName(_In_ themeengine::ThemeDefinition const& style)
        {
            for (auto const& choice : Definition(AppearanceSetting::Style).Choices)
            {
                if (choice.Value == style.Id) { return std::wstring{ res::GetString(choice.NameResourceKey) }; }
            }
            return style.Name;
        }

        void Arrange()
        {
            auto width = m_panel.ActualWidth();
            if (width <= 0) { return; }
            if (m_kind == PageKind::Style)
            {
                m_theme.Width(std::min(ThemeChoiceWidth, width));
                m_backdrop.Width(std::min(ThemeChoiceWidth, width));
                m_themeRow.Orientation(width < ThemeChoiceWidth * 2 + ThemeRowSpacing ?
                    controls::Orientation::Vertical : controls::Orientation::Horizontal);
                auto narrow = width < 500;
                m_color.Orientation(narrow ? controls::Orientation::Vertical : controls::Orientation::Horizontal);
                m_color.Margin({ 0, 0, 0, narrow ? 0.0 : -56.0 });
            }
            else if (m_kind == PageKind::NoteNames)
            {
                m_names.Width(std::min(200.0, width));
                m_defaultC.Width(std::min(360.0, width));
                m_overrideC.Width(std::min(360.0, width));
            }
            else if (m_kind == PageKind::DefaultOutput)
            {
                m_outputs.MinWidth(std::min(240.0, width));
                m_outputs.Width(std::min(560.0, width));
            }
        }

        void BuildStyle(_In_ State const& state)
        {
            m_styles = state.Host.Styles();
            THROW_HR_IF(E_UNEXPECTED, m_styles.empty());
            m_styleButtons.clear();
            m_previewTint.reset();
            m_previewsReady = false;
            m_stylePicker = controls::RadioButtons{};
            m_stylePicker.Header(winrt::box_value(res::GetString(L"AppearanceStyle")));
            SetAutomation(m_stylePicker, L"SettingsAppearanceStylePicker", res::GetString(L"AppearanceStyle"));
            // One row of every style. RadioButtons takes away a column only when the page is too
            // narrow for it, so the styles wrap only when they have to.
            m_stylePicker.MaxColumns(static_cast<int32_t>(m_styles.size()));
            m_stylePicker.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            auto weak = weak_from_this();
            auto generation = m_generation;
            for (auto const& style : m_styles)
            {
                THROW_HR_IF(E_UNEXPECTED, !style);
                controls::RadioButton button;
                button.Padding({ 6, 0, 0, 0 });
                button.MinWidth(0);
                SetAutomation(button, SettingAutomationId(AppearanceSetting::Style, style->Id), winrt::hstring{ StyleName(*style) });
                controls::ToolTipService::SetToolTip(button, winrt::box_value(StyleDescription(*style)));
                m_styleButtons.push_back(button);
                m_stylePicker.Items().Append(button);
            }
            m_stylePicker.SelectionChanged([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State&)
                {
                    auto index = tab.m_stylePicker.SelectedIndex();
                    if (!tab.m_updating && index >= 0 && static_cast<size_t>(index) < tab.m_styles.size())
                    {
                        tab.ChangeAfterEvent(AppearanceSetting::Style, tab.m_styles[static_cast<size_t>(index)]->Id);
                    }
                });
            });
            Track(AppearanceSetting::Style, m_stylePicker);
            m_panel.Children().Append(m_stylePicker);
            m_styleNote = Text(L"AppearanceStyleSolidNote");
            m_panel.Children().Append(m_styleNote);
            m_theme = Choice(AppearanceSetting::Theme, L"AppearanceTheme", ThemeChoiceWidth);
            m_backdrop = Choice(AppearanceSetting::Backdrop, L"AppearanceBackdrop", ThemeChoiceWidth);
            // Side by side, or one over the other when the page is too narrow for both (Arrange).
            m_themeRow = controls::StackPanel{};
            m_themeRow.Orientation(controls::Orientation::Horizontal);
            m_themeRow.Spacing(ThemeRowSpacing);
            m_themeRow.Children().Append(m_theme);
            m_themeRow.Children().Append(m_backdrop);
            m_panel.Children().Append(m_themeRow);
            m_customColor = controls::CheckBox{};
            m_customColor.Content(winrt::box_value(res::GetString(L"AppearanceCustomColor")));
            SetAutomation(m_customColor, SettingAutomationId(AppearanceSetting::UseCustomBackgroundColor),
                res::GetString(L"AppearanceCustomColor"));
            auto toggle = [weak, generation](auto&& sender, auto&&)
            {
                Event(weak, generation, [&](Tab& tab, State&)
                {
                    if (tab.m_updating) { return; }
                    auto checked = sender.template as<controls::CheckBox>().IsChecked().Value();
                    tab.ChangeAfterEvent(AppearanceSetting::UseCustomBackgroundColor, checked ? L"1" : L"0");
                });
            };
            m_customColor.Checked(toggle);
            m_customColor.Unchecked(toggle);
            Track(AppearanceSetting::UseCustomBackgroundColor, m_customColor);
            m_panel.Children().Append(m_customColor);
            // The picker every tool shows, with the eyedropper in its text column. A screen pick is
            // one Change, like any other setting, so it's one step on Undo. Refresh sets the color.
            auto editor = midiapp::MakeColorEditor(0xFF000000u, res::GetString(L"AppearanceColorPickerName"),
                [weak, generation](uint32_t argb)
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        (void)owner.Change(AppearanceSetting::BackgroundColorArgb, std::to_wstring(argb));
                        tab.Refresh();
                    });
                });
            m_colorEditor = editor.Root;
            m_color = editor.Picker;
            m_eyedropper = editor.Eyedropper;
            SetAutomation(m_color, SettingAutomationId(AppearanceSetting::BackgroundColorArgb),
                res::GetString(L"AppearanceColorPickerName"));
            Track(AppearanceSetting::BackgroundColorArgb, m_color);
            m_panel.Children().Append(m_colorEditor);
            WireColor();
        }

        // The eyedropper is inside the picker, so its pointer events reach the picker's handlers too.
        // Its click isn't a drag of the picker: the pick is a Change of its own. A press there must
        // not begin a gesture the screen pick may never finish, and a canceled press there must not
        // cancel a value being typed.
        bool FromEyedropper(_In_ input::PointerRoutedEventArgs const& args) const
        {
            return m_eyedropper && IsInside(args.OriginalSource().try_as<xaml::DependencyObject>(), m_eyedropper);
        }

        void WireColor()
        {
            auto weak = weak_from_this();
            auto generation = m_generation;
            m_color.ColorChanged([weak, generation](auto&&, controls::ColorChangedEventArgs const& args)
            {
                Event(weak, generation, [&](Tab& tab, State& owner)
                {
                    if (tab.m_updating) { return; }
                    auto color = args.NewColor();
                    auto argb = 0xFF000000u | (uint32_t{ color.R } << 16) | (uint32_t{ color.G } << 8) | color.B;
                    (void)owner.Preview(tab.m_id, argb);
                    tab.Refresh();
                });
            });
            m_color.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler{
                [weak, generation](auto&&, input::PointerRoutedEventArgs const& args)
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        if (tab.FromEyedropper(args)) { return; }
                        auto result = owner.Begin(tab.m_id);
                        if (!result.IsDone()) { owner.Publish(result); }
                    });
                } }), true);
            auto finish = input::PointerEventHandler{ [weak, generation](auto&&, input::PointerRoutedEventArgs const& args)
            {
                Event(weak, generation, [&](Tab& tab, State& owner)
                {
                    if (tab.FromEyedropper(args)) { return; }
                    (void)owner.FinishFor(tab.m_id, true);
                    tab.Refresh();
                });
            } };
            m_color.AddHandler(xaml::UIElement::PointerReleasedEvent(), winrt::box_value(finish), true);
            m_color.AddHandler(xaml::UIElement::PointerCaptureLostEvent(), winrt::box_value(finish), true);
            m_color.AddHandler(xaml::UIElement::PointerCanceledEvent(), winrt::box_value(input::PointerEventHandler{
                [weak, generation](auto&&, input::PointerRoutedEventArgs const& args)
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        if (tab.FromEyedropper(args)) { return; }
                        (void)owner.FinishFor(tab.m_id, false);
                        tab.Refresh();
                    });
                } }), true);
            m_color.AddHandler(xaml::UIElement::KeyDownEvent(), winrt::box_value(input::KeyEventHandler{
                [weak, generation](auto&&, input::KeyRoutedEventArgs const& args)
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        if (args.Key() == winrt::Windows::System::VirtualKey::Escape && owner.Edit && owner.Edit->Owner == tab.m_id)
                        {
                            args.Handled(true);
                            (void)owner.FinishFor(tab.m_id, false);
                            tab.Refresh();
                        }
                    });
                } }), true);
            m_color.AddHandler(xaml::UIElement::KeyUpEvent(), winrt::box_value(input::KeyEventHandler{
                [weak, generation](auto&&, input::KeyRoutedEventArgs const& args)
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        using Key = winrt::Windows::System::VirtualKey;
                        if (args.Key() != Key::Enter)
                        {
                            if (args.Key() != Key::Left && args.Key() != Key::Right && args.Key() != Key::Up &&
                                args.Key() != Key::Down && args.Key() != Key::Home && args.Key() != Key::End &&
                                args.Key() != Key::PageUp && args.Key() != Key::PageDown) { return; }
                            for (auto node = args.OriginalSource().try_as<xaml::DependencyObject>(); node;
                                node = media::VisualTreeHelper::GetParent(node))
                            {
                                if (node.try_as<controls::TextBox>()) { return; }
                                if (node == tab.m_color) { break; }
                            }
                        }
                        (void)owner.FinishFor(tab.m_id, true);
                        tab.Refresh();
                    });
                } }), true);
            m_color.LostFocus([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [&](Tab& tab, State& owner)
                {
                    if (!owner.Edit || owner.Edit->Owner != tab.m_id) { return; }
                    auto serial = owner.Edit->Serial;
                    THROW_HR_IF(E_UNEXPECTED, !tab.m_color.DispatcherQueue().TryEnqueue([weak, generation, serial]()
                    {
                        Event(weak, generation, [&](Tab& current, State& state)
                        {
                            if (!state.Edit || state.Edit->Owner != current.m_id || state.Edit->Serial != serial) { return; }
                            auto root = current.m_color.XamlRoot();
                            if (!root || !IsInside(input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>(), current.m_color))
                            {
                                (void)state.FinishFor(current.m_id, true);
                                current.Refresh();
                            }
                        });
                    }));
                });
            });
        }

        void BuildNotes()
        {
            m_names = Choice(AppearanceSetting::NoteNames, L"NoteNamesHeader", 200);
            automation::AutomationProperties::SetHelpText(m_names, res::GetString(L"NoteNamesHelp"));
            m_panel.Children().Append(m_names);
            m_panel.Children().Append(Text(L"NoteNamesHelp"));
            m_customNotes = controls::StackPanel{};
            m_customNotes.Spacing(8);
            controls::VariableSizedWrapGrid keys;
            keys.Orientation(controls::Orientation::Horizontal);
            keys.MaximumRowsOrColumns(5);
            keys.ItemWidth(80);
            keys.ItemHeight(40);
            auto weak = weak_from_this();
            auto generation = m_generation;
            constexpr std::array<uint8_t, BlackKeyCount> pitches{ 1, 3, 6, 8, 10 };
            for (size_t i = 0; i < pitches.size(); ++i)
            {
                auto sharp = SpellPitchClass(pitches[i], nullptr, NoteSpelling::Sharps);
                auto flat = SpellPitchClass(pitches[i], nullptr, NoteSpelling::Flats);
                controls::ComboBox box;
                box.Width(72);
                midiapp::AppendChoice(box.Items(), sharp, 0);
                midiapp::AppendChoice(box.Items(), flat, 1);
                SetAutomation(box, SettingAutomationId(AppearanceSetting::NoteNamesCustomFlats, L"pitch-" + std::to_wstring(pitches[i])),
                    res::FormatString(L"NoteNamesCustomKeyFormat", sharp, flat));
                box.SelectionChanged([weak, generation, i](auto&& sender, auto&&)
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        if (tab.m_updating) { return; }
                        auto box = sender.template as<controls::ComboBox>();
                        if (!box.SelectedItem()) { return; }
                        auto adapter = owner.Adapter();
                        auto flats = Number(*adapter, AppearanceSetting::NoteNamesCustomFlats);
                        auto bit = uint32_t{ 1 } << i;
                        flats = midiapp::ChoiceValue(box.SelectedItem(), 0) ? (flats | bit) : (flats & ~bit);
                        (void)owner.Change(AppearanceSetting::NoteNamesCustomFlats, std::to_wstring(flats));
                        tab.Refresh();
                    });
                });
                m_blackKeys[i] = box;
                keys.Children().Append(box);
            }
            Track(AppearanceSetting::NoteNamesCustomFlats, m_blackKeys.front());
            m_customNotes.Children().Append(keys);
            controls::Button common;
            common.Content(winrt::box_value(res::GetString(L"NoteNamesCommon")));
            SetAutomation(common, SettingAutomationId(AppearanceSetting::NoteNamesCustomFlats, L"common"),
                res::GetString(L"NoteNamesCommon"));
            controls::ToolTipService::SetToolTip(common, winrt::box_value(res::GetString(L"NoteNamesCommonHelp")));
            automation::AutomationProperties::SetHelpText(common, res::GetString(L"NoteNamesCommonHelp"));
            common.Click([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State& owner)
                {
                    (void)owner.Change(AppearanceSetting::NoteNamesCustomFlats, std::to_wstring(CommonBlackKeys));
                    tab.Refresh();
                });
            });
            m_customNotes.Children().Append(common);
            m_panel.Children().Append(m_customNotes);
            m_panel.Children().Append(Text(L"MiddleCHeader"));
            m_panel.Children().Append(Text(L"MiddleCIntro"));
            m_defaultC = Choice(AppearanceSetting::MiddleCDefault, L"MiddleCDefaultLabel", 360);
            m_panel.Children().Append(m_defaultC);
            m_panel.Children().Append(Text(L"MiddleCDefaultHelp"));
            m_defaultWarning = Warning();
            m_panel.Children().Append(m_defaultWarning);
            m_overrideC = Choice(AppearanceSetting::MiddleCOverride, L"MiddleCAppLabel", 360);
            m_panel.Children().Append(m_overrideC);
            m_overrideWarning = Warning();
            m_panel.Children().Append(m_overrideWarning);
            m_middleCSaveFailure = Warning();
            m_middleCSaveFailure.Severity(controls::InfoBarSeverity::Error);
            m_panel.Children().Append(m_middleCSaveFailure);

            // How velocities are shown is the High-resolution values setting, shared with the
            // other MIDI apps. The panel saves its own choices, so Undo in Settings leaves them.
            auto values = midiapp::MakeHighResolutionValuePanel(
                [](std::wstring_view key) { return res::GetString(key); },
                [weak = m_state]()
                {
                    auto const state = weak.lock();
                    if (state && !state->Closed && state->Host.ValueFormatChanged) { state->Host.ValueFormatChanged(); }
                });
            values.as<xaml::FrameworkElement>().HorizontalAlignment(xaml::HorizontalAlignment::Left);
            m_panel.Children().Append(values);
        }

        void BuildOutput()
        {
            m_outputs = controls::ComboBox{};
            m_outputs.Header(winrt::box_value(res::GetString(L"DefaultOutputHeader")));
            SetAutomation(m_outputs, SettingAutomationId(AppearanceSetting::DefaultOutput), res::GetString(L"DefaultOutputHeader"));
            m_outputs.Width(560);
            m_outputs.MaxWidth(560);
            m_outputs.MinWidth(240);
            m_outputs.Margin({ 0, 8, 0, 0 });
            m_outputs.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            automation::AutomationProperties::SetHelpText(m_outputs, res::GetString(L"DefaultOutputHelp"));
            controls::ToolTipService::SetToolTip(m_outputs, winrt::box_value(res::GetString(L"DefaultOutputHelp")));
            Track(AppearanceSetting::DefaultOutput, m_outputs);
            auto weak = weak_from_this();
            auto generation = m_generation;
            m_outputs.SelectionChanged([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State& owner)
                {
                    auto index = tab.m_outputs.SelectedIndex();
                    if (tab.m_updating || index < 0 || static_cast<size_t>(index) >= tab.m_outputValues.size()) { return; }
                    auto value = tab.m_outputValues[static_cast<size_t>(index)];
                    (void)owner.Change(AppearanceSetting::DefaultOutput, value);
                    tab.Refresh();
                });
            });
            m_panel.Children().Append(m_outputs);
            m_panel.Children().Append(Text(L"DefaultOutputHelp"));
            m_outputWarning = Warning();
            m_panel.Children().Append(m_outputWarning);
        }

        void Refresh()
        {
            auto state = m_state.lock();
            if (!state || state->Closed || !m_panel || m_updating) { return; }
            auto adapter = state->Adapter();
            m_updating = true;
            auto restore = wil::scope_exit([this]() noexcept { m_updating = false; });
            if (m_kind == PageKind::Style) { RefreshStyle(*state, *adapter); }
            else if (m_kind == PageKind::NoteNames) { RefreshNotes(*adapter); }
            else if (m_kind == PageKind::Performance) { RefreshPerformance(*state, *adapter); }
            else { RefreshOutput(*state, *adapter); }
        }

        void RefreshStyle(_In_ State const& state, _In_ AppearanceSettingsAdapter const& adapter)
        {
            auto styleId = adapter.Current(AppearanceSetting::Style);
            auto selected = std::find_if(m_styles.begin(), m_styles.end(), [&](auto const& style) { return style->Id == styleId; });
            auto index = selected == m_styles.end() ? size_t{ 0 } : static_cast<size_t>(selected - m_styles.begin());
            m_stylePicker.SelectedIndex(static_cast<int32_t>(index));
            m_targets.at(std::wstring{ Definition(AppearanceSetting::Style).Key }) = m_styleButtons[index];
            midiapp::SelectChoiceByKey(m_theme, adapter.Current(AppearanceSetting::Theme));
            midiapp::SelectChoiceByKey(m_backdrop, adapter.Current(AppearanceSetting::Backdrop));
            auto custom = Number(adapter, AppearanceSetting::UseCustomBackgroundColor) != 0;
            auto argb = Number(adapter, AppearanceSetting::BackgroundColorArgb) | 0xFF000000u;
            m_customColor.IsChecked(custom);
            m_colorEditor.Visibility(custom ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            m_targets.at(std::wstring{ Definition(AppearanceSetting::BackgroundColorArgb).Key }) =
                custom ? m_color.as<controls::Control>() : m_customColor.as<controls::Control>();
            winrt::Windows::UI::Color color{ 255, static_cast<uint8_t>(argb >> 16), static_cast<uint8_t>(argb >> 8), static_cast<uint8_t>(argb) };
            if (m_color.Color() != color) { m_color.Color(color); }
            auto dark = m_panel.ActualTheme() == xaml::ElementTheme::Dark;
            auto tint = custom ? std::optional{ argb } : std::nullopt;
            if (!m_previewsReady || m_previewDark != dark || m_previewTint != tint)
            {
                for (size_t i = 0; i < m_styles.size(); ++i)
                {
                    auto preview = state.Host.MakeStylePreview(*m_styles[i], dark,
                        tint ? std::optional{ themeengine::Color::FromArgb(*tint) } : std::nullopt);
                    THROW_HR_IF(E_UNEXPECTED, !preview);
                    m_styleButtons[i].Content(preview);
                }
                m_previewDark = dark;
                m_previewTint = tint;
                m_previewsReady = true;
            }
            auto backdrop = adapter.Current(AppearanceSetting::Backdrop);
            std::wstring_view backdropName;
            for (auto const& choice : Definition(AppearanceSetting::Backdrop).Choices)
            {
                if (choice.Value == backdrop) { backdropName = choice.ModelValue; break; }
            }
            auto const& style = *m_styles[index];
            auto material = style.WindowColor == themeengine::WindowColorUse::Material || !style.AllowsBackdrop(backdropName);
            m_styleNote.Text(res::FormatString(L"AppearanceStyleSolidNote", StyleName(style)));
            m_styleNote.Visibility(material ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        }

        void RefreshNotes(_In_ AppearanceSettingsAdapter const& adapter)
        {
            auto mode = adapter.Current(AppearanceSetting::NoteNames);
            midiapp::SelectChoiceByKey(m_names, mode);
            m_customNotes.Visibility(mode == L"3" || m_forceCustom ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            auto flats = Number(adapter, AppearanceSetting::NoteNamesCustomFlats);
            for (size_t i = 0; i < m_blackKeys.size(); ++i)
            {
                midiapp::SelectChoiceByValue(m_blackKeys[i], (flats & (uint32_t{ 1 } << i)) ? 1 : 0);
            }
            auto current = midiapp::middlec::Current();
            auto defaultOctave = std::to_wstring(current.DefaultOctave());
            auto defaultName = res::GetString(L"MiddleCChoiceC" + defaultOctave);
            midiapp::SelectChoiceByKey(m_defaultC, defaultOctave);
            // Replace the identity-bearing item, never a boxed string, when the default changes.
            m_overrideC.Items().SetAt(0, midiapp::MakeKeyedChoice(
                res::FormatString(L"MiddleCUseDefault", std::wstring{ defaultName }), L"", 0));
            midiapp::SelectChoiceByKey(m_overrideC, adapter.Current(AppearanceSetting::MiddleCOverride));
            auto foundText = [](midiapp::middlec::StoredValue const& value)
            {
                return value.Found.empty() ? std::wstring{ res::GetString(L"MiddleCInvalidNotANumber") } : value.Found;
            };
            ShowWarning(m_defaultWarning, current.Default.State == midiapp::middlec::ValueState::Invalid ?
                res::FormatString(L"MiddleCInvalidDefault", foundText(current.Default), std::wstring{ defaultName }) : winrt::hstring{});
            ShowWarning(m_overrideWarning, current.Override.State == midiapp::middlec::ValueState::Invalid ?
                res::FormatString(L"MiddleCInvalidOverride", foundText(current.Override)) : winrt::hstring{});
        }

        void RefreshOutput(_In_ State const& state, _In_ AppearanceSettingsAdapter const& adapter)
        {
            auto value = adapter.Current(AppearanceSetting::DefaultOutput);
            auto parts = DecodeDefaultOutputSetting(value);
            THROW_HR_IF(E_INVALIDARG, !parts);
            auto snapshot = state.Host.Outputs();
            m_outputs.Items().Clear();
            m_outputValues.clear();
            auto synthName = snapshot.GeneralMidiSynth.Name.empty() ?
                std::wstring{ res::GetString(L"DefaultOutputGeneralMidiSynth") } : snapshot.GeneralMidiSynth.Name;
            midiapp::AppendKeyedChoice(m_outputs.Items(),
                res::FormatString(L"DefaultOutputImplicitSynth", synthName), L"0:");
            m_outputValues.emplace_back(L"0:");
            auto implicit = parts->Id.empty() && parts->Name.empty();
            int32_t selected = implicit ? 0 : -1;
            std::vector<std::wstring> ids;
            for (auto const& output : snapshot.Choices)
            {
                THROW_HR_IF(E_INVALIDARG, output.Id.empty());
                if (std::any_of(ids.begin(), ids.end(), [&](auto const& id) { return midiapp::ChoiceEndpointIdsMatch(id, output.Id); })) { continue; }
                ids.push_back(output.Id);
                auto match = !implicit && (!parts->Id.empty() ?
                    midiapp::ChoiceEndpointIdsMatch(parts->Id, output.Id) : parts->Name == output.Name);
                if (match && selected < 0) { selected = static_cast<int32_t>(m_outputValues.size()); }
                midiapp::AppendEndpointChoice(m_outputs.Items(), output.Name.empty() ? output.Id : output.Name, output.Id);
                m_outputValues.push_back(EncodeDefaultOutputSetting(output.Id, output.Name));
            }
            auto missing = selected < 0;
            if (missing)
            {
                auto name = std::wstring{ parts->Name.empty() ? parts->Id : parts->Name };
                midiapp::AppendEndpointOrNamedChoice(m_outputs.Items(),
                    res::FormatString(L"DefaultOutputUnavailable", name), parts->Id, L"", value);
                selected = static_cast<int32_t>(m_outputValues.size());
                m_outputValues.push_back(value);
            }
            // Merely opening or refreshing the page must not upgrade a saved name to an id.
            m_outputValues[static_cast<size_t>(selected)] = value;
            m_outputs.SelectedIndex(selected);
            m_outputs.IsEnabled(m_outputValues.size() > 1);
            ShowWarning(m_outputWarning, missing ? res::GetString(L"DefaultOutputUnavailableHelp") : winrt::hstring{});
        }

        void BuildPerformance()
        {
            m_panel.Children().Append(Text(L"PerformanceSettingsIntro"));

            m_panel.Children().Append(Heading(L"PerformanceFolderTitle"));
            controls::StackPanel folder;
            folder.Spacing(8);
            m_folder = Text(L"PerformanceFolderTitle");
            m_folder.IsTextSelectionEnabled(true);
            automation::AutomationProperties::SetName(m_folder, res::GetString(L"PerformanceFolderTitle"));
            folder.Children().Append(m_folder);
            controls::StackPanel buttons;
            buttons.Orientation(controls::Orientation::Horizontal);
            buttons.Spacing(8);
            controls::Button change;
            change.Content(winrt::box_value(res::GetString(L"PerformanceFolderChange")));
            SetAutomation(change, SettingAutomationId(AppearanceSetting::PerformanceFolder, L"change"), res::GetString(L"PerformanceFolderChange"));
            m_usualFolder = controls::Button{};
            m_usualFolder.Content(winrt::box_value(res::GetString(L"PerformanceFolderDefault")));
            SetAutomation(m_usualFolder, SettingAutomationId(AppearanceSetting::PerformanceFolder, L"usual"), res::GetString(L"PerformanceFolderDefault"));
            auto weak = weak_from_this();
            auto generation = m_generation;
            change.Click([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State&) { tab.PickFolderLater(); });
            });
            m_usualFolder.Click([weak, generation](auto&&, auto&&)
            {
                Event(weak, generation, [](Tab& tab, State& owner)
                {
                    (void)owner.Change(AppearanceSetting::PerformanceFolder, L"");
                    tab.Refresh();
                });
            });
            buttons.Children().Append(change);
            buttons.Children().Append(m_usualFolder);
            folder.Children().Append(buttons);
            folder.Children().Append(Text(L"PerformanceFolderFallbackHelp"));
            Track(AppearanceSetting::PerformanceFolder, change);
            m_panel.Children().Append(folder);

            m_panel.Children().Append(Heading(L"PerformanceFormatTitle"));
            controls::StackPanel kinds;
            kinds.Spacing(4);
            constexpr std::array<std::wstring_view, 2> helps{ L"PerformanceFormatStandardHelp", L"PerformanceFormatClipHelp" };
            auto const& choices = Definition(AppearanceSetting::PerformanceFormat).Choices;
            THROW_HR_IF(E_UNEXPECTED, choices.size() != helps.size());
            m_formats.clear();
            for (size_t i = 0; i < choices.size(); ++i)
            {
                auto const& choice = choices[i];
                controls::RadioButton button;
                button.GroupName(L"SequencerSettingsPerformanceFormat");
                button.Content(winrt::box_value(res::GetString(choice.NameResourceKey)));
                SetAutomation(button, SettingAutomationId(AppearanceSetting::PerformanceFormat, choice.ModelValue),
                    res::GetString(choice.NameResourceKey));
                automation::AutomationProperties::SetHelpText(button, res::GetString(helps[i]));
                button.Checked([weak, generation, value = std::wstring{ choice.Value }](auto&&, auto&&)
                {
                    Event(weak, generation, [&](Tab& tab, State& owner)
                    {
                        if (tab.m_updating) { return; }
                        (void)owner.Change(AppearanceSetting::PerformanceFormat, value);
                        tab.Refresh();
                    });
                });
                kinds.Children().Append(button);
                auto help = Text(helps[i]);
                help.Margin({ 28, 0, 0, 8 });
                kinds.Children().Append(help);
                m_formats.push_back(button);
            }
            Track(AppearanceSetting::PerformanceFormat, m_formats.front());
            m_panel.Children().Append(kinds);
        }

        // After the click, so the picker's own message loop doesn't run inside the button's event.
        void PickFolderLater()
        {
            auto weak = weak_from_this();
            auto generation = m_generation;
            THROW_HR_IF(E_UNEXPECTED, !m_panel.DispatcherQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal,
                [weak, generation]() noexcept
                {
                    Event(weak, generation, [](Tab& tab, State& owner)
                    {
                        auto root = tab.m_panel.XamlRoot();
                        if (!root) { return; }
                        auto chosen = owner.Adapter()->Current(AppearanceSetting::PerformanceFolder);
                        // A copy: closing Settings while the picker is up clears the host.
                        auto pick = owner.Host.PickPerformanceFolder;
                        auto picked = pick(root, chosen);
                        if (!picked) { return; }
                        // Kept even if the page was drawn again while the picker was up, because
                        // the person chose it. Once Settings has closed, Change does nothing.
                        (void)owner.Change(AppearanceSetting::PerformanceFolder, *picked);
                        tab.Refresh();
                    });
                }));
        }

        void RefreshPerformance(_In_ State const& state, _In_ AppearanceSettingsAdapter const& adapter)
        {
            auto chosen = adapter.Current(AppearanceSetting::PerformanceFolder);
            m_folder.Text(chosen.empty() ? winrt::hstring{ state.Host.UsualPerformanceFolder() } : winrt::hstring{ chosen });
            m_usualFolder.IsEnabled(!chosen.empty());
            auto format = adapter.Current(AppearanceSetting::PerformanceFormat);
            auto const& choices = Definition(AppearanceSetting::PerformanceFormat).Choices;
            for (size_t i = 0; i < m_formats.size() && i < choices.size(); ++i)
            {
                auto selected = choices[i].Value == format;
                m_formats[i].IsChecked(selected);
                if (selected)
                {
                    m_targets.at(std::wstring{ Definition(AppearanceSetting::PerformanceFormat).Key }) = m_formats[i];
                }
            }
        }

        std::weak_ptr<State> m_state;
        std::weak_ptr<settingskit::ui::SettingsPage> m_page;
        std::wstring const m_tabId;
        PageKind m_kind;
        uint64_t m_id;
        uint64_t m_generation{ 0 };
        bool m_updating{ false };
        bool m_refreshQueued{ false };
        bool m_forceCustom{ false };
        controls::StackPanel m_panel{ nullptr };
        std::map<std::wstring, controls::Control, std::less<>> m_targets;
        std::vector<std::shared_ptr<themeengine::ThemeDefinition const>> m_styles;
        std::vector<controls::RadioButton> m_styleButtons;
        controls::RadioButtons m_stylePicker{ nullptr };
        controls::TextBlock m_styleNote{ nullptr };
        controls::ComboBox m_theme{ nullptr }, m_backdrop{ nullptr };
        controls::StackPanel m_themeRow{ nullptr };
        controls::CheckBox m_customColor{ nullptr };
        xaml::FrameworkElement m_colorEditor{ nullptr };
        controls::ColorPicker m_color{ nullptr };
        controls::Button m_eyedropper{ nullptr };
        bool m_previewsReady{ false }, m_previewDark{ false };
        std::optional<uint32_t> m_previewTint;
        controls::ComboBox m_names{ nullptr }, m_defaultC{ nullptr }, m_overrideC{ nullptr };
        controls::StackPanel m_customNotes{ nullptr };
        std::array<controls::ComboBox, BlackKeyCount> m_blackKeys{ nullptr, nullptr, nullptr, nullptr, nullptr };
        controls::InfoBar m_defaultWarning{ nullptr }, m_overrideWarning{ nullptr };
        controls::InfoBar m_middleCSaveFailure{ nullptr };
        controls::ComboBox m_outputs{ nullptr };
        std::vector<std::wstring> m_outputValues;
        controls::InfoBar m_outputWarning{ nullptr };
        controls::TextBlock m_folder{ nullptr };
        controls::Button m_usualFolder{ nullptr };
        std::vector<controls::RadioButton> m_formats;
    };
}

namespace midisequencer
{
    _Use_decl_annotations_
    SequencerSettingsPages::SequencerSettingsPages(SequencerSettingsPagesHost host) :
        m_state(std::make_shared<settingspages::State>(std::move(host)))
    {
    }

    SequencerSettingsPages::~SequencerSettingsPages() noexcept { Shutdown(); }

    _Use_decl_annotations_
    std::shared_ptr<settingskit::ui::CustomTab> SequencerSettingsPages::MakeCustomTab(settingskit::ui::SettingsPage& page)
    {
        if (page.GetTab().custom == settingsids::StylePage)
        {
            return std::make_shared<settingspages::Tab>(m_state, page, settingspages::PageKind::Style);
        }
        if (page.GetTab().custom == settingsids::NoteNamesPage)
        {
            return std::make_shared<settingspages::Tab>(m_state, page, settingspages::PageKind::NoteNames);
        }
        if (page.GetTab().custom == settingsids::DefaultOutputPage)
        {
            return std::make_shared<settingspages::Tab>(m_state, page, settingspages::PageKind::DefaultOutput);
        }
        if (page.GetTab().custom == settingsids::PerformancePage)
        {
            return std::make_shared<settingspages::Tab>(m_state, page, settingspages::PageKind::Performance);
        }
        return nullptr;
    }

    _Use_decl_annotations_
    CommandResult SequencerSettingsPages::FinishColorEdit(bool commit)
    {
        auto state = m_state;
        return state->Finish(commit);
    }

    void SequencerSettingsPages::Shutdown() noexcept
    {
        auto state = m_state;
        state->Close();
    }
}
