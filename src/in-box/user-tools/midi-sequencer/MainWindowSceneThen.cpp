// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A scene's Then (design section 71): what a scene does by itself once it has played a while.
//
// - Each scene header's menu (right-click, Shift+F10 or the Menu key) has Then…, which opens a small editor: what to do
//   (Nothing, Next scene, Previous scene, First scene, A scene you pick, Random scene, Random
//   other scene, Stop) and when (after a number of bars, or when its longest clip ends). It's
//   saved with the scene, and changing it is a step to undo.
// - While a scene's Then counts, its header shows the next scene's name and a thin progress bar,
//   and its tooltip says how many bars are left. The engine does the counting and the launching
//   (PlaybackEngineSceneThen.cpp), so the next scene starts exactly on time however busy the
//   window is.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"

#include <algorithm>
#include <cmath>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        struct ThenChoice
        {
            seq::SceneThenAction Action{};
            wchar_t const* Key{};
        };

        // In the order the editor lists them.
        constexpr ThenChoice ThenChoices[] = {
            { seq::SceneThenAction::Nothing, L"SceneThenNothing" },
            { seq::SceneThenAction::Next, L"SceneThenNext" },
            { seq::SceneThenAction::Previous, L"SceneThenPrevious" },
            { seq::SceneThenAction::First, L"SceneThenFirst" },
            { seq::SceneThenAction::Pick, L"SceneThenPick" },
            { seq::SceneThenAction::Random, L"SceneThenRandom" },
            { seq::SceneThenAction::RandomOther, L"SceneThenRandomOther" },
            { seq::SceneThenAction::Stop, L"SceneThenStop" },
        };

        bool IsChecked(_In_ controls::RadioButton const& button)
        {
            auto const checked = button.IsChecked();
            return checked != nullptr && checked.Value();
        }
    }

    _Use_decl_annotations_
    void MainWindow::AddSceneThenParts(controls::Grid const& content, controls::FontIcon const& play, controls::Button const& header, winrt::hstring const& label)
    {
        // So the progress bar can sit at the header's bottom edge.
        header.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);

        // The next scene's name goes on a small second line under the scene's own, above the
        // progress bar. Beside it, it left the 100 pixel header room for neither name ("2 V... ->
        // Cho...").
        // The play glyph keeps the header's middle while the name moves up.
        play.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::TextBlock title = content.Children().Size() > 0 ? content.Children().GetAt(0).try_as<controls::TextBlock>() : nullptr;

        controls::TextBlock next{};
        next.FontSize(9);
        next.LineHeight(11);
        next.LineStackingStrategy(xaml::LineStackingStrategy::BlockLineHeight);
        next.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        next.VerticalAlignment(xaml::VerticalAlignment::Bottom);
        next.Margin(xaml::Thickness{ 0, 0, 0, 5 });
        next.Foreground(BrushFor(m_palette.Text3));
        next.Visibility(xaml::Visibility::Collapsed);
        content.Children().Append(next);

        controls::ProgressBar progress{};
        progress.Minimum(0);
        progress.Maximum(1);
        progress.MinHeight(0);
        progress.Height(3);
        progress.VerticalAlignment(xaml::VerticalAlignment::Bottom);
        progress.Margin(xaml::Thickness{ 0, 0, 0, 2 });
        progress.IsHitTestVisible(false);
        progress.Visibility(xaml::Visibility::Collapsed);

        // The header's tooltip and help text say the same in words.
        automation::AutomationProperties::SetAccessibilityView(progress, automation::Peers::AccessibilityView::Raw);
        controls::Grid::SetColumnSpan(progress, 2);
        content.Children().Append(progress);

        m_sceneThenParts.push_back(SceneThenParts{ header, progress, next, title, label });
    }

    void MainWindow::UpdateSceneThen() noexcept
    {
        try
        {
            seq::SceneThenView view{};

            if (m_engine != nullptr)
            {
                view = m_engine->SceneThenState();
            }

            for (size_t scene = 0; scene < m_sceneThenParts.size(); ++scene)
            {
                if (view.Counting && view.Scene == static_cast<int32_t>(scene))
                {
                    m_sceneThenParts[scene].Progress.Value(view.Progress);
                }
            }

            // The words change only once a bar, so they're set only then.
            if (m_sceneThenShown.has_value())
            {
                auto const& shown = *m_sceneThenShown;

                if (shown.Scene == view.Scene && shown.Counting == view.Counting && shown.Stops == view.Stops &&
                    shown.NextScene == view.NextScene && shown.BarsLeft == view.BarsLeft)
                {
                    return;
                }
            }

            m_sceneThenShown = view;

            for (size_t scene = 0; scene < m_sceneThenParts.size(); ++scene)
            {
                auto const& parts = m_sceneThenParts[scene];
                auto const counting = view.Counting && view.Scene == static_cast<int32_t>(scene);
                auto const shown = counting ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

                parts.Progress.Visibility(shown);
                parts.Next.Visibility(shown);

                // The scene's own name moves up to make room for the next one under it.
                if (parts.Title != nullptr)
                {
                    parts.Title.VerticalAlignment(counting ? xaml::VerticalAlignment::Top : xaml::VerticalAlignment::Center);
                    parts.Title.Margin(counting ? xaml::Thickness{ 0, 1, 0, 0 } : xaml::Thickness{});
                }

                if (!counting)
                {
                    controls::ToolTipService::SetToolTip(parts.Header, winrt::box_value(parts.Label));
                    automation::AutomationProperties::SetHelpText(parts.Header, L"");
                    continue;
                }

                winrt::hstring words{};

                if (view.Stops)
                {
                    parts.Next.Text(res::GetString(L"SceneThenNextStop"));
                    words = view.BarsLeft == 1
                        ? res::FormatString(L"SceneThenStoppingOneBarFormat", parts.Label)
                        : res::FormatString(L"SceneThenStoppingFormat", parts.Label, view.BarsLeft);
                }
                else
                {
                    auto const next = SceneLabel(static_cast<size_t>(std::max(0, view.NextScene)));
                    parts.Next.Text(res::FormatString(L"SceneThenNextFormat", next));
                    words = view.BarsLeft == 1
                        ? res::FormatString(L"SceneThenCountingOneBarFormat", parts.Label, next)
                        : res::FormatString(L"SceneThenCountingFormat", parts.Label, next, view.BarsLeft);
                }

                controls::ToolTipService::SetToolTip(parts.Header, winrt::box_value(words));
                automation::AutomationProperties::SetHelpText(parts.Header, words);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show what a scene does next.")
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::SceneLabel(size_t scene) const
    {
        if (scene >= m_doc.Scenes.size())
        {
            return {};
        }

        auto const& name = m_doc.Scenes[scene].Name;
        return name.empty() ? res::FormatString(L"SceneNumberFormat", scene + 1) : winrt::hstring{ name };
    }

    // The menu item: "Then…", or "Then: Next scene, after 8 bars…".
    _Use_decl_annotations_
    winrt::hstring MainWindow::SceneThenSummary(size_t scene) const noexcept
    {
        try
        {
            if (scene >= m_doc.Scenes.size() || m_doc.Scenes[scene].Then.Action == seq::SceneThenAction::Nothing)
            {
                return res::GetString(L"MenuSceneThen");
            }

            auto const& then = m_doc.Scenes[scene].Then;
            winrt::hstring what{};

            if (then.Action == seq::SceneThenAction::Pick)
            {
                auto const found = std::find_if(m_doc.Scenes.begin(), m_doc.Scenes.end(), [&then](seq::Scene const& candidate) { return candidate.Id == then.Scene; });
                what = found != m_doc.Scenes.end() ? SceneLabel(static_cast<size_t>(found - m_doc.Scenes.begin())) : res::GetString(L"SceneThenPick");
            }
            else
            {
                for (auto const& choice : ThenChoices)
                {
                    if (choice.Action == then.Action)
                    {
                        what = res::GetString(choice.Key);
                    }
                }
            }

            auto const when = then.AfterLongestClip
                ? res::GetString(L"SceneThenWhenClipEnds")
                : then.Bars == 1 ? res::GetString(L"SceneThenAfterOneBar") : res::FormatString(L"SceneThenAfterBarsFormat", then.Bars);

            return res::FormatString(L"MenuSceneThenFormat", what, when);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return res::GetString(L"MenuSceneThen");
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::ShowSceneThenEditor(size_t scene)
    {
        auto strong = get_strong();

        try
        {
            if (scene >= m_doc.Scenes.size())
            {
                co_return;
            }

            auto const current = m_doc.Scenes[scene].Then;
            auto const sceneId = m_doc.Scenes[scene].Id;

            std::vector<std::wstring> sceneIds{};

            for (auto const& value : m_doc.Scenes)
            {
                sceneIds.push_back(value.Id);
            }

            controls::StackPanel panel{};
            panel.Spacing(12);
            panel.Width(320);

            controls::ComboBox action{};
            action.Header(winrt::box_value(res::GetString(L"SceneThenActionHeader")));
            automation::AutomationProperties::SetName(action, res::GetString(L"SceneThenActionHeader"));
            action.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            for (size_t i = 0; i < std::size(ThenChoices); ++i)
            {
                midiapp::AppendChoice(action.Items(), res::GetString(ThenChoices[i].Key));

                if (ThenChoices[i].Action == current.Action)
                {
                    action.SelectedIndex(static_cast<int32_t>(i));
                }
            }

            panel.Children().Append(action);

            controls::ComboBox target{};
            target.Header(winrt::box_value(res::GetString(L"SceneThenSceneHeader")));
            automation::AutomationProperties::SetName(target, res::GetString(L"SceneThenSceneHeader"));
            target.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            for (size_t i = 0; i < sceneIds.size(); ++i)
            {
                midiapp::AppendChoice(target.Items(), SceneLabel(i));
            }

            auto const picked = std::find(sceneIds.begin(), sceneIds.end(), current.Scene);
            target.SelectedIndex(picked != sceneIds.end()
                ? static_cast<int32_t>(picked - sceneIds.begin())
                : static_cast<int32_t>((scene + 1) % sceneIds.size()));
            panel.Children().Append(target);

            controls::RadioButton afterBars{};
            afterBars.Content(winrt::box_value(res::GetString(L"SceneThenAfterBarsChoice")));
            afterBars.GroupName(L"SceneThenWhen");
            afterBars.IsChecked(!current.AfterLongestClip);
            panel.Children().Append(afterBars);

            controls::NumberBox bars{};
            bars.Header(winrt::box_value(res::GetString(L"SceneThenBarsHeader")));
            automation::AutomationProperties::SetName(bars, res::GetString(L"SceneThenBarsHeader"));
            bars.Minimum(seq::MinimumSceneThenBars);
            bars.Maximum(seq::MaximumSceneThenBars);
            bars.SmallChange(1);
            bars.LargeChange(4);
            bars.Value(current.Bars);
            bars.Width(120);
            bars.Margin(xaml::Thickness{ 28, 0, 0, 0 });
            bars.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            midiapp::UseTouchSpinButtons(bars);
            panel.Children().Append(bars);

            controls::RadioButton afterClip{};
            afterClip.Content(winrt::box_value(res::GetString(L"SceneThenAfterClipChoice")));
            afterClip.GroupName(L"SceneThenWhen");
            afterClip.IsChecked(current.AfterLongestClip);
            panel.Children().Append(afterClip);

            controls::TextBlock help{};
            help.Text(res::GetString(L"SceneThenHelp"));
            help.TextWrapping(xaml::TextWrapping::Wrap);
            help.FontSize(12);
            help.Foreground(BrushFor(m_palette.Text2));
            panel.Children().Append(help);

            // Only what the choice uses can be changed.
            auto const sync = [action, target, afterBars, bars, afterClip]()
            {
                auto const index = action.SelectedIndex();
                auto const chosen = index >= 0 && static_cast<size_t>(index) < std::size(ThenChoices) ? ThenChoices[index].Action : seq::SceneThenAction::Nothing;
                auto const doesSomething = chosen != seq::SceneThenAction::Nothing;

                target.IsEnabled(chosen == seq::SceneThenAction::Pick);
                afterBars.IsEnabled(doesSomething);
                afterClip.IsEnabled(doesSomething);
                bars.IsEnabled(doesSomething && IsChecked(afterBars));
            };

            action.SelectionChanged([sync](auto&&, auto&&) { sync(); });
            afterBars.Checked([sync](auto&&, auto&&) { sync(); });
            afterClip.Checked([sync](auto&&, auto&&) { sync(); });
            sync();

            controls::ContentDialog dialog{};
            dialog.XamlRoot(Content().XamlRoot());
            dialog.Title(winrt::box_value(res::FormatString(L"SceneThenTitleFormat", SceneLabel(scene))));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"DialogOk"));
            dialog.CloseButtonText(res::GetString(L"DialogCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            if (co_await dialog.ShowAsync() != controls::ContentDialogResult::Primary)
            {
                co_return;
            }

            seq::SceneThen then{};
            auto const index = action.SelectedIndex();
            then.Action = index >= 0 && static_cast<size_t>(index) < std::size(ThenChoices) ? ThenChoices[index].Action : seq::SceneThenAction::Nothing;

            if (then.Action == seq::SceneThenAction::Pick)
            {
                auto const chosen = target.SelectedIndex();
                then.Scene = chosen >= 0 && static_cast<size_t>(chosen) < sceneIds.size() ? sceneIds[static_cast<size_t>(chosen)] : std::wstring{};
            }

            then.Bars = std::isfinite(bars.Value())
                ? std::clamp(static_cast<int32_t>(std::lround(bars.Value())), seq::MinimumSceneThenBars, seq::MaximumSceneThenBars)
                : current.Bars;
            then.AfterLongestClip = IsChecked(afterClip);

            // Found again by its id: the scenes may have changed while the editor was open.
            auto const now = std::find_if(m_doc.Scenes.begin(), m_doc.Scenes.end(), [&sceneId](seq::Scene const& value) { return value.Id == sceneId; });

            if (now != m_doc.Scenes.end())
            {
                SetSceneThen(static_cast<size_t>(now - m_doc.Scenes.begin()), then);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change what a scene does next.")
    }

    _Use_decl_annotations_
    void MainWindow::SetSceneThen(size_t scene, seq::SceneThen const& then) noexcept
    {
        try
        {
            if (scene >= m_doc.Scenes.size() || m_doc.Scenes[scene].Then == then)
            {
                return;
            }

            auto scenes = m_doc.Scenes;
            scenes[scene].Then = then;

            seq::ChangeList changes{};
            changes.push_back(seq::MakeScenesChange(m_doc.Scenes, scenes));
            m_doc.Scenes = std::move(scenes);
            Commit(std::wstring{ res::GetString(L"UndoSceneThen") }, std::move(changes));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change what a scene does next.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowSceneMenu(size_t scene, xaml::UIElement const& anchor, std::optional<foundation::Point> const& point)
    {
        try
        {
            if (anchor == nullptr || scene >= m_doc.Scenes.size())
            {
                return;
            }

            auto weak = get_weak();
            controls::MenuFlyout menu{};

            controls::MenuFlyoutItem rename{};
            rename.Text(res::GetString(L"MenuRenameScene"));
            rename.Click([weak, scene](auto&&, auto&&)
            {
                try
                {
                    if (auto window = weak.get(); window && scene < window->m_doc.Scenes.size())
                    {
                        window->ShowTextPrompt(res::GetString(L"RenameSceneTitle"), winrt::hstring{ window->m_doc.Scenes[scene].Name }, [weak, scene](std::wstring const& text)
                        {
                            if (auto inner = weak.get(); inner && scene < inner->m_doc.Scenes.size())
                            {
                                auto scenes = inner->m_doc.Scenes;
                                scenes[scene].Name = text.substr(0, 100);

                                seq::ChangeList changes{};
                                changes.push_back(seq::MakeScenesChange(inner->m_doc.Scenes, scenes));
                                inner->m_doc.Scenes = std::move(scenes);
                                inner->Commit(std::wstring{ res::GetString(L"UndoRenameScene") }, std::move(changes));
                            }
                        });
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to rename a scene.")
            });
            menu.Items().Append(rename);

            controls::MenuFlyoutItem then{};
            then.Text(SceneThenSummary(scene));
            then.Click([weak, scene](auto&&, auto&&)
            {
                if (auto window = weak.get()) { window->ShowSceneThenEditor(scene); }
            });
            menu.Items().Append(then);

            // The performance state it recalls (MainWindowPerformanceStates.cpp).
            menu.Items().Append(MakeSceneStateMenu(scene));

            controls::MenuFlyoutItem add{};
            add.Text(res::GetString(L"MenuAddScene"));
            add.Click([weak](auto&&, auto&&)
            {
                if (auto window = weak.get()) { window->AddScene(); }
            });
            menu.Items().Append(add);

            controls::MenuFlyoutItem remove{};
            remove.Text(res::GetString(L"MenuDeleteScene"));
            remove.IsEnabled(m_doc.Scenes.size() > 1);
            remove.Click([weak, scene](auto&&, auto&&)
            {
                if (auto window = weak.get()) { window->DeleteScene(scene); }
            });
            menu.Items().Append(remove);

            // From the keyboard there's no point, so the menu opens under the header.
            winrt::Microsoft::UI::Xaml::Controls::Primitives::FlyoutShowOptions options{};

            if (point.has_value())
            {
                options.Position(*point);
            }
            else
            {
                options.Placement(winrt::Microsoft::UI::Xaml::Controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
            }

            menu.ShowAt(anchor, options);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a scene's menu.")
    }
}