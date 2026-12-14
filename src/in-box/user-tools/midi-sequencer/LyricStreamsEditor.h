// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The words part of the lyrics editor (design section 23): every set of words in the song, one at
// a time, with its name, singer, language, ruby language and channel. It edits a copy. The lyrics
// dialog applies the result through the usual undo path.

#include "LyricStreams.h"

namespace winrt::midisequencer::implementation
{
    namespace seq = ::midisequencer;

    // A set of words as the app names it: its own name, else its language, else "Main words" or
    // its number.
    winrt::hstring LyricStreamDisplayName(_In_ seq::LyricsTrack const& lyrics, _In_ size_t stream);

    // The display names of every set of words but one, in order, as a list.
    winrt::hstring LyricStreamNamesExcept(_In_ seq::LyricsTrack const& lyrics, _In_ size_t kept);

    // The problem with words the editor made, as they'd be applied: sets of words left empty are
    // dropped then, so they can't clash with anything.
    seq::LyricStreamsProblem CheckEditedLyricStreams(_In_ seq::Sequence const& song, _In_ seq::LyricsTrack const& lyrics);

    // What to tell a person about a problem CheckEditedLyricStreams found. Empty for none.
    winrt::hstring LyricStreamsProblemText(
        _In_ seq::Sequence const& song,
        _In_ seq::LyricsTrack const& lyrics,
        _In_ seq::LyricStreamsProblem problem);

    class LyricStreamsEditor : public std::enable_shared_from_this<LyricStreamsEditor>
    {
    public:
        // song: the song as the dialog opens. newSinger: who sings when the song has no words yet.
        static std::shared_ptr<LyricStreamsEditor> Create(
            _In_ seq::Sequence const& song,
            _In_ std::wstring const& newSinger,
            _In_ media::Brush const& captionBrush,
            _In_ media::Brush const& problemBrush);

        xaml::UIElement Element() const noexcept;

        // The words as edited, placed on the song as it is now. Every set keeps its ID.
        seq::LyricsTrack Result(_In_ seq::Sequence const& song, _In_ seq::LyricPlacement placement, _In_ int64_t beatStart) const;

        // Whether the words can be applied. When they can't, says why under the words.
        bool CheckAndShow();

        // The ID the main words had when the dialog opened. When Set as main words swaps them,
        // the set with this ID is the one that was the main words.
        std::wstring const& OpenedMainId() const noexcept;

    private:
        struct Words
        {
            winrt::hstring Original{};
            winrt::hstring Current{};
        };

        LyricStreamsEditor() = default;

        void Build(_In_ media::Brush const& captionBrush, _In_ media::Brush const& problemBrush);
        void FillPicker();
        void FillSingers();
        void FillChannels();
        void Load(_In_ size_t stream);
        void ShowProblem(_In_ winrt::hstring const& text);
        void ShowClash();
        void AddStream();
        void DuplicateStream();
        void RemoveStream();
        void MakeMain();
        void Rename(_In_ winrt::hstring const& name);
        bool HasWords(_In_ size_t stream) const;

        // The song's tracks and words as the dialog opened, to name singers and find clashes.
        seq::Sequence m_song{};
        seq::LyricsTrack m_working{};
        std::wstring m_openedMainId{};
        std::vector<Words> m_texts{};
        std::vector<std::wstring> m_singerIds{};
        size_t m_current{ 0 };
        bool m_loading{ false };

        controls::StackPanel m_root{ nullptr };
        controls::ComboBox m_picker{ nullptr };
        controls::Button m_duplicate{ nullptr };
        controls::Button m_rename{ nullptr };
        controls::TextBox m_renameBox{ nullptr };
        controls::Flyout m_renameFlyout{ nullptr };
        controls::Button m_remove{ nullptr };
        controls::Flyout m_removeFlyout{ nullptr };
        controls::TextBlock m_removeText{ nullptr };
        controls::Button m_makeMain{ nullptr };
        controls::Button m_add{ nullptr };
        controls::TextBox m_words{ nullptr };
        controls::ComboBox m_singer{ nullptr };
        controls::TextBox m_language{ nullptr };
        controls::ComboBox m_channel{ nullptr };
        controls::TextBox m_ruby{ nullptr };
        controls::TextBlock m_problem{ nullptr };
    };
}
