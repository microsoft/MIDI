// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <winrt/Microsoft.UI.Xaml.h>

namespace midisequencer
{
    // Dictionary containers have one owner. Brushes, styles and templates stay shared.
    inline winrt::Microsoft::UI::Xaml::ResourceDictionary CopySequencerResources(
        _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& source)
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        xaml::ResourceDictionary copy;
        for (auto const& entry : source)
        {
            if (auto const dictionary = entry.Value().try_as<xaml::ResourceDictionary>())
            {
                copy.Insert(entry.Key(), CopySequencerResources(dictionary));
            }
            else
            {
                copy.Insert(entry.Key(), entry.Value());
            }
        }
        for (auto const& theme : source.ThemeDictionaries())
        {
            copy.ThemeDictionaries().Insert(theme.Key(),
                CopySequencerResources(theme.Value().as<xaml::ResourceDictionary>()));
        }
        for (auto const& merged : source.MergedDictionaries())
        {
            copy.MergedDictionaries().Append(CopySequencerResources(merged));
        }
        return copy;
    }
}
