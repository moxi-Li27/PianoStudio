#include <gtest/gtest.h>
#include "miniz.h"
#include "song_library.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace piano;

namespace {

std::filesystem::path tempTestDir() {
    auto p = std::filesystem::temp_directory_path() / "pianostudio_tests_songlib";
    std::filesystem::create_directories(p);
    return p;
}

void writeBE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void writeBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void writeVLQ(std::vector<uint8_t>& out, uint32_t v) {
    uint8_t buf[5];
    int n = 0;
    buf[n++] = static_cast<uint8_t>(v & 0x7F);
    while ((v >>= 7) > 0) {
        buf[n++] = static_cast<uint8_t>((v & 0x7F) | 0x80);
    }
    for (int i = n - 1; i >= 0; --i) out.push_back(buf[i]);
}

// Builds a synthetic 2-track Standard MIDI with Tempo, 3/4 TimeSig, G Major KeySig (+1), Pedal CC64 & Triplets
std::filesystem::path writeSyntheticMidiFixture(const std::filesystem::path& path) {
    std::vector<uint8_t> trk0;
    // Tempo 120 BPM (500000 us/beat)
    writeVLQ(trk0, 0); trk0.insert(trk0.end(), {0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20});
    // Time sig 3/4
    writeVLQ(trk0, 0); trk0.insert(trk0.end(), {0xFF, 0x58, 0x04, 0x03, 0x02, 24, 8});
    // Key sig: +1 sharp (G Major)
    writeVLQ(trk0, 0); trk0.insert(trk0.end(), {0xFF, 0x59, 0x02, 0x01, 0x00});
    // Track name: "Right Hand"
    std::string n0 = "Right Hand";
    writeVLQ(trk0, 0); trk0.push_back(0xFF); trk0.push_back(0x03); writeVLQ(trk0, static_cast<uint32_t>(n0.size()));
    trk0.insert(trk0.end(), n0.begin(), n0.end());
    // Triplet (3 notes in 1 beat = 160 ticks each @ 480 TPQ): G4, A4, B4
    const uint8_t tri[3] = {67, 69, 71};
    for (uint8_t m : tri) {
        writeVLQ(trk0, 0);   trk0.insert(trk0.end(), {0x90, m, 92});
        writeVLQ(trk0, 160); trk0.insert(trk0.end(), {0x80, m, 0});
    }
    // End of track
    writeVLQ(trk0, 0); trk0.insert(trk0.end(), {0xFF, 0x2F, 0x00});

    std::vector<uint8_t> trk1;
    // Sustain pedal CC64 down + Bass G3 dotted half (3 beats = 1440 ticks) + pedal up
    writeVLQ(trk1, 0);    trk1.insert(trk1.end(), {0xB0, 64, 127});
    writeVLQ(trk1, 0);    trk1.insert(trk1.end(), {0x90, 55, 76});
    writeVLQ(trk1, 1440); trk1.insert(trk1.end(), {0x80, 55, 0});
    writeVLQ(trk1, 0);    trk1.insert(trk1.end(), {0xB0, 64, 0});
    writeVLQ(trk1, 0);    trk1.insert(trk1.end(), {0xFF, 0x2F, 0x00});

    std::vector<uint8_t> file;
    file.insert(file.end(), {'M','T','h','d'});
    writeBE32(file, 6);
    writeBE16(file, 1);   // format 1
    writeBE16(file, 2);   // 2 tracks
    writeBE16(file, 480); // 480 TPQ

    file.insert(file.end(), {'M','T','r','k'});
    writeBE32(file, static_cast<uint32_t>(trk0.size()));
    file.insert(file.end(), trk0.begin(), trk0.end());

    file.insert(file.end(), {'M','T','r','k'});
    writeBE32(file, static_cast<uint32_t>(trk1.size()));
    file.insert(file.end(), trk1.begin(), trk1.end());

    std::ofstream ofs(path, std::ios::binary);
    ofs.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    return path;
}

std::string buildComplexMusicXmlText() {
    // Multi-voice (<backup>), key sig (-1 = F Major), time sig change (4/4 -> 3/4),
    // triplets (divisions=12 -> 4 divs per triplet 8th), cross-barline tie, repeats,
    // Volta 1. & 2., dynamics (mf, p), fingerings
    return R"(<?xml version="1.0" encoding="UTF-8"?>
<score-partwise version="4.0">
  <work><work-title>Complex Regression Etude</work-title></work>
  <part-list><score-part id="P1"><part-name>Piano</part-name></score-part></part-list>
  <part id="P1">
    <measure number="1">
      <barline location="left"><repeat direction="forward"/></barline>
      <attributes>
        <divisions>12</divisions>
        <key><fifths>-1</fifths></key>
        <time><beats>4</beats><beat-type>4</beat-type></time>
        <staves>2</staves>
      </attributes>
      <direction><sound tempo="108"/><direction-type><dynamics><mf/></dynamics></direction-type></direction>
      <note><pitch><step>F</step><octave>4</octave></pitch><duration>4</duration><staff>1</staff><notations><technical><fingering>1</fingering></technical></notations></note>
      <note><pitch><step>A</step><octave>4</octave></pitch><duration>4</duration><staff>1</staff></note>
      <note><pitch><step>C</step><octave>5</octave></pitch><duration>4</duration><staff>1</staff></note>
      <note><pitch><step>B</step><alter>-1</alter><octave>4</octave></pitch><duration>36</duration><tie type="start"/><staff>1</staff></note>
      <backup><duration>48</duration></backup>
      <note><pitch><step>F</step><octave>3</octave></pitch><duration>48</duration><staff>2</staff></note>
    </measure>
    <measure number="2">
      <barline location="left"><ending number="1" type="start"/></barline>
      <attributes><time><beats>3</beats><beat-type>4</beat-type></time></attributes>
      <direction><direction-type><dynamics><p/></dynamics></direction-type></direction>
      <note><pitch><step>B</step><alter>-1</alter><octave>4</octave></pitch><duration>12</duration><tie type="stop"/><staff>1</staff></note>
      <note><pitch><step>A</step><octave>4</octave></pitch><duration>24</duration><staff>1</staff></note>
      <backup><duration>36</duration></backup>
      <note><pitch><step>C</step><octave>3</octave></pitch><duration>36</duration><staff>2</staff></note>
      <barline location="right"><ending number="1" type="stop"/><repeat direction="backward"/></barline>
    </measure>
    <measure number="3">
      <barline location="left"><ending number="2" type="start"/></barline>
      <note><pitch><step>F</step><octave>4</octave></pitch><duration>36</duration><staff>1</staff></note>
      <backup><duration>36</duration></backup>
      <note><pitch><step>F</step><octave>3</octave></pitch><duration>36</duration><staff>2</staff></note>
      <barline location="right"><ending number="2" type="stop"/></barline>
    </measure>
  </part>
</score-partwise>)";
}

} // namespace

TEST(SongLibraryTest, BuiltInCurriculumIntegrity) {
    SongLibrary lib;
    auto dir = tempTestDir();
    lib.reload((dir / "empty_songs").wstring(), (dir / "test_progress.txt").wstring());
    ASSERT_GE(lib.songs().size(), 15u);

    for (const auto& s : lib.songs()) {
        EXPECT_FALSE(s.id.empty());
        EXPECT_FALSE(s.title.empty());
        EXPECT_FALSE(s.notes.empty());
        EXPECT_GT(s.defaultBpm, 20);
        EXPECT_GT(s.totalBeats, 0.0);

        double prevBeat = -1.0;
        for (const auto& n : s.notes) {
            EXPECT_GE(n.midiNote, 21);
            EXPECT_LE(n.midiNote, 108);
            EXPECT_GT(n.durationBeat, 0.0);
            EXPECT_GE(n.startBeat, prevBeat - 1e-6);
            prevBeat = n.startBeat;
        }
    }
}

TEST(SongLibraryTest, ExternalMidiKeySigTimeSigAndTriplets) {
    auto midPath = writeSyntheticMidiFixture(tempTestDir() / "fixture_triplet_g_maj.mid");

    SongLibrary lib;
    SongData song{};
    std::wstring err;
    ASSERT_TRUE(lib.loadExternalMidi(midPath.wstring(), song, err)) << "Error loading MIDI";

    EXPECT_EQ(song.defaultBpm, 120);
    EXPECT_EQ(song.beatsPerBar, 3);
    EXPECT_EQ(song.beatUnit, 4);
    EXPECT_EQ(song.keyFifths, 1); // G Major (+1)
    ASSERT_EQ(song.notes.size(), 4u);

    // Verify bass note on left hand (hand==1) and treble triplets on right hand (hand==0)
    int lhCount = 0, rhCount = 0;
    for (const auto& n : song.notes) {
        if (n.hand == 1) lhCount++;
        else rhCount++;
    }
    EXPECT_EQ(lhCount, 1);
    EXPECT_EQ(rhCount, 3);
}

TEST(SongLibraryTest, ComplexMusicXmlAndCompressedMxlRegression) {
    auto dir = tempTestDir();
    std::string xml = buildComplexMusicXmlText();
    auto xmlPath = dir / "complex_etude.musicxml";
    {
        std::ofstream ofs(xmlPath, std::ios::binary);
        ofs.write(xml.data(), static_cast<std::streamsize>(xml.size()));
    }

    // Also pack into a real compressed .mxl ZIP via miniz (with META-INF/container.xml)
    auto mxlPath = dir / "complex_etude.mxl";
    std::filesystem::remove(mxlPath);
    mz_zip_archive zip{};
    ASSERT_TRUE(mz_zip_writer_init_file(&zip, mxlPath.string().c_str(), 0));
    std::string containerXml = R"(<container><rootfiles><rootfile full-path="score.xml"/></rootfiles></container>)";
    ASSERT_TRUE(mz_zip_writer_add_mem(&zip, "META-INF/container.xml", containerXml.data(), containerXml.size(), MZ_DEFAULT_COMPRESSION));
    ASSERT_TRUE(mz_zip_writer_add_mem(&zip, "score.xml", xml.data(), xml.size(), MZ_DEFAULT_COMPRESSION));
    ASSERT_TRUE(mz_zip_writer_finalize_archive(&zip));
    ASSERT_TRUE(mz_zip_writer_end(&zip));

    SongLibrary lib;
    for (const auto& p : { xmlPath, mxlPath }) {
        SongData song{};
        std::wstring err;
        ASSERT_TRUE(lib.loadExternalScore(p.wstring(), song, err));
        EXPECT_EQ(song.defaultBpm, 108);
        EXPECT_EQ(song.keyFifths, -1); // F Major (1 flat)
        ASSERT_EQ(song.repeats.size(), 1u);
        EXPECT_EQ(song.repeats[0].startMeasure, 0);
        EXPECT_EQ(song.repeats[0].endMeasure, 1);
        EXPECT_EQ(song.repeats[0].volta1Start, 1);
        EXPECT_EQ(song.repeats[0].volta2Start, 2);

        ASSERT_GE(song.dynamics.size(), 2u);
        EXPECT_EQ(song.dynamics[0].text, L"mf");
        EXPECT_EQ(song.dynamics[1].text, L"p");

        // Verify cross-barline tied Bb4 (MIDI 70) merged duration > 3.5 beats
        bool foundTiedBb4 = false;
        for (const auto& n : song.notes) {
            if (n.midiNote == 70 && n.hand == 0 && n.durationBeat > 3.5) {
                foundTiedBb4 = true;
            }
        }
        EXPECT_TRUE(foundTiedBb4);
    }
}

TEST(SongLibraryTest, MalformedInputsFailGracefully) {
    auto badPath = tempTestDir() / "corrupt.mxl";
    {
        std::ofstream ofs(badPath, std::ios::binary);
        ofs << "PK\x03\x04NOT_A_REAL_ZIP_PAYLOAD";
    }
    SongLibrary lib;
    SongData song{};
    std::wstring err;
    EXPECT_FALSE(lib.loadExternalScore(badPath.wstring(), song, err));
    EXPECT_FALSE(err.empty());

    EXPECT_FALSE(lib.loadExternalMidi((tempTestDir() / "does_not_exist.mid").wstring(), song, err));
}
