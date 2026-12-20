// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The MIDI-CI Profile Builder's model, free of any app and of XAML: the Default Control Change
// Mapping profile's controller catalog, the controls a person has entered or learned, the checks
// that decide what apps are told, and the .midici file it reads and writes.
//
// The Builder handles one profile only: Default Control Change Mapping (M2-113).

#include <sal.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "MidiCiDocument.h"

namespace midiapp::ci::builder
{
    // The profile ID without its last byte, the level.
    inline constexpr std::array<uint8_t, 4> DefaultControlChangeMappingId{ 0x7E, 0x21, 0x00, 0x01 };

    // M2-102 3.2: 00 is partial support, 01 is the minimum the profile requires.
    inline constexpr uint8_t LevelPartial{ 0x00 };
    inline constexpr uint8_t LevelFull{ 0x01 };

    // The Property Exchange resource that lists the controllers (M2-117).
    inline constexpr char ControllerListResource[] = "AllCtrlList";

    inline constexpr size_t MaximumRows{ 256 };
    inline constexpr size_t MaximumTitleLength{ 64 };

    // RPN and NRPN changes per direction, the most one Patchbay step holds.
    inline constexpr size_t MaximumParameterSteps{ 32 };

    // Reads one resource string by key. Each app's Resources.resw has the CiBuilder keys.
    using TextSource = std::function<std::wstring(std::wstring_view)>;

    // ---------------------------------------------------------------------------------------
    // The 128 control change numbers, as M2-113 Appendix A sees them.

    enum class CcRole : uint8_t
    {
        // One of the profile's functions. Apps expect it at this number.
        Standard,

        // The low half of a standard function's value. It follows its function.
        Fine,

        // Bank select, data entry, parameter selection and mode messages. They always pass
        // through unchanged, and are never learned as a control.
        Protocol,

        // Not given a function by the profile: general purpose and undefined numbers.
        Free,
    };

    enum class CcReset : uint8_t
    {
        DoNotSet,
        Value,
        DeviceSpecific,
    };

    struct CcInfo
    {
        uint8_t Number{ 0 };
        CcRole Role{ CcRole::Free };
        CcReset Reset{ CcReset::DeviceSpecific };

        // The value Reset All Controllers sets, when Reset is Value. Seven bits.
        uint8_t ResetValue{ 0 };
    };

    // Any number; only the low seven bits are used.
    CcInfo const& CcCatalog(_In_ uint8_t number) noexcept;

    // The profile's standard functions, in number order.
    std::span<uint8_t const> StandardCcs() noexcept;

    // The function's name, for example "Modulation" or "General purpose 3".
    std::wstring CcName(_In_ uint8_t number, _In_ TextSource const& text);

    // MIDI 2.0's bit scaling: the top of the narrow range becomes the top of the wide one and
    // the center stays the center.
    uint32_t WidenValue(_In_ uint32_t value, _In_ uint8_t fromBits, _In_ uint8_t toBits) noexcept;

    // ---------------------------------------------------------------------------------------
    // Controls.

    enum class ControllerKind : uint8_t
    {
        ControlChange,
        Registered,
        Assignable,
        PerNoteRegistered,
        PerNoteAssignable,
    };

    // A control change uses Index only (0-127). A registered or assignable controller (RPN or
    // NRPN) uses Bank and Index (0-127 each). A per-note controller uses Index only (0-255).
    struct Controller
    {
        ControllerKind Kind{ ControllerKind::ControlChange };
        uint8_t Bank{ 0 };
        uint8_t Index{ 0 };

        bool operator==(_In_ Controller const& other) const noexcept = default;
    };

    inline constexpr Controller ControlChange(_In_ uint8_t number) noexcept
    {
        return Controller{ ControllerKind::ControlChange, 0, static_cast<uint8_t>(number & 0x7F) };
    }

    bool IsParameter(_In_ ControllerKind kind) noexcept;
    bool IsPerNote(_In_ ControllerKind kind) noexcept;
    bool IsValidController(_In_ Controller const& controller) noexcept;

    // "CC 74", "RPN 0:7", "NRPN 0:71" and so on.
    std::wstring ControllerLabel(_In_ Controller const& controller, _In_ TextSource const& text);

    // Replaces {0} and {1}. A translation that leaves one out still reads.
    std::wstring FillText(_In_ std::wstring_view format, _In_ std::wstring_view first, _In_ std::wstring_view second = {});

    enum class Direction : uint8_t
    {
        // What the instrument sends, and the number apps receive.
        FromInstrument,

        // What apps send, and the number the synth receives.
        ToInstrument,
    };

    enum class RowSource : uint8_t
    {
        Manual,
        Learned,

        // Learned but not accepted yet. Nothing uses it until the person accepts it.
        Captured,
    };

    // Only for the standard functions sent to the instrument.
    enum class Response : uint8_t
    {
        NotChecked,
        Confirmed,
        NotAvailable,
    };

    // What Learn saw, in the resolution it arrived in.
    struct ObservedValues
    {
        bool Any{ false };
        uint8_t Bits{ 7 };
        uint32_t Last{ 0 };
        uint32_t Lowest{ 0 };
        uint32_t Highest{ 0 };
    };

    struct ControlRow
    {
        uint32_t Id{ 0 };
        Direction Way{ Direction::FromInstrument };

        // One of the profile's functions sent to the instrument. Its app number is fixed and
        // the row can't be removed.
        bool Standard{ false };

        // Empty means the catalog's name for Inner.
        std::wstring Title{};

        // The instrument side: what the instrument sends, or what the synth receives.
        Controller Outer{};

        // The app side: what apps receive, or what apps send.
        Controller Inner{};

        RowSource Source{ RowSource::Manual };
        Response Answer{ Response::NotChecked };
        ObservedValues Seen{};
    };

    enum class Claim : uint8_t
    {
        None,
        Partial,
        Full,
    };

    struct Draft
    {
        std::wstring InstrumentName{};

        // Counted from 0.
        uint8_t Group{ 0 };
        uint8_t Channel{ 0 };

        std::vector<ControlRow> Rows{};
        Claim Wanted{ Claim::Full };

        // The program the person checked the controls on, counted from 0. Not saved in the
        // .midici file, which has no place for it.
        std::optional<uint8_t> CheckedProgram{};
        bool OtherProgramsDiffer{ false };

        uint32_t NextId{ 1 };
    };

    // A draft with one row for each standard function sent to the instrument, each at its own
    // number and not checked yet.
    Draft NewDraft(_In_ std::wstring_view instrumentName, _In_ uint8_t group, _In_ uint8_t channel);

    ControlRow* FindRow(_In_ Draft& draft, _In_ uint32_t id) noexcept;
    ControlRow const* FindRow(_In_ Draft const& draft, _In_ uint32_t id) noexcept;

    // nullptr when the draft is full.
    ControlRow* AddRow(_In_ Draft& draft, _In_ Direction way, _In_ Controller const& controller);

    // Standard rows aren't removed.
    bool RemoveRow(_In_ Draft& draft, _In_ uint32_t id) noexcept;

    // Records one learned value on a row, in the resolution it arrived in.
    void Observe(_Inout_ ObservedValues& seen, _In_ uint32_t value, _In_ uint8_t bits) noexcept;

    // The row's own title, or the catalog's name for a named number, or its label. This is the
    // name the file gets too.
    std::wstring RowTitle(_In_ ControlRow const& row, _In_ TextSource const& text);

    // ---------------------------------------------------------------------------------------
    // Checks.

    enum class ProblemKind : uint8_t
    {
        // Two controls reach the same number, so the receiver can't tell them apart.
        SharedInput,

        // Two rows start from the same number in the same direction.
        DuplicateInput,

        // A row uses bank select, data entry, a parameter-selection number or a mode message.
        ProtocolNumber,

        // A row uses the low half of a standard function by itself.
        FineNumber,

        // A control change can only become a control change, and an RPN or NRPN can only
        // become an RPN or NRPN.
        MixedKinds,

        // A per-note controller can't move to another number.
        PerNoteChanged,

        // A standard function sent to the instrument has to arrive as a control change.
        StandardNotControlChange,

        // A non-standard control apps send uses a standard function's number.
        StandardNumberTaken,

        TooManyParameters,
    };

    struct Problem
    {
        ProblemKind Kind{ ProblemKind::SharedInput };
        Direction Way{ Direction::ToInstrument };
        uint32_t RowId{ 0 };

        // 0 when only one row is involved.
        uint32_t OtherRowId{ 0 };

        // The number the problem is about.
        Controller Number{};
    };

    struct CheckResult
    {
        // The most the checks allow, and what apps are told once the person's choice is
        // applied.
        Claim Allowed{ Claim::None };
        Claim Effective{ Claim::None };

        size_t StandardConfirmed{ 0 };
        size_t StandardNotChecked{ 0 };
        size_t StandardNotAvailable{ 0 };

        // Standard functions that reach the instrument at another number.
        size_t StandardMoved{ 0 };

        size_t Captured{ 0 };
        size_t Controls{ 0 };

        // The claim is off because other programs differ and the host can't pause it.
        bool ProgramBlocksClaim{ false };

        std::vector<Problem> Problems{};

        // App numbers held back on the way to the instrument.
        std::vector<uint8_t> HeldBack{};

        bool CanSave() const noexcept { return Problems.empty(); }
        bool CanApply() const noexcept { return Problems.empty(); }
    };

    // canPauseClaim: the host can turn the claim off when another program is picked and back
    // on for the checked one.
    CheckResult Check(_In_ Draft const& draft, _In_ bool canPauseClaim);

    // ---------------------------------------------------------------------------------------
    // What the host does with a finished draft.

    struct ParameterStep
    {
        Controller From{};
        Controller To{};
    };

    struct DirectionPlan
    {
        // -1 leaves the number as it is.
        std::array<int16_t, 128> ControlMap{};
        std::array<bool, 128> KeepOut{};
        std::vector<ParameterStep> Parameters{};

        DirectionPlan() noexcept { ControlMap.fill(-1); }

        bool HasControlMap() const noexcept;
        bool HasKeepOut() const noexcept;
        bool IsEmpty() const noexcept { return !HasControlMap() && !HasKeepOut() && Parameters.empty(); }
    };

    // The seam between the Builder and its host. Patchbay turns the two directions into steps
    // and writes the document for its MIDI-CI responder. A later managed proxy can use Claim,
    // Level and the program rule to answer Set Profile On and to report changes.
    struct ApplyPlan
    {
        uint8_t Group{ 0 };
        uint8_t Channel{ 0 };
        std::wstring InstrumentName{};

        DirectionPlan FromInstrument{};
        DirectionPlan ToInstrument{};

        Claim Effective{ Claim::None };
        uint8_t Level{ LevelPartial };
        bool PauseOnOtherPrograms{ false };
        std::optional<uint8_t> CheckedProgram{};

        CiDocument Document{};
    };

    // The routes for both directions. Only meaningful when the check found no problems.
    DirectionPlan PlanDirection(_In_ Draft const& draft, _In_ Direction way);

    // existing is the document the draft was opened from, or an empty one. Its other channels,
    // other profiles, device information and other resources are kept. profileName is the
    // name written for the profile.
    std::optional<ApplyPlan> MakeApplyPlan(
        _In_ Draft const& draft,
        _In_ CiDocument const& existing,
        _In_ bool canPauseClaim,
        _In_ std::wstring_view profileName,
        _In_ TextSource const& text);

    // Merges the draft into a copy of existing. Rows still captured aren't written.
    CiDocument ToCiDocument(
        _In_ Draft const& draft,
        _In_ CheckResult const& check,
        _In_ CiDocument const& existing,
        _In_ std::wstring_view profileName,
        _In_ TextSource const& text);

    // A proxy represents one channel. Don't publish the other channels kept in the file.
    // Empty when there is no list for this channel.
    std::wstring ControllerListForChannel(_In_ CiDocument const& document, _In_ uint8_t channel);

    // Reads the draft for one group and channel. The file holds only the numbers apps see, so
    // the instrument's numbers come from the routes that are in place now, when the host has
    // them.
    Draft FromCiDocument(
        _In_ CiDocument const& document,
        _In_ std::wstring_view instrumentName,
        _In_ uint8_t group,
        _In_ uint8_t channel,
        _In_opt_ DirectionPlan const* fromInstrument,
        _In_opt_ DirectionPlan const* toInstrument);

    // The profile on this channel, if the document claims it.
    std::optional<CiProfile> FindProfile(_In_ CiDocument const& document, _In_ uint8_t channel) noexcept;

    // ---------------------------------------------------------------------------------------
    // MIDI Learn.

    enum class LearnOutcome : uint8_t
    {
        // Not a control, or part of one that isn't finished yet.
        None,
        Control,

        // A control, on another group or channel than the one being learned.
        OtherChannel,

        // A program change: say so rather than learn nothing silently.
        ProgramChange,
    };

    struct LearnResult
    {
        LearnOutcome Outcome{ LearnOutcome::None };
        Controller Number{};
        uint32_t Value{ 0 };

        // 7 for a MIDI 1.0 control change, 14 for a MIDI 1.0 RPN or NRPN, 32 for MIDI 2.0.
        uint8_t Bits{ 7 };

        // A relative RPN or NRPN: Value is a signed change, not a position.
        bool Relative{ false };

        uint8_t Group{ 0 };
        uint8_t Channel{ 0 };
    };

    // Turns incoming Universal MIDI Packets into controls. A MIDI 1.0 RPN or NRPN arrives as
    // several control changes; the matcher puts them back together. Feed it whole packets, in
    // order, on one thread.
    class LearnMatcher
    {
    public:
        void Arm(_In_ uint8_t group, _In_ uint8_t channel) noexcept;
        LearnResult Feed(_In_ std::span<uint32_t const> words) noexcept;

    private:
        struct Selection
        {
            int16_t RegisteredBank{ -1 };
            int16_t RegisteredIndex{ -1 };
            int16_t AssignableBank{ -1 };
            int16_t AssignableIndex{ -1 };
            bool AssignableSelected{ false };
            bool Any{ false };
            uint8_t DataMsb{ 0 };
        };

        LearnResult FromMidi1ControlChange(_In_ uint8_t group, _In_ uint8_t channel, _In_ uint8_t number, _In_ uint8_t value) noexcept;

        uint8_t m_group{ 0 };
        uint8_t m_channel{ 0 };
        std::array<Selection, 16 * 16> m_selections{};
    };

    // One message that sets one control, for "Try a value". value is in the message's own
    // resolution: 32 bits for MIDI 2.0, otherwise 7 bits for a control change and 14 for an
    // RPN or NRPN. Empty for a per-note controller, which needs a note.
    std::vector<uint32_t> TestMessage(
        _In_ Controller const& controller,
        _In_ uint8_t group,
        _In_ uint8_t channel,
        _In_ uint32_t value,
        _In_ bool midi2);

    // The largest value TestMessage takes for this controller.
    uint32_t TestValueMaximum(_In_ Controller const& controller, _In_ bool midi2) noexcept;
}
