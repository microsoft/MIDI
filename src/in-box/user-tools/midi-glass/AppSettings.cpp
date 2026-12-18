// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppSettings.h"
#include "MiddleC.h"
#include "HighResolutionValueSettings.h"

namespace midiglass
{
    namespace
    {
        constexpr wchar_t SettingsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midiglass)";

        constexpr wchar_t ValueLibrarySort[] = L"LibrarySort";
        constexpr wchar_t ValueLibraryShowsList[] = L"LibraryShowsList";
        constexpr wchar_t ValueKeepAwake[] = L"KeepAwakeWhileRunning";
        constexpr wchar_t ValueShowAllFonts[] = L"ShowAllFonts";
        constexpr wchar_t ValueAddPaneView[] = L"AddPaneView";
        constexpr wchar_t ValueShowAssistant[] = L"ShowAssistant";
        constexpr wchar_t ValueRecentLayouts[] = L"RecentLayouts";
        constexpr wchar_t ValueFavoriteLayouts[] = L"FavoriteLayouts";
        constexpr wchar_t ValueFavoritesMoved[] = L"FavoritesMoved";
        constexpr wchar_t ValueSigningThumbprint[] = L"PackSigningThumbprint";
        constexpr wchar_t ValueTimestampServer[] = L"PackTimestampServer";
        constexpr wchar_t ValueSyncDeviceKey[] = L"SyncDeviceKey";

        constexpr wchar_t ValueEditorX[] = L"EditorWindowX";
        constexpr wchar_t ValueEditorY[] = L"EditorWindowY";
        constexpr wchar_t ValueEditorWidth[] = L"EditorWindowWidth";
        constexpr wchar_t ValueEditorHeight[] = L"EditorWindowHeight";
        constexpr wchar_t ValueEditorMaximized[] = L"EditorWindowMaximized";

        constexpr wchar_t ValueEditorLeftPane[] = L"EditorLeftPaneWidth";
        constexpr wchar_t ValueEditorInspector[] = L"EditorInspectorWidth";
        constexpr wchar_t ValueEditorMonitor[] = L"EditorMonitorHeight";
        constexpr wchar_t ValueEditorZoom[] = L"EditorZoomPercent";

        // One value holding "path<tab>ticks" a line at a time, rather than a value per layout.
        // A folder of layouts should not leave a registry key nobody can read.
        constexpr wchar_t FieldSeparator = L'\t';
        constexpr wchar_t RecordSeparator = L'\n';

        std::wstring LowerCopy(_In_ std::wstring value) noexcept
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](wchar_t c) { return static_cast<wchar_t>(::towlower(c)); });

            return value;
        }
    }

    AppSettings::AppSettings() noexcept :
        midiapp::MidiAppSettings(SettingsKeyPath)
    {
    }

    AppSettings& AppSettings::Current() noexcept
    {
        static AppSettings instance{};
        return instance;
    }

    void AppSettings::Load() noexcept
    {
        LoadShared();
        midiapp::middlec::Initialize(SettingsKeyPath);
        LOG_IF_FAILED(midiapp::valuedisplay::Initialize(SettingsKeyPath));

        auto const sort = ReadDword(ValueLibrarySort, 0);

        m_librarySort = sort <= static_cast<uint32_t>(LibrarySort::LastChanged)
            ? static_cast<LibrarySort>(sort)
            : LibrarySort::LastUsed;

        m_libraryShowsList = ReadDword(ValueLibraryShowsList, 0) != 0;
        m_keepAwakeWhileRunning = ReadDword(ValueKeepAwake, 0) != 0;
        m_showAllFonts = ReadDword(ValueShowAllFonts, 0) != 0;
        m_addPaneView = ::midiapp::palette::ViewFromNumber(ReadDword(ValueAddPaneView, static_cast<DWORD>(::midiapp::palette::DefaultView)));
        m_showAssistant = ReadDword(ValueShowAssistant, 1) != 0;

        m_editorPlacement.X = static_cast<int32_t>(ReadDword(ValueEditorX, 0));
        m_editorPlacement.Y = static_cast<int32_t>(ReadDword(ValueEditorY, 0));
        m_editorPlacement.Width = static_cast<int32_t>(ReadDword(ValueEditorWidth, 0));
        m_editorPlacement.Height = static_cast<int32_t>(ReadDword(ValueEditorHeight, 0));
        m_editorPlacement.Maximized = ReadDword(ValueEditorMaximized, 0) != 0;

        m_editorPlacement.Valid =
            m_editorPlacement.Width >= MinimumWindowWidth &&
            m_editorPlacement.Height >= MinimumWindowHeight;

        m_editorLeftPaneWidth = static_cast<int32_t>(ReadDword(ValueEditorLeftPane, 0));
        m_editorInspectorWidth = static_cast<int32_t>(ReadDword(ValueEditorInspector, 0));
        m_editorMonitorHeight = static_cast<int32_t>(ReadDword(ValueEditorMonitor, 0));
        m_editorZoomPercent = static_cast<int32_t>(ReadDword(ValueEditorZoom, 0));

        LoadRecentLayouts();

        m_favoritesMoved = ReadDword(ValueFavoritesMoved, 0) != 0;
        LoadFavoriteLayouts();
    }

    _Use_decl_annotations_
    void AppSettings::EditorPlacement(WindowPlacementInfo const& value) noexcept
    {
        m_editorPlacement = value;
        m_editorPlacement.Valid = true;

        WriteDword(ValueEditorX, static_cast<uint32_t>(value.X));
        WriteDword(ValueEditorY, static_cast<uint32_t>(value.Y));
        WriteDword(ValueEditorWidth, static_cast<uint32_t>(value.Width));
        WriteDword(ValueEditorHeight, static_cast<uint32_t>(value.Height));
        WriteDword(ValueEditorMaximized, value.Maximized ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::EditorPaneSizes(
        int32_t leftPaneWidth,
        int32_t inspectorWidth,
        int32_t monitorHeight,
        int32_t zoomPercent) noexcept
    {
        m_editorLeftPaneWidth = leftPaneWidth;
        m_editorInspectorWidth = inspectorWidth;
        m_editorMonitorHeight = monitorHeight;
        m_editorZoomPercent = zoomPercent;

        WriteDword(ValueEditorLeftPane, static_cast<uint32_t>(leftPaneWidth));
        WriteDword(ValueEditorInspector, static_cast<uint32_t>(inspectorWidth));
        WriteDword(ValueEditorMonitor, static_cast<uint32_t>(monitorHeight));
        WriteDword(ValueEditorZoom, static_cast<uint32_t>(zoomPercent));
    }

    _Use_decl_annotations_
    void AppSettings::LibrarySortOrder(LibrarySort value) noexcept
    {
        m_librarySort = value;

        WriteDword(ValueLibrarySort, static_cast<uint32_t>(value));
    }

    _Use_decl_annotations_
    void AppSettings::LibraryShowsList(bool value) noexcept
    {
        m_libraryShowsList = value;

        WriteDword(ValueLibraryShowsList, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::KeepAwakeWhileRunning(bool value) noexcept
    {
        m_keepAwakeWhileRunning = value;

        WriteDword(ValueKeepAwake, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::ShowAllFonts(bool value) noexcept
    {
        m_showAllFonts = value;

        WriteDword(ValueShowAllFonts, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::AddPaneView(::midiapp::palette::PaletteView value) noexcept
    {
        m_addPaneView = value;

        WriteDword(ValueAddPaneView, static_cast<DWORD>(value));
    }

    _Use_decl_annotations_
    void AppSettings::ShowAssistant(bool value) noexcept
    {
        m_showAssistant = value;

        WriteDword(ValueShowAssistant, value ? 1u : 0u);
    }

    void AppSettings::LoadRecentLayouts() noexcept
    {
        m_recentLayouts.clear();

        try
        {
            auto const stored = ReadString(ValueRecentLayouts, {});

            size_t position{ 0 };

            while (position < stored.size() && m_recentLayouts.size() < MaximumRecentLayouts)
            {
                auto const end = stored.find(RecordSeparator, position);
                auto const line = stored.substr(
                    position, end == std::wstring::npos ? std::wstring::npos : end - position);

                auto const tab = line.find(FieldSeparator);

                if (tab != std::wstring::npos && tab > 0)
                {
                    auto const path = line.substr(0, tab);
                    auto const ticks = _wcstoi64(line.c_str() + tab + 1, nullptr, 10);

                    if (ticks > 0)
                    {
                        m_recentLayouts.emplace_back(path, ticks);
                    }
                }

                if (end == std::wstring::npos)
                {
                    break;
                }

                position = end + 1;
            }
        }
        catch (...)
        {
            m_recentLayouts.clear();
        }
    }

    void AppSettings::SaveRecentLayouts() const noexcept
    {
        try
        {
            std::wstring stored{};

            for (auto const& [path, ticks] : m_recentLayouts)
            {
                stored += path;
                stored += FieldSeparator;
                stored += std::to_wstring(ticks);
                stored += RecordSeparator;
            }

            WriteString(ValueRecentLayouts, stored);
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    int64_t AppSettings::LayoutLastUsed(std::wstring const& layoutFilePath) const noexcept
    {
        auto const key = LowerCopy(layoutFilePath);

        for (auto const& [path, ticks] : m_recentLayouts)
        {
            if (path == key)
            {
                return ticks;
            }
        }

        return 0;
    }

    _Use_decl_annotations_
    void AppSettings::RecordLayoutUse(std::wstring const& layoutFilePath) noexcept
    {
        if (layoutFilePath.empty())
        {
            return;
        }

        auto const key = LowerCopy(layoutFilePath);

        FILETIME now{};
        ::GetSystemTimeAsFileTime(&now);

        auto const ticks = static_cast<int64_t>(
            (static_cast<uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime);

        m_recentLayouts.erase(
            std::remove_if(m_recentLayouts.begin(), m_recentLayouts.end(),
                [&key](auto const& entry) { return entry.first == key; }),
            m_recentLayouts.end());

        m_recentLayouts.insert(m_recentLayouts.begin(), { key, ticks });

        if (m_recentLayouts.size() > MaximumRecentLayouts)
        {
            m_recentLayouts.resize(MaximumRecentLayouts);
        }

        SaveRecentLayouts();
    }

    _Use_decl_annotations_
    void AppSettings::RenameLayouts(std::vector<std::pair<std::wstring, std::wstring>> const& renamed) noexcept
    {
        try
        {
            auto changed = false;

            for (auto const& [from, to] : renamed)
            {
                auto const oldKey = LowerCopy(from);

                for (auto& entry : m_recentLayouts)
                {
                    if (entry.first == oldKey)
                    {
                        entry.first = LowerCopy(to);
                        changed = true;
                    }
                }
            }

            if (changed)
            {
                SaveRecentLayouts();
            }

            auto favoritesChanged = false;

            for (auto const& [from, to] : renamed)
            {
                auto const oldKey = LowerCopy(from);

                for (auto& favorite : m_favoriteLayouts)
                {
                    if (favorite == oldKey)
                    {
                        favorite = LowerCopy(to);
                        favoritesChanged = true;
                    }
                }
            }

            if (favoritesChanged)
            {
                SaveFavoriteLayouts();
            }
        }
        catch (...)
        {
        }
    }

    void AppSettings::LoadFavoriteLayouts() noexcept
    {
        m_favoriteLayouts.clear();

        try
        {
            auto const stored = ReadString(ValueFavoriteLayouts, {});

            size_t position{ 0 };

            while (position < stored.size() && m_favoriteLayouts.size() < MaximumFavoriteLayouts)
            {
                auto const end = stored.find(RecordSeparator, position);
                auto const line = stored.substr(
                    position, end == std::wstring::npos ? std::wstring::npos : end - position);

                if (!line.empty())
                {
                    m_favoriteLayouts.push_back(LowerCopy(line));
                }

                if (end == std::wstring::npos)
                {
                    break;
                }

                position = end + 1;
            }
        }
        catch (...)
        {
            m_favoriteLayouts.clear();
        }
    }

    void AppSettings::SaveFavoriteLayouts() const noexcept
    {
        try
        {
            std::wstring stored{};

            for (auto const& path : m_favoriteLayouts)
            {
                stored += path;
                stored += RecordSeparator;
            }

            WriteString(ValueFavoriteLayouts, stored);
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    bool AppSettings::IsFavoriteLayout(std::wstring const& layoutFilePath) const noexcept
    {
        try
        {
            auto const key = LowerCopy(layoutFilePath);

            return std::find(m_favoriteLayouts.begin(), m_favoriteLayouts.end(), key) != m_favoriteLayouts.end();
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void AppSettings::FavoriteLayout(std::wstring const& layoutFilePath, bool favorite) noexcept
    {
        try
        {
            if (layoutFilePath.empty())
            {
                return;
            }

            auto const key = LowerCopy(layoutFilePath);
            auto const existing = std::find(m_favoriteLayouts.begin(), m_favoriteLayouts.end(), key);

            if (favorite == (existing != m_favoriteLayouts.end()))
            {
                return;
            }

            if (favorite)
            {
                if (m_favoriteLayouts.size() >= MaximumFavoriteLayouts)
                {
                    return;
                }

                m_favoriteLayouts.push_back(key);
            }
            else
            {
                m_favoriteLayouts.erase(existing);
            }

            SaveFavoriteLayouts();
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void AppSettings::MoveFavorites(std::vector<std::wstring> const& layoutFilePaths) noexcept
    {
        try
        {
            for (auto const& path : layoutFilePaths)
            {
                auto const key = LowerCopy(path);

                if (!key.empty() &&
                    m_favoriteLayouts.size() < MaximumFavoriteLayouts &&
                    std::find(m_favoriteLayouts.begin(), m_favoriteLayouts.end(), key) == m_favoriteLayouts.end())
                {
                    m_favoriteLayouts.push_back(key);
                }
            }

            SaveFavoriteLayouts();

            m_favoritesMoved = true;
            WriteDword(ValueFavoritesMoved, 1u);
        }
        catch (...)
        {
        }
    }

    std::wstring AppSettings::SigningThumbprint() const noexcept
    {
        return ReadString(ValueSigningThumbprint, {});
    }

    _Use_decl_annotations_
    void AppSettings::SigningThumbprint(std::wstring const& value) noexcept
    {
        WriteString(ValueSigningThumbprint, value);
    }

    std::wstring AppSettings::TimestampServer() const noexcept
    {
        return ReadString(ValueTimestampServer, {});
    }

    _Use_decl_annotations_
    void AppSettings::TimestampServer(std::wstring const& value) noexcept
    {
        WriteString(ValueTimestampServer, value);
    }

    std::wstring AppSettings::SyncDeviceKey() const noexcept
    {
        return ReadString(ValueSyncDeviceKey, {});
    }

    _Use_decl_annotations_
    void AppSettings::SyncDeviceKey(std::wstring const& value) noexcept
    {
        WriteString(ValueSyncDeviceKey, value);
    }
}
