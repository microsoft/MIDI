// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// See LatencySymbols.h. DbgHelp in System32 reads a symbol file from a folder but can't
// download one (that needs symsrv.dll, which isn't part of Windows), so this fetches each file
// itself from the symbol server's documented layout:
//
//   https://msdl.microsoft.com/download/symbols/<file.pdb>/<GUID><age>/<file.pdb>

#include "LatencySymbols.h"

#include <windows.h>
#include <dbghelp.h>
#include <shlobj.h>
#include <urlmon.h>

#include <algorithm>
#include <cwchar>
#include <filesystem>
#include <format>
#include <map>
#include <vector>

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "urlmon.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace miditroubleshooter::latency
{
    namespace
    {
        constexpr wchar_t SymbolServer[] = L"https://msdl.microsoft.com/download/symbols";

        // Any value DbgHelp hasn't seen, so this never mixes with symbols a dump might load.
        HANDLE const SymbolSession{ reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x4d494449)) };

        // a symbol file name from a PE file is untrusted: only a plain file name goes into a path
        bool IsPlainFileName(_In_ std::wstring const& name) noexcept
        {
            if (name.empty() || name.size() > 128 || name == L"." || name == L"..")
            {
                return false;
            }

            return std::all_of(name.begin(), name.end(), [](wchar_t const character)
                {
                    return (character >= L'a' && character <= L'z') || (character >= L'A' && character <= L'Z') ||
                        (character >= L'0' && character <= L'9') || character == L'.' || character == L'_' || character == L'-';
                });
        }

        // The symbol file that belongs to a driver file, as its debug directory names it.
        struct SymbolFileId
        {
            std::wstring FileName{};
            std::wstring Index{};
        };

        bool ReadSymbolFileId(_In_ std::wstring const& imagePath, _Out_ SymbolFileId& id) noexcept
        {
            id = SymbolFileId{};

            try
            {
                SYMSRV_INDEX_INFOW info{};
                info.sizeofstruct = sizeof(info);

                if (!::SymSrvGetFileIndexInfoW(imagePath.c_str(), &info, 0) || info.pdbfile[0] == L'\0')
                {
                    return false;
                }

                auto const& guid = info.guid;

                id.FileName = std::filesystem::path{ info.pdbfile }.filename().wstring();
                id.Index = std::format(L"{:08X}{:04X}{:04X}{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}{:X}",
                    guid.Data1, guid.Data2, guid.Data3,
                    guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
                    guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7],
                    info.age);

                return IsPlainFileName(id.FileName);
            }
            catch (...)
            {
                return false;
            }
        }

        // The folder that holds the symbol file, downloading it first when it isn't there yet.
        std::wstring EnsureSymbolFile(
            _In_ SymbolFileId const& id,
            _In_ std::wstring const& cacheFolder,
            _Inout_ FunctionNameLookup& lookup) noexcept
        {
            try
            {
                auto const folder = std::filesystem::path{ cacheFolder } / id.FileName / id.Index;
                auto const file = folder / id.FileName;

                std::error_code error{};

                if (std::filesystem::exists(file, error) && std::filesystem::file_size(file, error) > 0)
                {
                    return folder.wstring();
                }

                std::filesystem::create_directories(folder, error);

                if (error)
                {
                    return {};
                }

                // to a temporary name first, so a download that stops part way isn't used later
                auto const partial = folder / (id.FileName + L".download");
                auto const url = std::format(L"{}/{}/{}/{}", SymbolServer, id.FileName, id.Index, id.FileName);

                ++lookup.Downloads;

                if (FAILED(::URLDownloadToFileW(nullptr, url.c_str(), partial.c_str(), 0, nullptr)))
                {
                    ++lookup.DownloadFailures;
                    std::filesystem::remove(partial, error);
                    return {};
                }

                std::filesystem::rename(partial, file, error);

                if (error)
                {
                    ++lookup.DownloadFailures;
                    std::filesystem::remove(partial, error);
                    return {};
                }

                return folder.wstring();
            }
            catch (...)
            {
                return {};
            }
        }

        void AddAddress(_In_ Results const& results, _Inout_ std::map<int32_t, std::vector<uint64_t>>& wanted, _In_ uint64_t const address)
        {
            if (address == 0)
            {
                return;
            }

            for (size_t index = 0; index < results.Modules.size(); ++index)
            {
                auto const& module = results.Modules[index];

                if (address >= module.Base && address - module.Base < module.Size)
                {
                    if (module.LocalFileMatches && module.IsMicrosoft && !module.LocalPath.empty())
                    {
                        wanted[static_cast<int32_t>(index)].push_back(address);
                    }

                    return;
                }
            }
        }
    }

    std::wstring DefaultSymbolCacheFolder() noexcept
    {
        try
        {
            PWSTR localAppData{ nullptr };

            if (FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) || localAppData == nullptr)
            {
                return {};
            }

            std::wstring folder{ localAppData };
            ::CoTaskMemFree(localAppData);

            return (std::filesystem::path{ folder } / L"Microsoft" / L"MIDI" / L"Symbols").wstring();
        }
        catch (...)
        {
            return {};
        }
    }

    _Use_decl_annotations_
    FunctionNameLookup AddFunctionNames(Results& results, std::wstring const& cacheFolder, std::atomic<bool> const& cancel) noexcept
    {
        FunctionNameLookup lookup{};

        if (cacheFolder.empty())
        {
            return lookup;
        }

        bool initialized{ false };

        try
        {
            // every code address the report names, by module
            std::map<int32_t, std::vector<uint64_t>> wanted{};

            for (auto const& moment : results.LongestWaits)
            {
                for (auto const& cause : moment.Causes)
                {
                    for (auto const address : cause.SampledCode)
                    {
                        AddAddress(results, wanted, address);
                    }

                    AddAddress(results, wanted, cause.CalledFromAddress);
                    AddAddress(results, wanted, cause.ThreadStart);
                }
            }

            for (auto const& routine : results.Routines)
            {
                AddAddress(results, wanted, routine.Routine);
                AddAddress(results, wanted, routine.ClientRoutine);
            }

            if (wanted.empty())
            {
                return lookup;
            }

            ::SymSetOptions(SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS | SYMOPT_EXACT_SYMBOLS);

            if (!::SymInitializeW(SymbolSession, nullptr, FALSE))
            {
                return lookup;
            }

            initialized = true;

            for (auto& [moduleIndex, addresses] : wanted)
            {
                if (cancel.load())
                {
                    break;
                }

                auto const& module = results.Modules[static_cast<size_t>(moduleIndex)];

                ++lookup.ModulesWanted;

                SymbolFileId id{};

                if (!ReadSymbolFileId(module.LocalPath, id))
                {
                    continue;
                }

                auto const folder = EnsureSymbolFile(id, cacheFolder, lookup);

                if (folder.empty() || !::SymSetSearchPathW(SymbolSession, folder.c_str()))
                {
                    continue;
                }

                // loaded at the address the trace saw it at, so trace addresses work as they are
                if (::SymLoadModuleExW(SymbolSession, nullptr, module.LocalPath.c_str(), nullptr,
                    module.Base, static_cast<DWORD>(module.Size), nullptr, 0) == 0)
                {
                    continue;
                }

                IMAGEHLP_MODULEW64 moduleInfo{};
                moduleInfo.SizeOfStruct = sizeof(moduleInfo);

                // export names only would be misleading for the kernel's own code
                if (!::SymGetModuleInfoW64(SymbolSession, module.Base, &moduleInfo) || moduleInfo.SymType != SymPdb)
                {
                    ::SymUnloadModule64(SymbolSession, module.Base);
                    continue;
                }

                ++lookup.ModulesLoaded;

                std::sort(addresses.begin(), addresses.end());
                addresses.erase(std::unique(addresses.begin(), addresses.end()), addresses.end());

                for (auto const address : addresses)
                {
                    std::vector<uint8_t> buffer(sizeof(SYMBOL_INFOW) + MAX_SYM_NAME * sizeof(wchar_t));
                    auto* const symbol = reinterpret_cast<SYMBOL_INFOW*>(buffer.data());
                    symbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
                    symbol->MaxNameLen = MAX_SYM_NAME;

                    DWORD64 displacement{ 0 };

                    if (::SymFromAddrW(SymbolSession, address, &displacement, symbol))
                    {
                        std::wstring name{ symbol->Name, wcsnlen(symbol->Name, symbol->MaxNameLen) };

                        results.FunctionNames[address] = displacement == 0 ? name : std::format(L"{}+0x{:x}", name, displacement);
                        ++lookup.Names;
                    }
                }

                ::SymUnloadModule64(SymbolSession, module.Base);
            }
        }
        catch (...)
        {
            // whatever was named so far stays
        }

        if (initialized)
        {
            ::SymCleanup(SymbolSession);
        }

        return lookup;
    }
}
