// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The 32 bits of one UMP word, numbered, for picking a bit field with the pointer: press on a
// bit and drag to the last one. It shows the bits typed into the From and To boxes beside it, too.
// Bit 31 is on the top left; bits 31 to 16 are the top row and 15 to 0 the bottom one.
namespace midipatchbay::parts
{
    class BitRangePicker : public std::enable_shared_from_this<BitRangePicker>
    {
    public:
        using Picked = std::function<void(uint8_t highBit, uint8_t lowBit)>;

        // picked is called once, when the button comes up at the end of a drag
        static std::shared_ptr<BitRangePicker> Create(_In_ uint8_t highBit, _In_ uint8_t lowBit, _In_ Picked const& picked);

        xaml::FrameworkElement Root() const noexcept { return m_root; }

        // Shows these bits as the chosen ones, without calling picked.
        void Show(_In_ uint8_t highBit, _In_ uint8_t lowBit) noexcept;

    private:
        BitRangePicker() = default;

        void Build();
        std::optional<uint8_t> BitAt(_In_ winrt::Windows::Foundation::Point const& point) const noexcept;
        void Paint() noexcept;

        controls::Grid m_root{ nullptr };
        std::vector<controls::Border> m_cells{};
        uint8_t m_highBit{ 31 };
        uint8_t m_lowBit{ 0 };
        std::optional<uint8_t> m_anchor{};
        Picked m_picked{};
    };
}
