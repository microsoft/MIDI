// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// See mididiag_driver_checks.h. Deliberately free of the precompiled header, WIL and WinRT, so
// mididiag and the MIDI Troubleshooting and Repair app can both build it as it is.

#include "mididiag_driver_checks.h"

#include <algorithm>
#include <array>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <memory>

namespace mididiag::checks
{
    namespace
    {
        // inMusic's new drivers are all from 2026 or later
        constexpr uint32_t FirstCurrentInMusicYear{ 2026 };

        // Very old Avid drivers came from the same code as the inMusic ones. There's no evidence
        // yet for an exact cutoff year, so this is an estimate. Raise it when there is.
        constexpr uint32_t FirstCurrentAvidYear{ 2006 };

        struct FindCloser
        {
            void operator()(_In_ HANDLE handle) const noexcept
            {
                ::FindClose(handle);
            }
        };

        using UniqueFindHandle = std::unique_ptr<std::remove_pointer_t<HANDLE>, FindCloser>;

        std::wstring Lowered(_In_ std::wstring const& value)
        {
            std::wstring copy{ value };

            std::transform(copy.begin(), copy.end(), copy.begin(),
                [](wchar_t c) { return static_cast<wchar_t>(::towlower(c)); });

            return copy;
        }

        // the whole provider name, or its first word: "RANE" but not "Ranest Audio"
        bool ProviderIsWord(_In_ std::wstring const& lowered, _In_ std::wstring_view const word)
        {
            return lowered == word ||
                (lowered.size() > word.size() && lowered.starts_with(word) && lowered[word.size()] == L' ');
        }

        // INF files are INI shaped, but the interesting values are usually %token% references
        // that have to be resolved through the [Strings] section.
        std::wstring ReadInfValue(
            _In_ std::wstring const& infPath,
            _In_ wchar_t const* const section,
            _In_ wchar_t const* const key)
        {
            std::array<wchar_t, 512> buffer{};

            ::GetPrivateProfileStringW(
                section, key, L"", buffer.data(), static_cast<DWORD>(buffer.size()), infPath.c_str());

            std::wstring value{ buffer.data() };

            if (value.size() >= 2 && value.front() == L'%' && value.back() == L'%')
            {
                auto const token = value.substr(1, value.size() - 2);

                std::array<wchar_t, 512> resolved{};

                ::GetPrivateProfileStringW(
                    L"Strings", token.c_str(), L"", resolved.data(),
                    static_cast<DWORD>(resolved.size()), infPath.c_str());

                std::wstring resolvedValue{ resolved.data() };

                if (!resolvedValue.empty())
                {
                    value = resolvedValue;
                }
            }

            // quoted strings are common in the [Strings] section
            if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
            {
                value = value.substr(1, value.size() - 2);
            }

            return value;
        }

        // The year from "DriverVer = mm/dd/yyyy,version". 0 when it can't be read.
        uint32_t DriverYear(_In_ std::wstring const& driverVer)
        {
            unsigned int month{ 0 };
            unsigned int day{ 0 };
            unsigned int year{ 0 };

            if (swscanf_s(driverVer.c_str(), L" %u/%u/%u", &month, &day, &year) != 3 ||
                month < 1 || month > 12 || day < 1 || day > 31 || year < 1990 || year > 9999)
            {
                return 0;
            }

            return year;
        }

        // The INF's own text, lowered, to find the driver file it installs. INFs are either
        // UTF-16 with a byte order mark or in the system code page.
        std::wstring ReadLoweredInfText(_In_ std::wstring const& path)
        {
            std::ifstream stream{ path, std::ios::binary };

            if (!stream.is_open())
            {
                return {};
            }

            std::string bytes{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };

            if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF && static_cast<unsigned char>(bytes[1]) == 0xFE)
            {
                std::wstring text((bytes.size() - 2) / sizeof(wchar_t), L'\0');

                std::copy_n(bytes.data() + 2, text.size() * sizeof(wchar_t), reinterpret_cast<char*>(text.data()));

                return Lowered(text);
            }

            if (bytes.empty())
            {
                return {};
            }

            auto const required = ::MultiByteToWideChar(
                CP_ACP, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);

            if (required <= 0)
            {
                return {};
            }

            std::wstring text(static_cast<size_t>(required), L'\0');

            ::MultiByteToWideChar(
                CP_ACP, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), required);

            return Lowered(text);
        }

        // Provider names inMusic's brands put in their INFs, compared without regard to case:
        // the RANE FOUR package says "RANE". "Denon DJ" only, because Denon's home audio is a
        // different company. Returns the brand id, or empty.
        std::wstring InMusicBrand(_In_ std::wstring const& loweredProvider)
        {
            struct BrandMatch
            {
                wchar_t const* Text;
                wchar_t const* Brand;
            };

            constexpr BrandMatch Contains[] =
            {
                { L"akai", L"akai" },
                { L"m-audio", L"m_audio" },
                { L"maudio", L"m_audio" },
                { L"midiman", L"m_audio" },
                { L"numark", L"numark" },
                { L"alesis", L"alesis" },
                { L"denon dj", L"denon_dj" },
                { L"inmusic", L"inmusic" },
            };

            for (auto const& match : Contains)
            {
                if (loweredProvider.find(match.Text) != std::wstring::npos)
                {
                    return match.Brand;
                }
            }

            if (ProviderIsWord(loweredProvider, L"rane"))
            {
                return L"rane";
            }

            // "Avid" or "Avid Technology", but not a name that only contains it
            if (ProviderIsWord(loweredProvider, L"avid"))
            {
                return L"avid";
            }

            return {};
        }
    }

    std::wstring_view FamilyName(FlaggedDriverFamily const family) noexcept
    {
        switch (family)
        {
        case FlaggedDriverFamily::OldInMusic:  return L"inmusic";
        case FlaggedDriverFamily::EsiMidiPort: return L"esi_midiport";
        default:                               return L"unknown";
        }
    }

    std::vector<FlaggedDriverPackage> FindFlaggedDriverPackages() noexcept
    {
        std::vector<FlaggedDriverPackage> packages{};

        try
        {
            wchar_t windowsFolder[MAX_PATH]{};

            if (::GetWindowsDirectoryW(windowsFolder, ARRAYSIZE(windowsFolder)) == 0)
            {
                return packages;
            }

            auto const infFolder = std::wstring{ windowsFolder } + L"\\INF\\";
            auto const searchPattern = infFolder + L"oem*.inf";

            WIN32_FIND_DATAW findData{};

            UniqueFindHandle findHandle{ ::FindFirstFileW(searchPattern.c_str(), &findData) };

            if (findHandle.get() == INVALID_HANDLE_VALUE)
            {
                findHandle.release();
                return packages;
            }

            do
            {
                try
                {
                    auto const infPath = infFolder + findData.cFileName;

                    // MIDI comes through the MEDIA class. Their other packages (firmware updaters
                    // and the like) are left out.
                    auto const className = ReadInfValue(infPath, L"Version", L"Class");

                    if (_wcsicmp(className.c_str(), L"MEDIA") != 0)
                    {
                        continue;
                    }

                    auto const provider = ReadInfValue(infPath, L"Version", L"Provider");
                    auto const loweredProvider = Lowered(provider);

                    FlaggedDriverPackage package{};

                    package.PublishedName = findData.cFileName;
                    package.InfPath = infPath;
                    package.Provider = provider;
                    package.ClassName = className;
                    package.DriverVer = ReadInfValue(infPath, L"Version", L"DriverVer");
                    package.DriverYear = DriverYear(package.DriverVer);

                    // Older ESI packages say just "ESI", newer ones "ESI Audiotechnik GmbH". Only
                    // the MIDI Port driver is flagged, not ESI's audio interface drivers.
                    if (ProviderIsWord(loweredProvider, L"esi"))
                    {
                        if (ReadLoweredInfText(infPath).find(L"esimidiport.sys") == std::wstring::npos)
                        {
                            continue;
                        }

                        package.Family = FlaggedDriverFamily::EsiMidiPort;
                        package.Brand = L"esi";

                        packages.push_back(std::move(package));
                        continue;
                    }

                    auto brand = InMusicBrand(loweredProvider);

                    if (brand.empty())
                    {
                        continue;
                    }

                    auto const firstCurrentYear = brand == L"avid" ? FirstCurrentAvidYear : FirstCurrentInMusicYear;

                    // a date that can't be read isn't a reason to tell anyone to remove a driver
                    if (package.DriverYear == 0 || package.DriverYear >= firstCurrentYear)
                    {
                        continue;
                    }

                    package.Family = FlaggedDriverFamily::OldInMusic;
                    package.Brand = std::move(brand);

                    // The Akai MPC Renaissance driver, written by Ploytec, has stopped Windows
                    // with a blue screen when the device is unplugged.
                    package.KnownToCrash = ReadLoweredInfText(infPath).find(L"ploytec") != std::wstring::npos;

                    packages.push_back(std::move(package));
                }
                catch (...)
                {
                    // one unreadable INF doesn't stop the rest
                }
            }
            while (::FindNextFileW(findHandle.get(), &findData));
        }
        catch (...)
        {
        }

        return packages;
    }
}
