// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "ResourceCopyPath.h"
#include "Telemetry.h"

#include <winrt/Microsoft.UI.Xaml.h>

namespace midisequencer
{
    namespace details
    {
        inline winrt::Microsoft::UI::Xaml::ResourceDictionary CopySequencerResourcesOnPath(
            _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& source,
            _In_opt_ ResourceCopyPath const* parent)
        {
            namespace xaml = winrt::Microsoft::UI::Xaml;
            auto const identity = source.as<::IUnknown>();
            ResourceCopyPath const path{ identity.get(), parent };
            auto const status = path.Check();
            if (status != ResourceCopyPath::Status::Ready)
            {
                TraceOperationFailure(L"resource.copy",
                    status == ResourceCopyPath::Status::Cycle ? L"cycle" : L"depthLimit", E_INVALIDARG);
                winrt::throw_hresult(E_INVALIDARG);
            }

            xaml::ResourceDictionary copy;
            for (auto const& entry : source)
            {
                if (auto const dictionary = entry.Value().try_as<xaml::ResourceDictionary>())
                {
                    copy.Insert(entry.Key(), CopySequencerResourcesOnPath(dictionary, &path));
                }
                else
                {
                    copy.Insert(entry.Key(), entry.Value());
                }
            }
            for (auto const& theme : source.ThemeDictionaries())
            {
                copy.ThemeDictionaries().Insert(theme.Key(),
                    CopySequencerResourcesOnPath(theme.Value().as<xaml::ResourceDictionary>(), &path));
            }
            for (auto const& merged : source.MergedDictionaries())
            {
                copy.MergedDictionaries().Append(CopySequencerResourcesOnPath(merged, &path));
            }
            return copy;
        }
    }

    // Dictionary containers have one owner. Brushes, styles and templates stay shared.
    inline winrt::Microsoft::UI::Xaml::ResourceDictionary CopySequencerResources(
        _In_ winrt::Microsoft::UI::Xaml::ResourceDictionary const& source)
    {
        return details::CopySequencerResourcesOnPath(source, nullptr);
    }
}
