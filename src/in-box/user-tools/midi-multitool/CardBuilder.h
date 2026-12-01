// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The pieces every calculator page is built from: cards, labeled fields and result rows, so the
// pages look and read the same. Text always comes in from the caller, who reads it from
// Resources.resw. Every field gets its label as its accessible name.

namespace midimultitool::ui
{
    using CopyHandler = std::function<void(winrt::hstring const& label, winrt::hstring const& value)>;

    struct Card
    {
        controls::Border Root{ nullptr };
        controls::StackPanel Body{ nullptr };
        controls::TextBlock Title{ nullptr };
    };

    // "Copy {0}" from the app's resources, for the copy buttons' accessible names and tooltips.
    void SetCopyNameFormat(_In_ winrt::hstring const& format);

    Card MakeCard(_In_ winrt::hstring const& title, _In_ wchar_t const* glyph);

    // A short paragraph under a card's title.
    controls::TextBlock MakeHelp(_In_ winrt::hstring const& text);

    // Fields side by side. Keep it to what fits half a window; a second row is another call.
    xaml::FrameworkElement MakeFieldRow(_In_ std::vector<xaml::FrameworkElement> const& fields);

    controls::NumberBox MakeNumberBox(
        _In_ winrt::hstring const& label,
        _In_ double value,
        _In_ double minimum,
        _In_ double maximum,
        _In_ double width);

    controls::TextBox MakeTextBox(_In_ winrt::hstring const& label, _In_ winrt::hstring const& text, _In_ double width);

    controls::ComboBox MakeComboBox(
        _In_ winrt::hstring const& label,
        _In_ std::vector<winrt::hstring> const& items,
        _In_ int32_t selectedIndex,
        _In_ double width);

    // The field with its label above it, the way WinUI headers look, for any control.
    xaml::FrameworkElement Labeled(_In_ winrt::hstring const& label, _In_ xaml::FrameworkElement const& control);

    // Text that sits beside a text box in a field row, on the same baseline: a holder with the
    // text box's own height and border, with the text placed on the box's baseline (measured). framed draws
    // the border, for a result that should look like a box.
    controls::Border MakeInlineText(_In_ controls::TextBlock const& text, _In_ bool framed);

    controls::Button MakeButton(_In_ winrt::hstring const& text, _In_opt_ wchar_t const* glyph, _In_ bool accent);

    // The comps' small button: 28 px tall, 12 px text. subtle has no fill or border, like Reset.
    controls::Button MakeSmallButton(_In_ winrt::hstring const& text, _In_opt_ wchar_t const* glyph, _In_ bool accent, _In_ bool subtle);

    // A field's label as the comps draw it: 12 px, secondary text. WinUI's own header is 14 px.
    controls::TextBlock MakeFieldHeader(_In_ winrt::hstring const& label);

    // A big answer with its unit smaller beside it, as in the comps ("123.077" large, "BPM" small).
    // The unit is the last word when it's only letters (BPM, Hz, ms, cents, bars); otherwise the
    // whole text is large.
    void SetBigText(_In_ controls::TextBlock const& block, _In_ std::wstring_view text, _In_ double size = 28.0, _In_ double unitSize = 14.0);

    // A big answer with a line of detail under it and a copy button.
    struct BigResult
    {
        controls::Border Root{ nullptr };
        controls::TextBlock Value{ nullptr };
        controls::TextBlock Detail{ nullptr };
        controls::StackPanel Actions{ nullptr };
    };

    BigResult MakeBigResult(_In_ winrt::hstring const& label, _In_ CopyHandler const& copy);

    // Rows of "label   value   copy". Values can be selected with the mouse as well.
    class ResultList
    {
    public:
        ResultList();

        controls::Grid Root() const noexcept { return m_grid; }

        controls::TextBlock Add(_In_ winrt::hstring const& label, _In_ CopyHandler const& copy, _In_ bool monospace = false);

        // the label of the row added last, for a label that changes
        controls::TextBlock LastLabel() const noexcept { return m_lastLabel; }

    private:
        controls::Grid m_grid{ nullptr };
        controls::TextBlock m_lastLabel{ nullptr };
        int32_t m_rows{ 0 };
    };

    // Cards in the two columns the comps put them in, when there's room; one column, in the order
    // they were added, when there isn't. Full-width cards go under both columns, or over them with AddAbove.
    class CardColumns
    {
    public:
        CardColumns();

        controls::Grid Root() const noexcept { return m_grid; }

        void Add(_In_ Card const& card, _In_ int32_t column, _In_ bool fullWidth = false);
        void AddAbove(_In_ Card const& card);
        void Layout(_In_ double width);

    private:
        struct Entry
        {
            controls::Border Card{ nullptr };
            int32_t Column{ 0 };
            bool FullWidth{ false };
            bool Above{ false };
        };

        controls::Grid m_grid{ nullptr };
        std::vector<Entry> m_cards{};
        int32_t m_columns{ 0 };
    };

    // A row of joined buttons where exactly one is chosen, like the comps' segmented controls.
    // Each is a toggle button, numbered for screen readers ("2 of 4").
    class Segmented
    {
    public:
        Segmented(_In_ std::vector<winrt::hstring> const& items, _In_ int32_t selected, _In_ winrt::hstring const& name);
        Segmented(Segmented const&) = delete;
        Segmented& operator=(Segmented const&) = delete;

        controls::StackPanel Root() const noexcept { return m_panel; }
        int32_t Selected() const noexcept { return m_selected; }
        void Changed(_In_ std::function<void(int32_t)> const& handler) { m_changed = handler; }

        // Chooses one without calling the handler.
        void Select(_In_ int32_t index);

    private:
        controls::StackPanel m_panel{ nullptr };
        std::vector<controls::Primitives::ToggleButton> m_buttons{};
        int32_t m_selected{ 0 };
        bool m_updating{ false };
        std::function<void(int32_t)> m_changed{};
    };

    // Piano keys from C2 (MIDI note 48) up, two octaves as in the comps or more. Lit keys are
    // the accent color and the bass key orange. With a handler, each key is a toggle button the
    // customer can click or use from the keyboard; without one, it only shows notes.
    class PianoKeyboard
    {
    public:
        static constexpr uint8_t LowestNote = 48;

        // namer gives a key's accessible name and, for each C, its label ("C3")
        PianoKeyboard(
            _In_ winrt::hstring const& name,
            _In_ std::function<winrt::hstring(uint8_t note, bool label)> const& namer,
            _In_ std::function<void(uint8_t note, bool on)> const& toggled,
            _In_ int32_t octaves = 2);
        PianoKeyboard(PianoKeyboard const&) = delete;
        PianoKeyboard& operator=(PianoKeyboard const&) = delete;

        controls::Grid Root() const noexcept { return m_grid; }

        // Lights these notes, and the bass in orange. Doesn't call the handler.
        void Show(_In_ std::vector<uint8_t> const& notes, _In_ std::optional<uint8_t> bass);

        // After the middle C setting changes.
        void Rename();

    private:
        struct Key
        {
            uint8_t Note{ 0 };
            bool Black{ false };
            controls::Primitives::ToggleButton Button{ nullptr };
            controls::Border Face{ nullptr };
            controls::TextBlock Label{ nullptr };
        };

        void Paint(_In_ Key const& key, _In_ bool on, _In_ bool bass);

        controls::Grid m_grid{ nullptr };
        std::vector<Key> m_keys{};
        std::function<winrt::hstring(uint8_t, bool)> m_namer{};
        std::function<void(uint8_t, bool)> m_toggled{};
        bool m_updating{ false };
    };

    // One field of a bit diagram: a short name over its value, as wide as its bits.
    struct BitField
    {
        winrt::hstring Name{};
        winrt::hstring Value{};
        int32_t Bits{ 1 };
        // 0 blue, 1 orange, 2 purple, 3 gray, the comps' colors
        int32_t Color{ 3 };
    };

    // A Grid that shows the fields side by side. Fill again whenever the fields change.
    controls::Grid MakeBitDiagram();
    void FillBitDiagram(_In_ controls::Grid const& diagram, _In_ std::vector<BitField> const& fields);

    void CopyText(_In_ winrt::hstring const& text) noexcept;
}
