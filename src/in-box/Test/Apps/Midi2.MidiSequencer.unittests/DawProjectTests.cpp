// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "DawProjectTests.h"

#include "DawProject.h"
#include "NoteExpression.h"
#include "SequenceSerializer.h"
#include "SequencePattern.h"
#include "SequenceTestData.h"
#include "ZipArchive.h"

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <string_view>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    std::vector<uint8_t> Bytes(std::string_view text)
    {
        return std::vector<uint8_t>{ text.begin(), text.end() };
    }

    std::vector<uint8_t> Zip(
        _In_ std::string_view project,
        _In_ std::string_view metadata = {},
        _In_ midiapp::ZipCompression compression = midiapp::ZipCompression::Deflate)
    {
        std::vector<midiapp::ZipEntry> entries{};
        entries.push_back(midiapp::ZipEntry{ L"project.xml", Bytes(project) });

        if (!metadata.empty())
        {
            entries.push_back(midiapp::ZipEntry{ L"metadata.xml", Bytes(metadata) });
        }

        return midiapp::BuildZip(entries, compression);
    }

    std::string Extract(std::vector<uint8_t> const& file, std::wstring const& name)
    {
        midiapp::ZipReader zip{};
        VERIFY_ARE_EQUAL(static_cast<int>(midiapp::ZipStatus::Read), static_cast<int>(zip.Open(file, 16)));

        for (auto const& item : zip.Items())
        {
            if (item.Name == name)
            {
                std::vector<uint8_t> bytes{};
                VERIFY_ARE_EQUAL(static_cast<int>(midiapp::ZipStatus::Read), static_cast<int>(zip.Extract(item, 64u * 1024u * 1024u, bytes)));
                return std::string{ bytes.begin(), bytes.end() };
            }
        }

        VERIFY_FAIL(L"The entry isn't in the zip");
        return {};
    }

    DawProjectText ExportText()
    {
        DawProjectText text{};
        text.Application = L"Windows MIDI Sequencer";
        text.Version = L"1.0.4";
        text.Title = L"Night Drive Sketch";
        text.Artist = L"Pat Example";
        text.Copyright = L"2026 Pat Example";
        text.PlayedOn = [](std::wstring const& device) { return L"Plays on " + device; };
        return text;
    }

    void VerifySameNotes(std::vector<Note> const& expected, std::vector<Note> const& actual)
    {
        VERIFY_ARE_EQUAL(expected.size(), actual.size());

        for (size_t i = 0; i < expected.size(); ++i)
        {
            VERIFY_ARE_EQUAL(expected[i].Tick, actual[i].Tick);
            VERIFY_ARE_EQUAL(expected[i].Length, actual[i].Length);
            VERIFY_ARE_EQUAL(expected[i].Number, actual[i].Number);
            VERIFY_ARE_EQUAL(expected[i].Channel, actual[i].Channel);
            VERIFY_ARE_EQUAL(expected[i].Velocity, actual[i].Velocity);
            VERIFY_ARE_EQUAL(expected[i].ReleaseVelocity, actual[i].ReleaseVelocity);
        }
    }

    Clip const& ClipOf(ImportedDawProject const& project, std::wstring const& id)
    {
        auto const found = std::find_if(project.Clips.begin(), project.Clips.end(), [&](Clip const& clip) { return clip.Id == id; });
        VERIFY_IS_TRUE(found != project.Clips.end());
        return *found;
    }

    // Shaped like what another DAW writes: an instrument with plug-ins, an audio track, a group,
    // the master, clips that share content, automation, markers, tempo and meter changes, and a
    // scene. Written for these tests.
    constexpr std::string_view AnotherAppsProject = R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Project version="1.0">
  <Application name="Example DAW" version="5.2"/>
  <Transport>
    <Tempo unit="bpm" value="98.0" id="id0" name="Tempo"/>
    <TimeSignature numerator="3" denominator="4" id="id1"/>
  </Transport>
  <Structure>
    <Track contentType="notes" loaded="true" id="id2" name="Lead" color="#d92e24">
      <Channel audioChannels="2" role="regular" solo="false" id="id3">
        <Devices>
          <ClapPlugin deviceID="com.example.poly" deviceName="Polysynth" deviceRole="instrument" loaded="true" id="id4" name="Polysynth">
            <Enabled value="true" id="id5" name="On/Off"/>
            <State path="plugins/poly.clap-preset"/>
          </ClapPlugin>
          <Equalizer deviceRole="audioFX" deviceName="EQ" id="id6" name="EQ"/>
        </Devices>
        <Mute value="true" id="id7" name="Mute"/>
        <Volume unit="linear" value="0.66" id="id8" name="Volume"/>
      </Channel>
    </Track>
    <Track contentType="audio" loaded="true" id="id9" name="Vocals" color="#3cba54">
      <Channel audioChannels="2" role="regular" id="id10"/>
    </Track>
    <Track contentType="tracks" loaded="true" id="id11" name="Group">
      <Channel role="submix" id="id12"/>
      <Track contentType="notes" loaded="true" id="id13" name="Inner">
        <Channel role="regular" id="id14"/>
      </Track>
    </Track>
    <Track contentType="audio notes" loaded="true" id="id15" name="Master">
      <Channel audioChannels="2" role="master" id="id16">
        <Devices>
          <Compressor deviceRole="audioFX" deviceName="Glue" id="id17"/>
        </Devices>
      </Channel>
    </Track>
  </Structure>
  <Arrangement id="id18">
    <Lanes timeUnit="beats" id="id19">
      <Lanes track="id2" id="id20">
        <Clips id="id21">
          <Clip time="4.0" duration="8.0" playStart="1.0" loopStart="0.0" loopEnd="4.0" name="Riff">
            <Notes id="id22">
              <Note time="0.0" duration="0.5" channel="0" key="60" vel="0.5" rel="0.5"/>
              <Note time="1.0" duration="0.5" channel="0" key="61" vel="0.5" rel="0.5">
                <Points id="id23">
                  <Target expression="pitchBend" channel="0"/>
                  <RealPoint time="0.0" value="0.5"/>
                </Points>
              </Note>
              <Note time="2.0" duration="0.5" channel="0" key="62" vel="0.5" rel="0.5"/>
              <Note time="3.0" duration="0.5" channel="0" key="63" vel="1.0"/>
            </Notes>
          </Clip>
          <Clip time="16.0" duration="4.0" reference="id22" name="Riff once"/>
          <Clip time="24.0" duration="4.0" playStart="1.0" loopStart="0.0" loopEnd="4.0" reference="id22" name="Riff again"/>
        </Clips>
        <Points id="id24">
          <Target expression="channelController" channel="0" controller="74"/>
          <RealPoint time="0.0" value="0.25" interpolation="linear"/>
          <RealPoint time="8.0" value="1.0" interpolation="hold"/>
        </Points>
        <Points unit="linear" id="id25">
          <Target parameter="id8"/>
          <RealPoint time="0.0" value="0.5"/>
        </Points>
      </Lanes>
      <Lanes track="id9" id="id26">
        <Clips id="id27">
          <Clip time="0.0" duration="8.0" playStart="0.0">
            <Audio channels="2" duration="4.0" sampleRate="48000" id="id28">
              <File path="audio/vocals.wav"/>
            </Audio>
          </Clip>
        </Clips>
      </Lanes>
      <Lanes track="id13" id="id29">
        <Notes id="id30">
          <Note time="0" duration="1" channel="0" key="48" vel="0.787402"/>
        </Notes>
      </Lanes>
    </Lanes>
    <Markers id="id31">
      <Marker time="0.0" name="Verse"/>
      <Marker time="8.0" name="Chorus" color="#FF0000"/>
    </Markers>
    <TempoAutomation unit="bpm" id="id32">
      <Target parameter="id0"/>
      <RealPoint time="0.0" value="98.0" interpolation="linear"/>
      <RealPoint time="8.0" value="120.0" interpolation="hold"/>
    </TempoAutomation>
    <TimeSignatureAutomation id="id33">
      <Target parameter="id1"/>
      <TimeSignaturePoint time="0.0" numerator="3" denominator="4"/>
      <TimeSignaturePoint time="6.0" numerator="4" denominator="4"/>
    </TimeSignatureAutomation>
  </Arrangement>
  <Scenes>
    <Scene id="id34" name="Hook">
      <Lanes id="id35">
        <ClipSlot track="id2" hasStop="true" id="id36">
          <Clip time="0.0" duration="4.0" loopStart="0.0" loopEnd="4.0">
            <Notes id="id37">
              <Note time="0.0" duration="1.0" channel="0" key="72" vel="0.75"/>
            </Notes>
          </Clip>
        </ClipSlot>
      </Lanes>
    </Scene>
    <Scene id="id38" name="Empty">
      <Lanes id="id39"/>
    </Scene>
  </Scenes>
</Project>
)xml";

    constexpr std::string_view AnotherAppsMetadata = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<MetaData>
  <Title>Night Drive</Title>
  <Artist>Pat Example</Artist>
  <Copyright>2026 Pat Example</Copyright>
</MetaData>
)xml";
}

void DawProjectTests::ASequenceComesBackFromARoundTrip()
{
    auto sequence = testdata::SampleSequence();
    sequence.Tracks[0].Name = L"Drums & \"Perc\" <A>";

    auto const exported = ExportDawProject(sequence, ExportText());
    VERIFY_IS_TRUE(exported.Succeeded);

    auto const project = ImportDawProject(exported.Bytes);
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(project.Status));

    VERIFY_ARE_EQUAL(std::wstring{ L"Windows MIDI Sequencer" }, project.Application);
    VERIFY_ARE_EQUAL(std::wstring{ L"Night Drive Sketch" }, project.Title);
    VERIFY_ARE_EQUAL(std::wstring{ L"Pat Example" }, project.Artist);
    VERIFY_ARE_EQUAL(std::wstring{ L"2026 Pat Example" }, project.Copyright);

    // The tempo ramp, the meter change and the tags all come back where they were.
    VERIFY_ARE_EQUAL(sequence.Tempo.size(), project.Tempo.size());

    for (size_t i = 0; i < sequence.Tempo.size(); ++i)
    {
        VERIFY_ARE_EQUAL(sequence.Tempo[i].Tick, project.Tempo[i].Tick);
        VERIFY_ARE_EQUAL(sequence.Tempo[i].BeatsPerMinute, project.Tempo[i].BeatsPerMinute);
        VERIFY_ARE_EQUAL(sequence.Tempo[i].RampToNext, project.Tempo[i].RampToNext);
    }

    VERIFY_ARE_EQUAL(sequence.Meter.size(), project.Meter.size());

    for (size_t i = 0; i < sequence.Meter.size(); ++i)
    {
        VERIFY_ARE_EQUAL(sequence.Meter[i].Tick, project.Meter[i].Tick);
        VERIFY_ARE_EQUAL(sequence.Meter[i].Numerator, project.Meter[i].Numerator);
        VERIFY_ARE_EQUAL(sequence.Meter[i].Denominator, project.Meter[i].Denominator);
    }

    VERIFY_IS_TRUE(sequence.Tags == project.Tags);

    VERIFY_ARE_EQUAL(size_t{ 2 }, project.Scenes.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Intro" }, project.Scenes[0].Name);
    VERIFY_ARE_EQUAL(std::wstring{ L"Groove" }, project.Scenes[1].Name);

    // The drums, then the folder holding the bass and the pad.
    VERIFY_ARE_EQUAL(size_t{ 2 }, project.Tracks.size());

    auto const& drums = project.Tracks[0];
    VERIFY_ARE_EQUAL(sequence.Tracks[0].Name, drums.Name);
    VERIFY_ARE_EQUAL(uint32_t{ 0xFF8A65 }, drums.Color);
    VERIFY_IS_FALSE(drums.IsFolder);
    VERIFY_IS_TRUE(drums.Destination.Endpoint.IsEmpty());
    VERIFY_ARE_EQUAL(-1, static_cast<int>(drums.Destination.Channel));

    auto const& folder = project.Tracks[1];
    VERIFY_IS_TRUE(folder.IsFolder);
    VERIFY_ARE_EQUAL(std::wstring{ L"Synths" }, folder.Name);
    VERIFY_ARE_EQUAL(size_t{ 2 }, folder.Children.size());

    auto const& bass = folder.Children[0];
    auto const& pad = folder.Children[1];
    VERIFY_ARE_EQUAL(std::wstring{ L"Bass" }, bass.Name);
    VERIFY_ARE_EQUAL(std::wstring{ L"Pad" }, pad.Name);
    VERIFY_IS_TRUE(pad.Muted);
    VERIFY_IS_FALSE(bass.Muted);

    // A placement with no length of its own comes back with the clip's length, which plays the same.
    auto const* beat = FindClip(sequence, L"c-beat-a");
    VERIFY_ARE_EQUAL(size_t{ 2 }, drums.Timeline.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, drums.Timeline[0].Tick);
    VERIFY_ARE_EQUAL(Bar * 4, drums.Timeline[0].Length);
    VERIFY_ARE_EQUAL(Bar * 8, drums.Timeline[1].Tick);
    VERIFY_ARE_EQUAL(Bar, drums.Timeline[1].Length);

    for (auto const& placement : drums.Timeline)
    {
        auto const& clip = ClipOf(project, placement.ClipId);
        VERIFY_IS_TRUE(clip.Loop);
        VERIFY_ARE_EQUAL(Bar, clip.Length);
        VERIFY_ARE_EQUAL(std::wstring{ L"Beat A" }, clip.Name);
        VERIFY_ARE_EQUAL(static_cast<int>(ClipOrigin::Imported), static_cast<int>(clip.Origin));
        VERIFY_ARE_EQUAL(std::wstring{ L"Windows MIDI Sequencer" }, clip.OriginDetail);
        VerifySameNotes(beat->Notes, clip.Notes);
    }

    VERIFY_ARE_EQUAL(size_t{ 2 }, drums.Slots.size());
    VERIFY_IS_FALSE(drums.Slots[0].empty());
    VERIFY_IS_TRUE(drums.Slots[1].empty());
    VerifySameNotes(beat->Notes, ClipOf(project, drums.Slots[0]).Notes);

    // Velocities are 16 bits and come back exactly.
    auto const* bassClip = FindClip(sequence, L"c-bass-a");
    VERIFY_ARE_EQUAL(size_t{ 2 }, bass.Timeline.size());
    VERIFY_ARE_EQUAL(Bar * 4, bass.Timeline[0].Tick);
    VERIFY_ARE_EQUAL(Bar * 12, bass.Timeline[1].Tick);
    VerifySameNotes(bassClip->Notes, ClipOf(project, bass.Timeline[0].ClipId).Notes);
    VERIFY_ARE_EQUAL(Bar * 4, ClipOf(project, bass.Timeline[0].ClipId).Length);

    VERIFY_ARE_EQUAL(size_t{ 2 }, bass.Slots.size());
    VERIFY_IS_TRUE(bass.Slots[0].empty());
    VERIFY_IS_FALSE(bass.Slots[1].empty());

    VERIFY_IS_TRUE(sequence.Tracks[1].Children[0].Tags == bass.Tags);
    VERIFY_IS_TRUE(pad.Timeline.empty());

    // The same file read from disk.
    wchar_t folderPath[MAX_PATH]{};
    VERIFY_IS_TRUE(::GetTempPathW(MAX_PATH, folderPath) > 0);

    auto const path = std::filesystem::path{ folderPath } / L"midi-sequencer-dawproject-test.dawproject";

    {
        std::ofstream file{ path, std::ios::binary | std::ios::trunc };
        file.write(reinterpret_cast<char const*>(exported.Bytes.data()), static_cast<std::streamsize>(exported.Bytes.size()));
    }

    auto const fromFile = ImportDawProjectFile(path);
    std::error_code ignored{};
    std::filesystem::remove(path, ignored);

    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(fromFile.Status));
    VERIFY_ARE_EQUAL(project.Clips.size(), fromFile.Clips.size());
    VERIFY_ARE_EQUAL(project.Tracks.size(), fromFile.Tracks.size());
}

void DawProjectTests::TheExportSaysWhereEachTrackPlayed()
{
    auto sequence = testdata::SampleSequence();
    sequence.Tracks[0].Name = L"Drums & \"Perc\" <A>";

    auto const exported = ExportDawProject(sequence, ExportText());
    VERIFY_IS_TRUE(exported.Succeeded);

    auto const project = Extract(exported.Bytes, L"project.xml");
    VERIFY_IS_TRUE(project.starts_with("<?xml version=\"1.0\" encoding=\"UTF-8\""));
    VERIFY_IS_TRUE(project.find("<Project version=\"1.0\">") != std::string::npos);
    VERIFY_IS_TRUE(project.find("<Application name=\"Windows MIDI Sequencer\" version=\"1.0.4\"/>") != std::string::npos);
    VERIFY_IS_TRUE(project.find("comment=\"Plays on TR-8S\"") != std::string::npos);
    VERIFY_IS_TRUE(project.find("comment=\"Plays on Moog One\"") != std::string::npos);
    VERIFY_IS_TRUE(project.find("name=\"Drums &amp; &quot;Perc&quot; &lt;A&gt;\"") != std::string::npos);

    auto const metadata = Extract(exported.Bytes, L"metadata.xml");
    VERIFY_IS_TRUE(metadata.find("<Title>Night Drive Sketch</Title>") != std::string::npos);

    // No timestamps, so the same sequence always gives the same file.
    auto const again = ExportDawProject(sequence, ExportText());
    VERIFY_IS_TRUE(exported.Bytes == again.Bytes);
}

void DawProjectTests::AnotherAppsProjectImports()
{
    auto const project = ImportDawProject(Zip(AnotherAppsProject, AnotherAppsMetadata));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(project.Status));

    VERIFY_ARE_EQUAL(std::wstring{ L"Example DAW" }, project.Application);
    VERIFY_ARE_EQUAL(std::wstring{ L"Night Drive" }, project.Title);
    VERIFY_ARE_EQUAL(std::wstring{ L"Pat Example" }, project.Artist);
    VERIFY_ARE_EQUAL(std::wstring{ L"2026 Pat Example" }, project.Copyright);

    // 98 BPM rising to 120 over two bars of 3/4, then 4/4.
    VERIFY_ARE_EQUAL(size_t{ 2 }, project.Tempo.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, project.Tempo[0].Tick);
    VERIFY_ARE_EQUAL(98.0, project.Tempo[0].BeatsPerMinute);
    VERIFY_IS_TRUE(project.Tempo[0].RampToNext);
    VERIFY_ARE_EQUAL(Beat * 8, project.Tempo[1].Tick);
    VERIFY_ARE_EQUAL(120.0, project.Tempo[1].BeatsPerMinute);
    VERIFY_IS_FALSE(project.Tempo[1].RampToNext);

    VERIFY_ARE_EQUAL(size_t{ 2 }, project.Meter.size());
    VERIFY_ARE_EQUAL(3, static_cast<int>(project.Meter[0].Numerator));
    VERIFY_ARE_EQUAL(Beat * 6, project.Meter[1].Tick);
    VERIFY_ARE_EQUAL(4, static_cast<int>(project.Meter[1].Numerator));

    VERIFY_ARE_EQUAL(size_t{ 2 }, project.Tags.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Verse" }, project.Tags[0].Text);
    VERIFY_IS_FALSE(project.Tags[0].Color.has_value());
    VERIFY_ARE_EQUAL(Beat * 8, project.Tags[1].Tick);
    VERIFY_ARE_EQUAL(uint32_t{ 0xFF0000 }, project.Tags[1].Color.value_or(0));

    // The audio track and the master stay behind. The group keeps its notes track.
    VERIFY_ARE_EQUAL(size_t{ 2 }, project.Tracks.size());

    auto const& lead = project.Tracks[0];
    VERIFY_ARE_EQUAL(std::wstring{ L"Lead" }, lead.Name);
    VERIFY_ARE_EQUAL(uint32_t{ 0xD92E24 }, lead.Color);
    VERIFY_IS_TRUE(lead.Muted);

    auto const& group = project.Tracks[1];
    VERIFY_IS_TRUE(group.IsFolder);
    VERIFY_ARE_EQUAL(size_t{ 1 }, group.Children.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Inner" }, group.Children[0].Name);

    VERIFY_ARE_EQUAL(size_t{ 1 }, project.Instruments.size());
    VERIFY_ARE_EQUAL(lead.Id, project.Instruments[0].first);
    VERIFY_ARE_EQUAL(std::wstring{ L"Polysynth" }, project.Instruments[0].second);

    VERIFY_ARE_EQUAL(size_t{ 1 }, project.LeftOut.AudioTracks);
    VERIFY_ARE_EQUAL(size_t{ 1 }, project.LeftOut.AudioClips);
    VERIFY_ARE_EQUAL(size_t{ 3 }, project.LeftOut.Plugins);
    VERIFY_ARE_EQUAL(size_t{ 1 }, project.LeftOut.OtherAutomation);

    // The pitch bend on one note is that note's own: Per-Note Pitch Bend, centered.
    VERIFY_ARE_EQUAL(size_t{ 0 }, project.LeftOut.NoteExpressions);

    // A loop that starts a beat in is the same loop turned round by a beat.
    VERIFY_ARE_EQUAL(size_t{ 3 }, lead.Timeline.size());
    VERIFY_ARE_EQUAL(Beat * 4, lead.Timeline[0].Tick);
    VERIFY_ARE_EQUAL(Beat * 8, lead.Timeline[0].Length);

    auto const& riff = ClipOf(project, lead.Timeline[0].ClipId);
    VERIFY_ARE_EQUAL(std::wstring{ L"Riff" }, riff.Name);
    VERIFY_IS_TRUE(riff.Loop);
    VERIFY_ARE_EQUAL(Beat * 4, riff.Length);
    VERIFY_ARE_EQUAL(size_t{ 4 }, riff.Notes.size());
    VERIFY_ARE_EQUAL(61, static_cast<int>(riff.Notes[0].Number));
    VERIFY_ARE_EQUAL(int64_t{ 0 }, riff.Notes[0].Tick);
    VERIFY_ARE_EQUAL(60, static_cast<int>(riff.Notes[3].Number));
    VERIFY_ARE_EQUAL(Beat * 3, riff.Notes[3].Tick);
    VERIFY_ARE_EQUAL(Beat / 2, riff.Notes[3].Length);
    VERIFY_ARE_EQUAL(uint16_t{ 32768 }, riff.Notes[3].Velocity);
    VERIFY_ARE_EQUAL(uint16_t{ 65535 }, riff.Notes[2].Velocity);
    VERIFY_ARE_EQUAL(size_t{ 1 }, riff.Events.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, riff.Events[0].Tick);
    VERIFY_ARE_EQUAL(uint32_t{ 0x40603D00 }, riff.Events[0].Words[0]);
    VERIFY_ARE_EQUAL(uint32_t{ 0x80000000 }, riff.Events[0].Words[1]);

    // The same content played once is its own clip. Played the same way again, it's linked.
    auto const& once = ClipOf(project, lead.Timeline[1].ClipId);
    VERIFY_ARE_NOT_EQUAL(riff.Id, once.Id);
    VERIFY_IS_FALSE(once.Loop);
    VERIFY_ARE_EQUAL(Beat * 4, once.Length);
    VERIFY_ARE_EQUAL(60, static_cast<int>(once.Notes[0].Number));
    VERIFY_ARE_EQUAL(Beat * 16, lead.Timeline[1].Tick);

    VERIFY_ARE_EQUAL(riff.Id, lead.Timeline[2].ClipId);
    VERIFY_ARE_EQUAL(Beat * 24, lead.Timeline[2].Tick);

    // Controller 74 from a quarter to full, then holding.
    VERIFY_ARE_EQUAL(size_t{ 1 }, lead.Lanes.size());
    VERIFY_ARE_EQUAL(static_cast<int>(LaneTarget::Controller), static_cast<int>(lead.Lanes[0].Target));
    VERIFY_ARE_EQUAL(74, static_cast<int>(lead.Lanes[0].Number));
    VERIFY_ARE_EQUAL(size_t{ 2 }, lead.Lanes[0].Points.size());
    VERIFY_ARE_EQUAL(uint32_t{ 0x40000000 }, lead.Lanes[0].Points[0].Value);
    VERIFY_IS_FALSE(lead.Lanes[0].Points[0].Hold);
    VERIFY_ARE_EQUAL(Beat * 8, lead.Lanes[0].Points[1].Tick);
    VERIFY_ARE_EQUAL(uint32_t{ 0xFFFFFFFF }, lead.Lanes[0].Points[1].Value);
    VERIFY_IS_TRUE(lead.Lanes[0].Points[1].Hold);

    // Notes straight on a track's lane become one clip at the start.
    auto const& inner = group.Children[0];
    VERIFY_ARE_EQUAL(size_t{ 1 }, inner.Timeline.size());
    VERIFY_ARE_EQUAL(int64_t{ 0 }, inner.Timeline[0].Tick);
    VERIFY_ARE_EQUAL(48, static_cast<int>(ClipOf(project, inner.Timeline[0].ClipId).Notes[0].Number));

    // Every track has a slot for each scene. The hook's clip is in the lead's first.
    VERIFY_ARE_EQUAL(size_t{ 2 }, project.Scenes.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Hook" }, project.Scenes[0].Name);
    VERIFY_ARE_EQUAL(size_t{ 2 }, lead.Slots.size());
    VERIFY_ARE_EQUAL(size_t{ 2 }, group.Slots.size());
    VERIFY_ARE_EQUAL(size_t{ 2 }, inner.Slots.size());
    VERIFY_IS_TRUE(lead.Slots[1].empty());

    auto const& hook = ClipOf(project, lead.Slots[0]);
    VERIFY_IS_TRUE(hook.Loop);
    VERIFY_ARE_EQUAL(Beat * 4, hook.Length);
    VERIFY_ARE_EQUAL(72, static_cast<int>(hook.Notes[0].Number));

    VERIFY_ARE_EQUAL(size_t{ 4 }, project.Clips.size());
}

void DawProjectTests::SecondsBecomeTicksAtTheProjectTempo()
{
    constexpr std::string_view project = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<Project version="1.0">
  <Application name="Example DAW" version="1.0"/>
  <Transport><Tempo unit="bpm" value="120" id="t"/></Transport>
  <Structure>
    <Track contentType="notes" id="k" name="Keys"><Channel role="regular" id="kc"/></Track>
  </Structure>
  <Arrangement id="a">
    <Lanes timeUnit="seconds" id="l">
      <Lanes track="k" id="kl">
        <Clips id="cs">
          <Clip time="3" duration="2" contentTimeUnit="beats" playStart="0">
            <Notes id="n">
              <Note time="0" duration="1" channel="2" key="64" vel="0.5"/>
              <Note time="1" duration="1" channel="2" key="65"/>
            </Notes>
          </Clip>
        </Clips>
      </Lanes>
    </Lanes>
    <TempoAutomation unit="bpm" id="ta">
      <Target parameter="t"/>
      <RealPoint time="0" value="120"/>
      <RealPoint time="4" value="60"/>
    </TempoAutomation>
  </Arrangement>
</Project>
)xml";

    auto const imported = ImportDawProject(Zip(project));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(imported.Status));

    // Two seconds at 120 is four beats. The third second, at 60, is one more.
    VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Tracks.size());
    auto const& keys = imported.Tracks[0];
    VERIFY_ARE_EQUAL(size_t{ 1 }, keys.Timeline.size());
    VERIFY_ARE_EQUAL(Beat * 5, keys.Timeline[0].Tick);
    VERIFY_ARE_EQUAL(Beat * 2, keys.Timeline[0].Length);

    auto const& clip = ClipOf(imported, keys.Timeline[0].ClipId);
    VERIFY_IS_FALSE(clip.Loop);
    VERIFY_ARE_EQUAL(Beat * 2, clip.Length);
    VERIFY_ARE_EQUAL(size_t{ 2 }, clip.Notes.size());
    VERIFY_ARE_EQUAL(Beat, clip.Notes[1].Tick);
    VERIFY_ARE_EQUAL(Beat, clip.Notes[1].Length);
    VERIFY_ARE_EQUAL(2, static_cast<int>(clip.Notes[1].Channel));

    // A tempo point that doesn't say how it moves on holds.
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.Tempo.size());
    VERIFY_IS_FALSE(imported.Tempo[0].RampToNext);
}

void DawProjectTests::PatternsGoOutAsTheNotesTheyPlay()
{
    auto pattern = MakeDrumPattern();

    for (uint16_t step = 0; step < 16; step += 4)
    {
        SetStepOn(pattern.Lanes[0], step, true, pattern.Lanes[0].Note);
    }

    // Twelve steps against sixteen take three bars to line up.
    pattern.Lanes[2].StepCount = 12;
    SetStepOn(pattern.Lanes[2], 0, true, pattern.Lanes[2].Note);
    SetStepOn(pattern.Lanes[2], 6, true, pattern.Lanes[2].Note);

    Clip clip{};
    clip.Id = L"c-p";
    clip.Kind = ClipKind::Pattern;
    clip.Name = L"Beat";
    clip.Seed = 99;
    clip.Pattern = std::move(pattern);
    RefreshPatternPreview(clip);

    Track track{};
    track.Id = L"t-1";
    track.Name = L"Drums";
    track.Destination.Channel = -1;
    track.Timeline = { Placement{ L"c-p", 0, Bar * 6 } };

    Sequence sequence{};
    sequence.Clips = { clip };
    sequence.Tracks = { track };
    NormalizeSequence(sequence);

    auto const exported = ExportDawProject(sequence, ExportText());
    VERIFY_IS_TRUE(exported.Succeeded);

    auto const project = ImportDawProject(exported.Bytes);
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(project.Status));
    VERIFY_ARE_EQUAL(size_t{ 1 }, project.Clips.size());

    auto const expected = MakeNotesFromPattern(*FindClip(sequence, L"c-p"), Bar * 64);
    auto const& imported = project.Clips[0];

    VERIFY_ARE_EQUAL(static_cast<int>(ClipKind::Notes), static_cast<int>(imported.Kind));
    VERIFY_ARE_EQUAL(Bar * 3, imported.Length);
    VERIFY_ARE_EQUAL(expected.Length, imported.Length);
    VerifySameNotes(expected.Notes, imported.Notes);
    VERIFY_ARE_EQUAL(Bar * 6, project.Tracks[0].Timeline[0].Length);
}

void DawProjectTests::ThingsTheFormatCantHoldAreCounted()
{
    auto sequence = testdata::SampleSequence();

    // A controller lane goes out. An RPN lane has no place in the format.
    AutomationLane controller{};
    controller.Id = L"a-cc";
    controller.Target = LaneTarget::Controller;
    controller.Number = 1;
    controller.Points = { LanePoint{ 0, 0x40000000, false }, LanePoint{ Beat * 2, 0xFFFFFFFF, true } };

    AutomationLane registered{};
    registered.Id = L"a-rpn";
    registered.Target = LaneTarget::Registered;
    registered.Points = { LanePoint{ 0, 0x80000000, true } };

    auto* beat = FindClip(sequence, L"c-beat-a");
    beat->Lanes = { controller, registered };
    sequence.Tracks[0].Lanes = { registered };
    auto volume = controller;
    volume.Number = 7;
    volume.Points = { { Beat, 0x90000000, false } };
    sequence.Tracks[1].Children[0].Lanes = { volume };

    auto const exported = ExportDawProject(sequence, ExportText());
    VERIFY_IS_TRUE(exported.Succeeded);

    // Both bass start-up messages can be written as track automation.
    VERIFY_ARE_EQUAL(size_t{ 0 }, exported.SkippedMessages);

    // The clip's RPN lane once, and the track's.
    VERIFY_ARE_EQUAL(size_t{ 2 }, exported.SkippedLanes);

    auto const project = ImportDawProject(exported.Bytes);
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(project.Status));

    auto const& setup = project.Tracks[1].Children[0].Lanes;
    VERIFY_ARE_EQUAL(size_t{ 2 }, setup.size());
    VERIFY_IS_TRUE((setup[0].Target == LaneTarget::Program && setup[0].Points == std::vector<LanePoint>{ { 0, ScaleUp(81, 7, 32), true } }));
    VERIFY_IS_TRUE((setup[1].Target == LaneTarget::Controller && setup[1].Number == 7 &&
        setup[1].Points == std::vector<LanePoint>{ { 0, ScaleUp(100, 7, 32), true }, volume.Points.front() }));

    // Controller 74 at full 32-bit resolution, holding from where it was recorded.
    auto const& bass = ClipOf(project, project.Tracks[1].Children[0].Timeline[0].ClipId);
    VERIFY_ARE_EQUAL(size_t{ 1 }, bass.Lanes.size());
    VERIFY_ARE_EQUAL(static_cast<int>(LaneTarget::Controller), static_cast<int>(bass.Lanes[0].Target));
    VERIFY_ARE_EQUAL(74, static_cast<int>(bass.Lanes[0].Number));
    VERIFY_ARE_EQUAL(1, static_cast<int>(bass.Lanes[0].Channel));
    VERIFY_ARE_EQUAL(size_t{ 1 }, bass.Lanes[0].Points.size());
    VERIFY_ARE_EQUAL(uint32_t{ 0x80000000 }, bass.Lanes[0].Points[0].Value);
    VERIFY_IS_TRUE(bass.Lanes[0].Points[0].Hold);

    auto const& clip = ClipOf(project, project.Tracks[0].Timeline[0].ClipId);
    VERIFY_ARE_EQUAL(size_t{ 1 }, clip.Lanes.size());
    VERIFY_ARE_EQUAL(1, static_cast<int>(clip.Lanes[0].Number));

    // The drums play on channel 10 whatever the lane says, so that's what's written.
    VERIFY_ARE_EQUAL(9, static_cast<int>(clip.Lanes[0].Channel));
    VERIFY_IS_TRUE(controller.Points == clip.Lanes[0].Points);
    VerifySameNotes(beat->Notes, clip.Notes);
    VERIFY_IS_TRUE(project.Tracks[0].Lanes.empty());
}

namespace
{
    ClipEvent Wide(int64_t tick, uint32_t word0, uint32_t word1)
    {
        ClipEvent event{};
        event.Tick = tick;
        event.Words[0] = word0;
        event.Words[1] = word1;
        event.WordCount = 2;
        return event;
    }

    std::vector<ClipEvent> InOrder(std::vector<ClipEvent> events)
    {
        std::sort(events.begin(), events.end(), [](ClipEvent const& a, ClipEvent const& b)
        {
            return a.Tick != b.Tick ? a.Tick < b.Tick : a.Words < b.Words;
        });

        return events;
    }

    // The values Project.xsd allows, from https://github.com/bitwig/dawproject (MIT License):
    // expressionType, and unit.
    constexpr std::string_view SchemaExpressions[] = { "gain", "pan", "transpose", "timbre", "formant", "pressure",
        "channelController", "channelPressure", "polyPressure", "pitchBend", "programChange" };
    constexpr std::string_view SchemaUnits[] = { "linear", "normalized", "percent", "decibel", "hertz", "semitones", "seconds", "beats", "bpm" };

    // Every value of the attribute in the XML, such as every expression="...".
    std::vector<std::string> ValuesOf(std::string const& xml, std::string_view attribute)
    {
        std::vector<std::string> values{};
        auto const opening = " " + std::string{ attribute } + "=\"";

        for (auto at = xml.find(opening); at != std::string::npos; at = xml.find(opening, at + 1))
        {
            auto const start = at + opening.size();
            values.push_back(xml.substr(start, xml.find('"', start) - start));
        }

        return values;
    }

    // The line after the one that starts with the text, trimmed.
    std::string LineAfter(std::string const& xml, std::string_view text)
    {
        auto const at = xml.find(text);
        VERIFY_IS_TRUE(at != std::string::npos);

        auto const next = xml.find('\n', at) + 1;
        auto const start = xml.find_first_not_of(' ', next);
        return xml.substr(start, xml.find('\n', start) - start);
    }
}

void DawProjectTests::BankedProgramsKeepBothBankBytesAndAttributesAreCountedOnce()
{
    auto sequence = testdata::SampleSequence();
    auto& track = sequence.Tracks[0];
    track.Startup = { Wide(0, 0x40C10001, 0x23000405), ClipEvent{ 0, { 0x30100000, 0, 0, 0 }, 2 } };
    auto* beat = FindClip(sequence, L"c-beat-a");
    beat->Events = { Wide(Beat, 0x40C10001, 0x2400007Fu), Wide(Beat * 2, 0x40C10000, 0x25000304u) };
    beat->Notes.front().AttributeType = 3;
    auto const exported = ExportDawProject(sequence, ExportText());
    VERIFY_IS_TRUE(exported.Succeeded);
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.SkippedMessages); // SysEx
    VERIFY_ARE_EQUAL(size_t{ 1 }, exported.SkippedNoteAttributes); // linked clip and slot
    auto const imported = ImportDawProject(exported.Bytes);
    VERIFY_IS_TRUE(imported.Status == DawProjectStatus::Read);
    auto const& placements = imported.Tracks[0].Timeline;
    VERIFY_ARE_EQUAL(size_t{ 3 }, placements.size());
    auto const& clip = ClipOf(imported, placements.front().ClipId);
    VERIFY_IS_TRUE(clip.Events == std::vector<ClipEvent>{ Wide(Beat, 0x40C90001, 0x2400007Fu) });
    VERIFY_ARE_EQUAL(size_t{ 1 }, clip.Lanes.size());
    VERIFY_IS_TRUE(clip.Lanes[0].Target == LaneTarget::Program);
    auto const& setup = ClipOf(imported, placements[1].ClipId);
    VERIFY_IS_FALSE(setup.Loop);
    VERIFY_IS_TRUE(setup.Events == std::vector<ClipEvent>{ Wide(0, 0x40C90001, 0x23000405u) });

    // Same channel and time don't make an arbitrary high-resolution CC a 7-bit bank byte.
    constexpr std::string_view separate = R"xml(<Project version="1.0"><Structure><Track contentType="notes" id="t"/></Structure>
<Arrangement><Lanes><Lanes track="t">
<Points unit="normalized"><Target expression="channelController" controller="0" channel="1"/><RealPoint time="0" value="0.12345"/></Points>
<Points unit="normalized"><Target expression="channelController" controller="32" channel="1"/><RealPoint time="0" value="0"/></Points>
<Points unit="normalized"><Target expression="programChange" channel="1"/><RealPoint time="0" value="0"/></Points>
</Lanes></Lanes></Arrangement></Project>)xml";
    auto const original = ImportDawProject(Zip(separate));
    VERIFY_IS_TRUE(original.Status == DawProjectStatus::Read);
    VERIFY_ARE_EQUAL(size_t{ 3 }, original.Tracks.at(0).Lanes.size());
    VERIFY_IS_TRUE(original.Tracks.at(0).Timeline.empty());
}

void DawProjectTests::NoteExpressionsAndPolyPressureComeBackFromARoundTrip()
{
    Clip clip{};
    clip.Id = L"c-x";
    clip.Name = L"Expressive";
    clip.Length = Bar;
    clip.Loop = false;
    clip.Notes = {
        Note{ 0, Beat * 2, 2, 60, 0xC000, 0x8000 },
        Note{ Beat, Beat, 2, 64, 0x9000, 0x8000 },
    };

    // Per-note pitch bend and pan on the first note, timbre on the second, poly pressure on both
    // keys (one MIDI 2.0, one MIDI 1.0), and two messages with no place: an assignable per-note
    // controller, and a bend on a key no note plays.
    clip.Events = {
        Wide(0, 0x40623C00, 0x60000000),
        Wide(0, 0x40023C0A, 0x40000000),
        Wide(Beat / 2, 0x40A23C00, 0xCAFEBABE),
        Wide(Beat, 0x40623C00, 0xA0000000),
        Wide(Beat, 0x4002404A, 0x12345678),
        ClipEvent{ Beat, { 0x20A24040, 0, 0, 0 }, 1 },
        Wide(Beat + Beat / 2, 0x40124005, 1),
        Wide(Beat * 3, 0x40624600, 0x90000000),
    };

    Track track{};
    track.Id = L"t-1";
    track.Name = L"Lead";
    track.Destination.Channel = -1;
    track.Timeline = { Placement{ L"c-x", 0, 0 } };

    Sequence sequence{};
    sequence.Clips = { clip };
    sequence.Tracks = { track };
    NormalizeSequence(sequence);

    auto const exported = ExportDawProject(sequence, ExportText());
    VERIFY_IS_TRUE(exported.Succeeded);
    VERIFY_ARE_EQUAL(size_t{ 2 }, exported.SkippedMessages);
    VERIFY_ARE_EQUAL(size_t{ 0 }, exported.SkippedLanes);

    // The element and attribute names Project.xsd gives. A note's own expression names its
    // channel and key; poly pressure is a lane of the clip for one key.
    auto const xml = Extract(exported.Bytes, L"project.xml");
    VERIFY_IS_TRUE(xml.find("<Target expression=\"transpose\" channel=\"2\" key=\"60\"/>") != std::string::npos);
    VERIFY_IS_TRUE(xml.find("<Target expression=\"pan\" channel=\"2\" key=\"60\"/>") != std::string::npos);
    VERIFY_IS_TRUE(xml.find("<Target expression=\"timbre\" channel=\"2\" key=\"64\"/>") != std::string::npos);
    VERIFY_IS_TRUE(xml.find("<Target expression=\"polyPressure\" channel=\"2\" key=\"60\"/>") != std::string::npos);
    VERIFY_IS_TRUE(xml.find("<Target expression=\"polyPressure\" channel=\"2\" key=\"64\"/>") != std::string::npos);
    VERIFY_IS_TRUE(xml.find("unit=\"semitones\"") != std::string::npos);

    // Pitch in semitones at the default range of 12: a quarter of the way down is 3 semitones.
    VERIFY_IS_TRUE(xml.find("<RealPoint time=\"0.000000\" value=\"-3.0000000000\" interpolation=\"hold\"/>") != std::string::npos);

    // A note holds one timeline: two expressions go in lanes, one goes straight in.
    VERIFY_IS_TRUE(LineAfter(xml, "<Note time=\"0.000000\" duration=\"2.000000\" channel=\"2\" key=\"60\"").starts_with("<Lanes id="));
    VERIFY_IS_TRUE(LineAfter(xml, "<Note time=\"1.000000\" duration=\"1.000000\" channel=\"2\" key=\"64\"").starts_with("<Points id="));

    for (auto const& expression : ValuesOf(xml, "expression"))
    {
        VERIFY_IS_TRUE(std::find(std::begin(SchemaExpressions), std::end(SchemaExpressions), expression) != std::end(SchemaExpressions));
    }

    for (auto const& unit : ValuesOf(xml, "unit"))
    {
        VERIFY_IS_TRUE(std::find(std::begin(SchemaUnits), std::end(SchemaUnits), unit) != std::end(SchemaUnits));
    }

    // Everything but the two comes back exactly, the MIDI 1.0 poly pressure as MIDI 2.0.
    auto const project = ImportDawProject(exported.Bytes);
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(project.Status));
    VERIFY_ARE_EQUAL(size_t{ 0 }, project.LeftOut.NoteExpressions);
    VERIFY_ARE_EQUAL(size_t{ 0 }, project.LeftOut.OtherAutomation);
    VERIFY_ARE_EQUAL(size_t{ 1 }, project.Clips.size());

    auto const& imported = project.Clips[0];
    VerifySameNotes(clip.Notes, imported.Notes);
    VERIFY_IS_TRUE(imported.Lanes.empty());

    auto expected = std::vector<ClipEvent>{ clip.Events.begin(), clip.Events.begin() + 5 };
    expected.push_back(Wide(Beat, 0x40A24000, ScaleUp(0x40, 7, 32)));
    VERIFY_IS_TRUE(InOrder(expected) == InOrder(imported.Events));
}

void DawProjectTests::AnotherAppsNoteExpressionsBecomePerNoteMessages()
{
    // A note's pitch rises two octaves over a beat; it has its own gain and pressure.
    // The clip has pressure in percent. The track has its own pressure, played once
    // even though the note clip loops and is placed twice.
    constexpr std::string_view project = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<Project version="1.0">
  <Application name="Example DAW" version="1.0"/>
  <Transport><Tempo unit="bpm" value="120" id="t"/></Transport>
  <Structure>
    <Track contentType="notes" id="k" name="Keys"><Channel role="regular" id="kc"/></Track>
  </Structure>
  <Arrangement id="a">
    <Lanes timeUnit="beats" id="l">
      <Lanes track="k" id="kl">
        <Points id="tp" unit="normalized">
          <Target expression="polyPressure" channel="0" key="60"/>
          <RealPoint time="0" value="1"/>
        </Points>
        <Clips id="cs">
          <Clip time="0" duration="8" loopStart="0" loopEnd="4">
            <Lanes id="cl">
              <Notes id="n">
                <Note time="1" duration="2" channel="3" key="60" vel="0.5">
                  <Lanes id="nl">
                    <Points id="p1" unit="semitones">
                      <Target expression="transpose"/>
                      <RealPoint time="0" value="0" interpolation="linear"/>
                      <RealPoint time="1" value="24" interpolation="hold"/>
                    </Points>
                    <Points id="p2" unit="normalized">
                      <Target expression="pressure"/>
                      <RealPoint time="0.5" value="0.75" interpolation="hold"/>
                    </Points>
                    <Points id="p3" unit="normalized">
                      <Target expression="gain"/>
                      <RealPoint time="0" value="0.5"/>
                    </Points>
                  </Lanes>
                </Note>
              </Notes>
              <Points id="pp" unit="percent">
                <Target expression="polyPressure" channel="3" key="62"/>
                <RealPoint time="2" value="50" interpolation="hold"/>
              </Points>
            </Lanes>
          </Clip>
          <Clip time="8" duration="4" loopStart="0" loopEnd="4" reference="cl"/>
        </Clips>
      </Lanes>
    </Lanes>
  </Arrangement>
</Project>
)xml";

    auto const imported = ImportDawProject(Zip(project));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(imported.Status));
    VERIFY_ARE_EQUAL(size_t{ 0 }, imported.LeftOut.NoteExpressions);
    VERIFY_ARE_EQUAL(size_t{ 0 }, imported.LeftOut.OtherAutomation);
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.Clips.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Tracks.size());

    auto const& placements = imported.Tracks[0].Timeline;
    VERIFY_ARE_EQUAL(size_t{ 3 }, placements.size());
    VERIFY_IS_TRUE(placements[0].ClipId == placements[2].ClipId);
    auto const& events = ClipOf(imported, placements[0].ClipId).Events;
    auto const& trackPressure = ClipOf(imported, placements[1].ClipId);
    VERIFY_IS_FALSE(trackPressure.Loop);
    VERIFY_ARE_EQUAL(int64_t{ 0 }, placements[1].Tick);
    VERIFY_ARE_EQUAL(Beat * 8, placements[2].Tick);
    VERIFY_ARE_EQUAL(int64_t{ 1 }, trackPressure.Length);
    VERIFY_IS_TRUE(trackPressure.Events == std::vector<ClipEvent>{ Wide(0, 0x40A03C00, 0xFFFFFFFF) });

    // The range, two octaves, at the start; the climb in steps of a 32nd of a beat; the pressure
    // half a beat in; and the clip's poly pressure on its own key.
    VERIFY_ARE_EQUAL(size_t{ 37 }, events.size());
    VERIFY_IS_TRUE(PerNoteBendRange(0, 3, 24.0) == events[0]);
    VERIFY_IS_TRUE(std::find(events.begin(), events.end(), Wide(Beat, 0x40633C00, 0x80000000)) != events.end());
    VERIFY_IS_TRUE(std::find(events.begin(), events.end(), Wide(Beat, 0x40033C07, 0x80000000)) != events.end());
    VERIFY_IS_TRUE(std::find(events.begin(), events.end(), Wide(Beat + Beat / 2, 0x40633C00, BendValue(12.0, 24.0))) != events.end());
    VERIFY_IS_TRUE(std::find(events.begin(), events.end(), Wide(Beat * 2, 0x40633C00, 0xFFFFFFFF)) != events.end());
    VERIFY_IS_TRUE(std::find(events.begin(), events.end(), Wide(Beat + Beat / 2, 0x40A33C00, 0xBFFFFFFF)) != events.end());
    VERIFY_IS_TRUE(std::find(events.begin(), events.end(), Wide(Beat * 2, 0x40A33E00, 0x80000000)) != events.end());
}

void DawProjectTests::FormantAndGainAboveUnitySurviveSongSaveAndDawProjectExport()
{
    constexpr std::string_view xml = R"xml(<Project version="1.0">
<Structure><Track contentType="notes" id="t" name="Voice"/></Structure>
<Arrangement><Lanes><Clips track="t"><Clip time="0" duration="4"><Notes>
<Note time="1" duration="2" key="62" channel="1"><Lanes>
<Points unit="hertz"><Target expression="formant"/><RealPoint time="0.5" value="500" interpolation="linear"/><RealPoint time="1" value="1200"/></Points>
<Points unit="decibel"><Target expression="gain"/><RealPoint time="0" value="6"/></Points>
<Points unit="percent"><Target expression="gain"/><RealPoint time="0" value="25"/></Points>
</Lanes></Note></Notes></Clip></Clips></Lanes></Arrangement></Project>)xml";
    auto imported = ImportDawProject(Zip(xml));
    VERIFY_IS_TRUE(imported.Status == DawProjectStatus::Read);
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.StoredSilentExpressions);
    VERIFY_ARE_EQUAL(size_t{ 0 }, imported.LeftOut.NoteExpressions);
    Sequence song{};
    song.Clips = std::move(imported.Clips);
    song.Tracks = std::move(imported.Tracks);
    VERIFY_ARE_EQUAL(StoredNoteCurvesFileVersion, FileVersionToWrite(song));
    auto const json = WriteSequenceJson(song);
    Sequence reopened{};
    VERIFY_IS_TRUE(ReadSequenceJson(json, reopened).Succeeded());
    VERIFY_IS_TRUE(reopened.Clips.front().Notes == song.Clips.front().Notes);
    auto const exported = ExportDawProject(reopened, ExportText());
    VERIFY_IS_TRUE(exported.Succeeded);
    auto const back = ImportDawProject(exported.Bytes);
    VERIFY_IS_TRUE(back.Status == DawProjectStatus::Read);
    auto const& clip = back.Clips.at(0);
    VERIFY_IS_TRUE(clip.Events == std::vector<ClipEvent>{ Wide(Beat, 0x40013E07, 0x40000000) });
    auto const& data = clip.Notes.at(0).StoredCurves.Data;
    VERIFY_IS_NOT_NULL(data.get());
    if (!data) { return; }
    auto const& curves = *data;
    VERIFY_ARE_EQUAL(size_t{ 2 }, curves.size());
    VERIFY_IS_TRUE(!curves[0].Gain && curves[0].Unit == L"hertz");
    VERIFY_IS_TRUE((curves[0].Points == std::vector<StoredCurvePoint>{ { Beat / 2, 500.0, false }, { Beat, 1200.0, true } }));
    VERIFY_IS_TRUE(curves[1].Gain && curves[1].Unit == L"decibel" && curves[1].Points.at(0).Value == 6.0);
}

void DawProjectTests::TrackPressureKeepsItsKeysAndArrangementTimes()
{
    constexpr std::string_view project = R"xml(<Project version="1.0">
  <Application name="Example DAW" version="1.0"/>
  <Transport><Tempo unit="bpm" value="120" id="tempo"/></Transport>
  <Structure>
    <Track contentType="notes" id="keys" name="Keys"/>
    <Track contentType="notes" id="other" name="Other"/>
  </Structure>
  <Arrangement id="a">
    <Lanes timeUnit="seconds">
      <Lanes track="keys">
        <Points unit="percent"><Target expression="polyPressure" channel="15" key="127"/>
          <RealPoint time="1.5" value="50"/><RealPoint time="2" value="100"/>
        </Points>
        <Points unit="normalized"><Target expression="polyPressure" channel="0" key="0"/>
          <RealPoint time="1" value="0.25"/>
        </Points>
      </Lanes>
      <Lanes track="other">
        <Points unit="normalized"><Target expression="polyPressure" channel="0"/><RealPoint time="0" value="1"/></Points>
        <Points unit="normalized"><Target expression="polyPressure" key="60"/><RealPoint time="0" value="1"/></Points>
        <Points unit="semitones"><Target expression="polyPressure" channel="0" key="60"/><RealPoint time="0" value="1"/></Points>
        <Points unit="normalized"><Target expression="polyPressure" channel="0" key="60"/><BoolPoint time="0" value="true"/></Points>
      </Lanes>
    </Lanes>
  </Arrangement>
</Project>)xml";

    auto const imported = ImportDawProject(Zip(project));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(imported.Status));
    VERIFY_ARE_EQUAL(size_t{ 4 }, imported.LeftOut.OtherAutomation);
    VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Clips.size());
    VERIFY_ARE_EQUAL(size_t{ 2 }, imported.Tracks.size());
    VERIFY_IS_TRUE(imported.Tracks[1].Timeline.empty());
    VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Tracks[0].Timeline.size());
    auto const& placement = imported.Tracks[0].Timeline.front();
    auto const& pressure = ClipOf(imported, placement.ClipId);
    VERIFY_ARE_EQUAL(Beat * 2, placement.Tick);
    VERIFY_ARE_EQUAL(Beat * 2 + 1, pressure.Length);
    VERIFY_IS_TRUE(pressure.Notes.empty());
    VERIFY_IS_FALSE(pressure.Loop);
    auto const expected = std::vector<ClipEvent>{ Wide(0, 0x40A00000, 0x40000000),
        Wide(Beat, 0x40AF7F00, 0x80000000), Wide(Beat * 2, 0x40AF7F00, 0xFFFFFFFF) };
    VERIFY_IS_TRUE(expected == pressure.Events);
}

void DawProjectTests::APointThatDoesntSayHowItMovesOnHolds()
{
    // Only a real number's point can say it moves on in a straight line, and the format says one
    // that doesn't holds. The controller holds, then falls in a line from the point that says so.
    // The programs and the note's timbre step.
    constexpr std::string_view project = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<Project version="1.0">
  <Application name="Example DAW" version="1.0"/>
  <Transport><Tempo unit="bpm" value="120" id="t"/></Transport>
  <Structure>
    <Track contentType="notes" id="k" name="Keys"><Channel role="regular" id="kc"/></Track>
  </Structure>
  <Arrangement id="a">
    <Lanes timeUnit="beats" id="l">
      <Lanes track="k" id="kl">
        <Points id="cc" unit="normalized">
          <Target expression="channelController" channel="0" controller="1"/>
          <RealPoint time="0" value="0"/>
          <RealPoint time="4" value="1" interpolation="linear"/>
          <RealPoint time="8" value="0.5"/>
        </Points>
        <Points id="pc">
          <Target expression="programChange" channel="0"/>
          <IntegerPoint time="0" value="5"/>
          <IntegerPoint time="4" value="9"/>
        </Points>
        <Clips id="cs">
          <Clip time="0" duration="4" playStart="0">
            <Notes id="n">
              <Note time="1" duration="2" channel="3" key="60" vel="0.5">
                <Points id="p" unit="normalized">
                  <Target expression="timbre"/>
                  <RealPoint time="0" value="0"/>
                  <RealPoint time="1" value="1"/>
                </Points>
              </Note>
            </Notes>
          </Clip>
        </Clips>
      </Lanes>
    </Lanes>
  </Arrangement>
</Project>
)xml";

    // Stored first, so a fault in the XML shows apart from one in the deflate code.
    for (auto const compression : { midiapp::ZipCompression::Store, midiapp::ZipCompression::Deflate })
    {
        Log::Comment(compression == midiapp::ZipCompression::Store ? L"Stored" : L"Deflated");

        auto const file = Zip(project, {}, compression);
        VERIFY_IS_TRUE(Extract(file, L"project.xml") == std::string{ project });
        auto const imported = ImportDawProject(file);
        VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(imported.Status));
        VERIFY_ARE_EQUAL(size_t{ 0 }, imported.LeftOut.NoteExpressions);
        VERIFY_ARE_EQUAL(size_t{ 0 }, imported.LeftOut.OtherAutomation);
        VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Tracks.size());

        auto const& lanes = imported.Tracks[0].Lanes;
        VERIFY_ARE_EQUAL(size_t{ 2 }, lanes.size());

        VERIFY_ARE_EQUAL(static_cast<int>(LaneTarget::Controller), static_cast<int>(lanes[0].Target));
        VERIFY_ARE_EQUAL(size_t{ 3 }, lanes[0].Points.size());
        VERIFY_ARE_EQUAL(int64_t{ 0 }, lanes[0].Points[0].Tick);
        VERIFY_IS_TRUE(lanes[0].Points[0].Hold);
        VERIFY_ARE_EQUAL(Beat * 4, lanes[0].Points[1].Tick);
        VERIFY_IS_FALSE(lanes[0].Points[1].Hold);
        VERIFY_ARE_EQUAL(Beat * 8, lanes[0].Points[2].Tick);
        VERIFY_IS_TRUE(lanes[0].Points[2].Hold);

        VERIFY_ARE_EQUAL(static_cast<int>(LaneTarget::Program), static_cast<int>(lanes[1].Target));
        VERIFY_ARE_EQUAL(size_t{ 2 }, lanes[1].Points.size());
        VERIFY_IS_TRUE(lanes[1].Points[0].Hold);
        VERIFY_IS_TRUE(lanes[1].Points[1].Hold);

        // Timbre at nothing from the note's start, and at full a beat later, with no steps between.
        VERIFY_ARE_EQUAL(size_t{ 1 }, imported.Clips.size());

        auto const expected = std::vector<ClipEvent>{ Wide(Beat, 0x40033C4A, 0), Wide(Beat * 2, 0x40033C4A, 0xFFFFFFFF) };
        VERIFY_IS_TRUE(expected == InOrder(imported.Clips[0].Events));
    }
}

namespace
{
    // A project with one note whose expressions are in lanes nested this deep. The outermost lanes
    // count time in seconds. The second has the note's timbre, and the deepest has its pressure.
    std::vector<uint8_t> NoteInLanes(_In_ int depth, _In_ midiapp::ZipCompression compression)
    {
        std::string lanes{};

        for (int i = 0; i < depth; ++i)
        {
            lanes += i == 0 ? "<Lanes timeUnit=\"seconds\">" : "<Lanes>";

            if (i == 1)
            {
                lanes += "<Points unit=\"normalized\"><Target expression=\"timbre\"/><RealPoint time=\"0.5\" value=\"1\"/></Points>";
            }
        }

        lanes += "<Points unit=\"normalized\"><Target expression=\"pressure\"/><RealPoint time=\"0\" value=\"0.75\"/></Points>";

        for (int i = 0; i < depth; ++i)
        {
            lanes += "</Lanes>";
        }

        auto const project = std::string{ R"xml(<?xml version="1.0" encoding="UTF-8"?>
<Project version="1.0">
  <Application name="Example DAW" version="1.0"/>
  <Transport><Tempo unit="bpm" value="120" id="t"/></Transport>
  <Structure>
    <Track contentType="notes" id="k" name="Keys"><Channel role="regular" id="kc"/></Track>
  </Structure>
  <Arrangement id="a">
    <Lanes timeUnit="beats" id="l">
      <Lanes track="k" id="kl">
        <Clips id="cs">
          <Clip time="0" duration="4" playStart="0">
            <Notes id="n">
              <Note time="0" duration="2" channel="1" key="64" vel="0.5">)xml" } + lanes + R"xml(</Note>
            </Notes>
          </Clip>
        </Clips>
      </Lanes>
    </Lanes>
  </Arrangement>
</Project>
)xml";
        auto file = Zip(project, {}, compression);
        VERIFY_IS_TRUE(Extract(file, L"project.xml") == project);
        return file;
    }
}

void DawProjectTests::LanesInsideANotesLanesAreRead()
{
    // Half a second at 120 is a beat into the note.
    auto const timbre = Wide(Beat, 0x4001404A, 0xFFFFFFFF);
    auto const pressure = Wide(0, 0x40A14000, 0xBFFFFFFF);

    // Stored first, so a fault in the XML shows apart from one in the deflate code.
    for (auto const compression : { midiapp::ZipCompression::Store, midiapp::ZipCompression::Deflate })
    {
        Log::Comment(compression == midiapp::ZipCompression::Store ? L"Stored" : L"Deflated");

        // Three deep: both come in.
        auto const shallow = ImportDawProject(NoteInLanes(3, compression));
        VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(shallow.Status));
        VERIFY_ARE_EQUAL(size_t{ 0 }, shallow.LeftOut.NoteExpressions);
        VERIFY_ARE_EQUAL(size_t{ 1 }, shallow.Clips.size());
        VERIFY_IS_TRUE(InOrder({ pressure, timbre }) == InOrder(shallow.Clips[0].Events));

        // Deeper than content nests anywhere else: the note and its timbre come in, and the lanes
        // past that depth are counted once as left out.
        auto const deep = ImportDawProject(NoteInLanes(60, compression));
        VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(deep.Status));
        VERIFY_ARE_EQUAL(size_t{ 1 }, deep.LeftOut.NoteExpressions);
        VERIFY_ARE_EQUAL(size_t{ 1 }, deep.Clips.size());
        VERIFY_ARE_EQUAL(size_t{ 1 }, deep.Clips[0].Notes.size());
        VERIFY_IS_TRUE(std::vector<ClipEvent>{ timbre } == deep.Clips[0].Events);

        // Deeper than any real project: the file isn't read.
        VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Damaged), static_cast<int>(ImportDawProject(NoteInLanes(100, compression)).Status));
    }
}

void DawProjectTests::JunkIsRefused()
{
    auto const status = [](std::vector<uint8_t> const& bytes) { return static_cast<int>(ImportDawProject(bytes).Status); };

    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::NotAProject), status({}));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::NotAProject), status(Bytes("not a zip at all")));

    // A zip without a project in it.
    std::vector<midiapp::ZipEntry> entries{};
    entries.push_back(midiapp::ZipEntry{ L"readme.txt", Bytes("hello") });
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::NotAProject), status(midiapp::BuildZip(entries, midiapp::ZipCompression::Store)));

    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::NotAProject), status(Zip("<?xml version=\"1.0\"?><Other/>")));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Damaged), status(Zip("this is not XML")));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Damaged), status(Zip("<?xml version=\"1.0\"?><Project version=\"1.0\"><Structure>")));

    // A DTD could expand entities without end, so a file with one isn't read.
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Damaged), status(Zip(
        "<?xml version=\"1.0\"?><!DOCTYPE Project [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;&a;&a;&a;&a;&a;\">]>"
        "<Project version=\"1.0\"><Application name=\"&b;\" version=\"1\"/></Project>")));

    // Deeper than any real project.
    std::string deep{ "<?xml version=\"1.0\"?><Project version=\"1.0\">" };

    for (int i = 0; i < 200; ++i)
    {
        deep += "<Lanes>";
    }

    for (int i = 0; i < 200; ++i)
    {
        deep += "</Lanes>";
    }

    deep += "</Project>";
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Damaged), status(Zip(deep)));

    // Half a file.
    auto whole = ExportDawProject(testdata::SampleSequence(), ExportText()).Bytes;
    whole.resize(whole.size() / 2);
    VERIFY_ARE_NOT_EQUAL(static_cast<int>(DawProjectStatus::Read), status(whole));

    // A project with nothing in it is still a project.
    auto const empty = ImportDawProject(Zip("<?xml version=\"1.0\"?><Project version=\"1.0\"><Application name=\"x\" version=\"1\"/></Project>"));
    VERIFY_ARE_EQUAL(static_cast<int>(DawProjectStatus::Read), static_cast<int>(empty.Status));
    VERIFY_IS_TRUE(empty.Tracks.empty());
    VERIFY_ARE_EQUAL(size_t{ 1 }, empty.Tempo.size());
    VERIFY_ARE_EQUAL(120.0, empty.Tempo[0].BeatsPerMinute);
}
