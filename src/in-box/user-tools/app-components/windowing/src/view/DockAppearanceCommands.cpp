// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The appearance.* commands: every appearance setting from the command line, macros, and scripts,
// in the history, and undoable:
//
//   appearance.density Level=Touch
//   appearance.touchInTablet On=Yes
//   appearance.paneSpacing Size=8
//   appearance.cornerRadius Radius=0
//   appearance.backdrop Kind=Picture Picture="C:\Pictures\Lights.png" Blur=32 Dimming=40
//   appearance.font Place=Tabs Family=Bahnschrift Size=9
//   appearance.pane Pane=Browser TextSize=11 Density=Max
//   appearance.pane Pane=Browser Reset=Yes
//   appearance.useDefaults Area=Fonts
//
// The words and numbers become an Appearance in the model (AppearanceEdit.h); ChangeAppearance
// applies it and gives the app's undo stack the way back. The choice words stay English; prompts and
// what a command says show them in the app's language (AppearanceNames.h).

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "AppearanceEdit.h"
#include "AppearanceNames.h"

#include "CommandRegistry.h"
#include "CommandRun.h"

#include <format>

namespace docking::ui
{
    namespace
    {
        using commandkit::ParamInfo;
        using commandkit::ParamKind;
        using commandkit::Value;

        ParamInfo Param(_In_ wchar_t const* name, _In_ std::wstring prompt, _In_ ParamKind kind, _In_ bool optional)
        {
            ParamInfo p;
            p.name = name;
            p.prompt = std::move(prompt);
            p.kind = kind;
            p.optional = optional;
            return p;
        }

        ParamInfo Number(_In_ wchar_t const* name, _In_ std::wstring prompt, _In_ double low, _In_ double high, _In_ wchar_t const* unit, _In_ bool optional)
        {
            auto p = Param(name, std::move(prompt), ParamKind::Number, optional);
            p.min = low;
            p.max = high;
            p.unit = unit;
            return p;
        }

        ParamInfo Choice(_In_ wchar_t const* name, _In_ std::wstring prompt, _In_ ChoiceWords choices, _In_ bool optional)
        {
            auto p = Param(name, std::move(prompt), ParamKind::Choice, optional);
            SetChoices(p, std::move(choices));
            return p;
        }

        std::wstring Text(_In_ Value const& v)
        {
            return v.GetKind() == Value::Kind::Ref ? v.AsRef().id : v.AsText();
        }
    }

    _Use_decl_annotations_
    void DockManager::ApplyAppearanceChange(Appearance const& appearance)
    {
        if (m_applyAppearance)
        {
            CallApp(m_applyAppearance, appearance);
        }
        else
        {
            SetAppearance(appearance);
        }
    }

    _Use_decl_annotations_
    bool DockManager::ChangeAppearance(Appearance after, std::wstring const& undoName)
    {
        after.preserved = m_appearance.preserved;
        if (m_options.attachHostAppearance) after.backdrop = m_appearance.backdrop;
        after.Clamp();

        if (after.SameAs(m_appearance))
        {
            return false;
        }

        Appearance before = m_appearance;
        ApplyAppearanceChange(after);

        if (m_options.recordUndo)
        {
            CallApp(m_options.recordUndo, undoName, [this, before] { ApplyAppearanceChange(before); }, [this, after] { ApplyAppearanceChange(after); });
        }

        return true;
    }

    void DockManager::RegisterAppearanceCommands()
    {
        auto registry = m_options.commands;

        if (!registry)
        {
            return;
        }

        // Line names are in English, so scripts read the same in every language. A line name
        // another command already has gives way to the id.
        auto add = [&](wchar_t const* id, std::wstring name, wchar_t const* lineName, std::wstring description, std::vector<ParamInfo> params, commandkit::CommandBody body)
        {
            commandkit::CommandInfo info;
            info.id = id;
            info.name = std::move(name);
            info.lineName = lineName;
            info.group = text::Get(L"GroupAppearance");
            info.description = std::move(description);
            info.params = std::move(params);
            info.changesProject = true;

            if (!registry->Register(info, body) && registry->Find(info.id) == nullptr)
            {
                info.lineName = info.id;
                registry->Register(std::move(info), std::move(body));
            }
        };

        // A change that did nothing still finishes, and says so.
        auto apply = [this](commandkit::Context& c, Appearance const& after, std::wstring const& undoName, std::wstring const& said)
        {
            c.Say(ChangeAppearance(after, undoName) ? said : text::Format(L"AlreadyLikeThat", { undoName }));
        };

        add(L"appearance.density", text::Get(L"AppearanceDensityName"), L"SetDensity",
            text::Get(L"AppearanceDensityDescription"),
            { Choice(L"Level", text::Get(L"AppearanceDensityLevelPrompt"), DensityChoices(false), false) },
            [this, apply](commandkit::Context& c) -> commandkit::Task
            {
                auto level = DensityFromWord((co_await c.Ask(L"Level")).AsText());

                if (!level)
                {
                    c.Fail(text::Get(L"DensityNotKnown"));
                }

                Appearance a = m_appearance;
                a.density = *level;
                apply(c, a, text::Get(L"DensityLabel"), DensityIsNowText(*level));
                co_return {};
            });

        add(L"appearance.touchInTablet", text::Get(L"AppearanceTouchInTabletName"), L"TouchInTabletPosture",
            text::Get(L"AppearanceTouchInTabletDescription"),
            { Param(L"On", text::Get(L"AppearanceTouchInTabletOnPrompt"), ParamKind::Bool, false) },
            [this, apply](commandkit::Context& c) -> commandkit::Task
            {
                Appearance a = m_appearance;
                a.touchInTabletPosture = (co_await c.Ask(L"On")).AsBool();
                std::wstring now = !a.touchInTabletPosture ? text::Get(L"TouchInTabletOff") : InTabletPosture() ? text::Get(L"TouchInTabletOnInTablet") : text::Get(L"TouchInTabletOn");
                apply(c, a, text::Get(L"TouchInTabletLabel"), now);
                co_return {};
            });

        add(L"appearance.paneSpacing", text::Get(L"AppearancePaneSpacingName"), L"SetPaneSpacing", text::Get(L"AppearancePaneSpacingDescription"),
            { Number(L"Size", text::Get(L"AppearancePaneSpacingSizePrompt"), 0, MaxPaneSpacing, L"px", false) },
            [this, apply](commandkit::Context& c) -> commandkit::Task
            {
                Appearance a = m_appearance;
                a.paneSpacing = (co_await c.Ask(L"Size")).AsNumber();
                a.Clamp();
                apply(c, a, text::Get(L"PaneSpacingLabel"), text::Format(L"PaneSpacingIsNow", { std::format(L"{:g}", a.paneSpacing) }));
                co_return {};
            });

        add(L"appearance.cornerRadius", text::Get(L"AppearanceCornerRadiusName"), L"SetCornerRadius", text::Get(L"AppearanceCornerRadiusDescription"),
            { Number(L"Radius", text::Get(L"AppearanceCornerRadiusRadiusPrompt"), 0, MaxCornerRadius, L"px", false) },
            [this, apply](commandkit::Context& c) -> commandkit::Task
            {
                Appearance a = m_appearance;
                a.cornerRadius = (co_await c.Ask(L"Radius")).AsNumber();
                a.Clamp();
                apply(c, a, text::Get(L"CornerRadiusLabel"), text::Format(L"CornerRadiusIsNow", { std::format(L"{:g}", a.cornerRadius) }));
                co_return {};
            });

        if (!m_options.attachHostAppearance)
        {
            add(L"appearance.backdrop", text::Get(L"AppearanceBackdropName"), L"SetBackdrop",
                text::Get(m_options.offerAcrylic ? L"AppearanceBackdropDescriptionWithAcrylic" : L"AppearanceBackdropDescription"),
                {
                    Choice(L"Kind", text::Get(m_options.offerAcrylic ? L"AppearanceBackdropKindPromptWithAcrylic" : L"AppearanceBackdropKindPrompt"), BackdropChoices(m_options.offerAcrylic), true),
                    Param(L"Color", text::Get(L"AppearanceBackdropColorPrompt"), ParamKind::Text, true),
                    Param(L"Picture", text::Get(L"AppearanceBackdropPicturePrompt"), ParamKind::File, true),
                    Choice(L"Fit", text::Get(L"AppearanceBackdropFitPrompt"), PictureFitChoices(), true),
                    Number(L"Blur", text::Get(L"AppearanceBackdropBlurPrompt"), 0, MaxBackdropBlur, L"px", true),
                    Number(L"Dimming", text::Get(L"AppearanceBackdropDimmingPrompt"), 0, MaxBackdropDimming * 100, L"%", true),
                },
                [this, apply](commandkit::Context& c) -> commandkit::Task
                {
                    BackdropEdit edit;

                    if (auto v = c.Arg(L"Kind"); !v.IsNothing())
                    {
                        edit.kind = BackdropKindFromWord(v.AsText());
                    }

                    if (auto v = c.Arg(L"Color"); !v.IsNothing())
                    {
                        edit.color = ColorFromText(v.AsText());

                        if (!edit.color)
                        {
                            c.Fail(text::Format(L"NotAColor", { v.AsText() }));
                        }
                    }

                    if (auto v = c.Arg(L"Picture"); !v.IsNothing())
                    {
                        edit.picture = v.AsText();
                    }

                    if (auto v = c.Arg(L"Fit"); !v.IsNothing())
                    {
                        edit.fit = PictureFitFromWord(v.AsText());
                    }

                    if (auto v = c.Arg(L"Blur"); !v.IsNothing())
                    {
                        edit.blur = v.AsNumber();
                    }

                    if (auto v = c.Arg(L"Dimming"); !v.IsNothing())
                    {
                        edit.dimming = v.AsNumber() / 100;
                    }

                    if (edit.IsEmpty())
                    {
                        c.Fail(text::Get(L"BackdropSayWhatChanges"));
                    }

                    Appearance a = m_appearance;
                    ApplyBackdropEdit(a, edit);
                    apply(c, a, text::Get(L"BackdropLabel"), BackdropIsNowText(a.backdrop.kind));
                    co_return {};
                });
        }

        auto reset = [](std::wstring prompt)
        {
            auto p = Param(L"Reset", std::move(prompt), ParamKind::Bool, true);
            p.defaultValue = Value(false);
            return p;
        };

        add(L"appearance.font", text::Get(L"AppearanceFontName"), L"SetFont",
            text::Get(L"AppearanceFontDescription"),
            {
                Choice(L"Place", text::Get(L"AppearanceFontPlacePrompt"), FontPlaceChoices(), false),
                Param(L"Family", text::Get(L"AppearanceFontFamilyPrompt"), ParamKind::Text, true),
                Number(L"Size", text::Get(L"AppearanceFontSizePrompt"), MinFontSize, MaxCounterFontSize, L"px", true),
                reset(text::Get(L"AppearanceFontResetPrompt")),
            },
            [this, apply](commandkit::Context& c) -> commandkit::Task
            {
                auto place = FontPlaceFromWord((co_await c.Ask(L"Place")).AsText());

                if (!place)
                {
                    c.Fail(text::Get(L"NoSuchFontPlace"));
                }

                FontEdit edit{ *place };

                if (auto v = c.Arg(L"Family"); !v.IsNothing())
                {
                    edit.family = v.AsText();
                }

                if (auto v = c.Arg(L"Size"); !v.IsNothing())
                {
                    edit.size = v.AsNumber();
                }

                edit.useDefault = c.Arg(L"Reset").AsBool();

                if (edit.IsEmpty())
                {
                    c.Fail(text::Get(L"FontSayWhatChanges"));
                }

                Appearance a = m_appearance;
                ApplyFontEdit(a, edit);
                apply(c, a, FontLabelText(*place), FontIsNowText(*place, a.Resolve(*place)));
                co_return {};
            });

        // A pane by its title or id, "Focused", or a family of panes by an id prefix ending in *.
        auto pane = Param(L"Pane", text::Get(L"AppearancePanePanePrompt"), ParamKind::Ref, false);
        pane.refKind = L"pane";
        pane.choices = { L"Focused" };
        pane.resolve = [this](Value const& answer, std::wstring& why) -> Value
        {
            std::wstring text = Text(answer);

            if (_wcsicmp(text.c_str(), L"Focused") == 0)
            {
                return Value(L"Focused");
            }

            if (!text.empty() && text.back() == L'*')
            {
                return Value(text);
            }

            for (auto spec : Panes())
            {
                if (_wcsicmp(spec->id.c_str(), text.c_str()) == 0)
                {
                    return Value(commandkit::Ref{ L"pane", spec->id });
                }
            }

            for (auto spec : Panes())
            {
                if (_wcsicmp(spec->title.c_str(), text.c_str()) == 0)
                {
                    return Value(commandkit::Ref{ L"pane", spec->id });
                }
            }

            why = text::Format(L"NoPaneCalled", { text });
            return Value();
        };
        pane.describe = [this](Value const& answer) -> std::wstring
        {
            if (answer.GetKind() != Value::Kind::Ref)
            {
                return {};
            }

            PaneId id = answer.AsRef().id;
            std::wstring arg = PaneArg(id);
            return arg == id ? std::wstring() : arg;
        };

        add(L"appearance.pane", text::Get(L"AppearancePaneName"), L"SetPaneLook",
            text::Get(L"AppearancePaneDescription"),
            {
                pane,
                Param(L"Font", text::Get(L"AppearancePaneFontPrompt"), ParamKind::Text, true),
                Number(L"TextSize", text::Get(L"AppearancePaneTextSizePrompt"), MinFontSize, MaxFontSize, L"px", true),
                Number(L"TabTitleSize", text::Get(L"AppearancePaneTabTitleSizePrompt"), MinFontSize, MaxFontSize, L"px", true),
                Param(L"TabTitleColor", text::Get(L"AppearancePaneTabTitleColorPrompt"), ParamKind::Text, true),
                Choice(L"Density", text::Get(L"AppearancePaneDensityPrompt"), DensityChoices(true), true),
                reset(text::Get(L"AppearancePaneResetPrompt")),
            },
            [this, apply](commandkit::Context& c) -> commandkit::Task
            {
                std::wstring key = Text(co_await c.Ask(L"Pane"));

                if (_wcsicmp(key.c_str(), L"Focused") == 0)
                {
                    key = m_focusedPane;
                }

                if (key.empty())
                {
                    c.Fail(text::Get(L"NoPaneFocused"));
                }

                PaneEdit edit{ key };

                if (auto v = c.Arg(L"Font"); !v.IsNothing())
                {
                    edit.fontFamily = v.AsText();
                }

                if (auto v = c.Arg(L"TextSize"); !v.IsNothing())
                {
                    edit.textSize = v.AsNumber();
                }

                if (auto v = c.Arg(L"TabTitleSize"); !v.IsNothing())
                {
                    edit.tabTitleSize = v.AsNumber();
                }

                if (auto v = c.Arg(L"TabTitleColor"); !v.IsNothing())
                {
                    if (_wcsicmp(v.AsText().c_str(), L"Default") == 0)
                    {
                        edit.tabTitleColor = std::optional<uint32_t>{};
                    }
                    else if (auto color = ColorFromText(v.AsText()))
                    {
                        edit.tabTitleColor = color;
                    }
                    else
                    {
                        c.Fail(text::Format(L"NotAColorOrDefault", { v.AsText() }));
                    }
                }

                if (auto v = c.Arg(L"Density"); !v.IsNothing())
                {
                    edit.density = DensityFromWord(v.AsText());
                }

                edit.reset = c.Arg(L"Reset").AsBool();

                if (edit.IsEmpty())
                {
                    c.Fail(text::Get(L"PaneSayWhatChanges"));
                }

                Appearance a = m_appearance;
                ApplyPaneEdit(a, edit);
                std::wstring title = key.back() == L'*' ? key : PaneTitle(key);
                apply(c, a, text::Format(L"PaneLookLabel", { title }), a.panes.contains(key) ? text::Format(L"PaneHasOwnLook", { title }) : text::Format(L"PaneFollowsAppLook", { title }));
                co_return {};
            });

        auto area = Choice(L"Area", text::Get(L"AppearanceUseDefaultsAreaPrompt"), AppearanceAreaChoices(!m_options.attachHostAppearance), true);
        area.defaultValue = Value(L"All");

        add(L"appearance.useDefaults", text::Get(L"AppearanceUseDefaultsName"), L"UseDefaultAppearance", text::Get(L"AppearanceUseDefaultsDescription"),
            { area },
            [this, apply](commandkit::Context& c) -> commandkit::Task
            {
                auto which = AppearanceAreaFromWord(c.Arg(L"Area").AsText());

                if (!which)
                {
                    c.Fail(text::Get(L"NoSuchAppearancePart"));
                }
                if (m_options.attachHostAppearance && *which == AppearanceArea::Backdrop)
                {
                    c.Fail(text::Get(L"AppearanceBackdropOwnedByApp"));
                }

                Appearance a = m_appearance;
                UseDefaults(a, *which, static_cast<bool>(m_options.attachHostAppearance));
                std::wstring label = UseDefaultsLabel(*which);
                apply(c, a, label, text::Format(L"UsesDefaultsNow", { label }));
                co_return {};
            });
    }
}
