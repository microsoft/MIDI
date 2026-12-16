// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppSettings.h"

namespace midiglass
{
    namespace
    {
        // The same key AppSettings.cpp keeps the rest of this app's settings under.
        constexpr wchar_t SettingsKeyPath[]{ LR"(Software\Microsoft\Windows MIDI Services\Tools\midiglass)" };

        constexpr wchar_t ValueEnabled[]{ L"McpEnabled" };
        constexpr wchar_t ValueApprovals[]{ L"McpApprovals" };
        constexpr DWORD MaximumApprovalBytes = 2 * 1024 * 1024 + sizeof(wchar_t);

        // One DWORD per command, named by its Settings id.
        constexpr wchar_t PermissionsKeyPath[]{ LR"(Software\Microsoft\Windows MIDI Services\Tools\midiglass\CommandPermissions)" };
    }

    _Use_decl_annotations_
    bool AppSettings::CommandPermitted(assist::Requester who, std::wstring_view id) const noexcept
    {
        auto const fallback = assist::AllowedByDefault(who, id);

        if (assist::AccessOf(id) == assist::CommandAccess::Never)
        {
            return false;
        }

        try
        {
            auto const name = assist::PermissionSettingId(who, id);
            DWORD value{}, bytes{ sizeof(value) };
            auto const status = ::RegGetValueW(HKEY_CURRENT_USER, PermissionsKeyPath, name.c_str(),
                RRF_RT_REG_DWORD, nullptr, &value, &bytes);

            if (status != ERROR_SUCCESS || bytes != sizeof(value) || value > 1)
            {
                if (status != ERROR_FILE_NOT_FOUND)
                {
                    LOG_WIN32(status == ERROR_SUCCESS ? ERROR_INVALID_DATA : status);
                }

                return fallback;
            }

            return value != 0;
        }
        CATCH_LOG()

        return fallback;
    }

    _Use_decl_annotations_
    void AppSettings::CommandPermitted(assist::Requester who, std::wstring_view id, bool allowed) const
    {
        THROW_HR_IF(E_INVALIDARG, assist::AccessOf(id) == assist::CommandAccess::Never);
        auto const name = assist::PermissionSettingId(who, id);
        wil::unique_hkey key;
        THROW_IF_WIN32_ERROR(::RegCreateKeyExW(HKEY_CURRENT_USER, PermissionsKeyPath, 0, nullptr,
            REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, key.put(), nullptr));
        DWORD const value{ allowed ? 1u : 0u };
        THROW_IF_WIN32_ERROR(::RegSetValueExW(key.get(), name.c_str(), 0, REG_DWORD,
            reinterpret_cast<BYTE const*>(&value), sizeof(value)));
    }

    bool AppSettings::McpEnabled() const
    {
        DWORD value{}, bytes{ sizeof(value) };
        auto const status = ::RegGetValueW(HKEY_CURRENT_USER, SettingsKeyPath, ValueEnabled,
            RRF_RT_REG_DWORD, nullptr, &value, &bytes);
        if (status == ERROR_FILE_NOT_FOUND) { return false; }
        THROW_IF_WIN32_ERROR(status);
        THROW_HR_IF(E_INVALIDARG, bytes != sizeof(value) || value > 1);
        return value != 0;
    }

    _Use_decl_annotations_
    void AppSettings::McpEnabled(bool enabled) const
    {
        wil::unique_hkey key;
        THROW_IF_WIN32_ERROR(::RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKeyPath, 0, nullptr,
            REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, key.put(), nullptr));
        DWORD const value{ enabled ? 1u : 0u };
        THROW_IF_WIN32_ERROR(::RegSetValueExW(key.get(), ValueEnabled, 0, REG_DWORD,
            reinterpret_cast<BYTE const*>(&value), sizeof(value)));
    }

    std::wstring AppSettings::McpApprovals() const
    {
        DWORD bytes{};
        auto const status = ::RegGetValueW(HKEY_CURRENT_USER, SettingsKeyPath, ValueApprovals,
            RRF_RT_REG_SZ, nullptr, nullptr, &bytes);
        if (status == ERROR_FILE_NOT_FOUND) { return {}; }
        THROW_IF_WIN32_ERROR(status);
        THROW_HR_IF(E_INVALIDARG, bytes < sizeof(wchar_t) || bytes > MaximumApprovalBytes ||
            bytes % sizeof(wchar_t) != 0);
        std::wstring value(bytes / sizeof(wchar_t), L'\0');
        THROW_IF_WIN32_ERROR(::RegGetValueW(HKEY_CURRENT_USER, SettingsKeyPath, ValueApprovals,
            RRF_RT_REG_SZ, nullptr, value.data(), &bytes));
        THROW_HR_IF(E_INVALIDARG, bytes < sizeof(wchar_t) || bytes % sizeof(wchar_t) != 0 ||
            value.at(bytes / sizeof(wchar_t) - 1) != L'\0');
        value.resize(bytes / sizeof(wchar_t) - 1);
        THROW_HR_IF(E_INVALIDARG, value.find(L'\0') != std::wstring::npos);
        return value;
    }

    _Use_decl_annotations_
    void AppSettings::McpApprovals(std::wstring const& value) const
    {
        THROW_HR_IF(E_INVALIDARG, value.size() >= MaximumApprovalBytes / sizeof(wchar_t) ||
            value.find(L'\0') != std::wstring::npos);
        wil::unique_hkey key;
        THROW_IF_WIN32_ERROR(::RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKeyPath, 0, nullptr,
            REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, key.put(), nullptr));
        THROW_IF_WIN32_ERROR(::RegSetValueExW(key.get(), ValueApprovals, 0, REG_SZ,
            reinterpret_cast<BYTE const*>(value.c_str()), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))));
    }
}
