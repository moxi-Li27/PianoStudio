#include "song_library.h"
#include "song_utils.h"

#include "miniz.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace piano {

namespace {
std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}
} // namespace

bool SongLibrary::loadExternalMusicXml(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const {
    std::ifstream ifs{ std::filesystem::path(filePath), std::ios::binary };
    if (!ifs.is_open()) {
        outError = L"无法打开 MusicXML 乐谱文件";
        return false;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (raw.size() < 16) {
        outError = L"MusicXML 文件内容为空或已损坏";
        return false;
    }

    std::string xml;
    // Detect ZIP-compressed .mxl (PK\x03\x04)
    if (raw[0] == 'P' && raw[1] == 'K' && raw[2] == 0x03 && raw[3] == 0x04) {
        mz_zip_archive zip{};
        if (!mz_zip_reader_init_mem(&zip, raw.data(), raw.size(), 0)) {
            outError = L"无法解析 .mxl 压缩包结构";
            return false;
        }
        std::string bestXml;
        mz_uint numFiles = mz_zip_reader_get_num_files(&zip);
        for (mz_uint idx = 0; idx < numFiles; ++idx) {
            mz_zip_archive_file_stat st{};
            if (!mz_zip_reader_file_stat(&zip, idx, &st) || st.m_is_directory) continue;
            std::string lowName = toLowerAscii(st.m_filename);
            if (lowName.find("meta-inf/") != std::string::npos) continue;
            if (lowName.size() < 4) continue;
            bool isXmlEntry = (lowName.rfind(".xml") == lowName.size() - 4) ||
                              (lowName.size() >= 9 && lowName.rfind(".musicxml") == lowName.size() - 9);
            if (!isXmlEntry) continue;

            size_t uncompSize = 0;
            void* extracted = mz_zip_reader_extract_to_heap(&zip, idx, &uncompSize, 0);
            if (extracted) {
                if (uncompSize > bestXml.size()) {
                    bestXml.assign(static_cast<const char*>(extracted), uncompSize);
                }
                mz_free(extracted);
            }
        }
        mz_zip_reader_end(&zip);
        if (bestXml.empty()) {
            outError = L".mxl 压缩包中未找到主乐谱 XML";
            return false;
        }
        xml = std::move(bestXml);
    } else {
        xml.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    }

    auto extractTagText = [](const std::string& block, const char* tag) -> std::string {
        std::string open = std::string("<") + tag;
        size_t s = block.find(open);
        while (s != std::string::npos) {
            char nextCh = (s + open.size() < block.size()) ? block[s + open.size()] : '\0';
            if (nextCh == '>' || nextCh == ' ' || nextCh == '\t' || nextCh == '\r' || nextCh == '\n') {
                size_t gt = block.find('>', s + open.size());
                if (gt == std::string::npos) return {};
                std::string close = std::string("</") + tag + ">";
                size_t e = block.find(close, gt + 1);
                if (e == std::string::npos) return {};
                return block.substr(gt + 1, e - gt - 1);
            }
            s = block.find(open, s + 1);
        }
        return {};
    };

    auto parseIntSafe = [](const std::string& s, int defVal) -> int {
        try { return s.empty() ? defVal : std::stoi(s); } catch (...) { return defVal; }
    };

    int divisions = 1;
    int detectedBpm = 92;
    int detectedBpb = 4;
    int detectedUnit = 4;
    int detectedFifths = 0;

    // Extract optional <sound tempo="..."/>
    {
        size_t ts = xml.find("tempo=\"");
        if (ts != std::string::npos) {
            size_t te = xml.find('"', ts + 7);
            if (te != std::string::npos) {
                try {
                    detectedBpm = std::clamp(static_cast<int>(std::round(std::stod(xml.substr(ts + 7, te - ts - 7)))), 30, 240);
                } catch (...) {}
            }
        }
    }

    // Parse all <part> elements (handles single grand-staff piano part AND multi-part MusicXML scores)
    std::vector<std::pair<size_t, size_t>> partRanges;
    size_t scanPos = 0;
    while (scanPos < xml.size()) {
        size_t ps1 = xml.find("<part ", scanPos);
        size_t ps2 = xml.find("<part>", scanPos);
        size_t ps = std::min(ps1, ps2);
        if (ps == std::string::npos) break;
        size_t pe = xml.find("</part>", ps);
        if (pe == std::string::npos) pe = xml.size();
        partRanges.push_back({ ps, pe });
        scanPos = (pe < xml.size()) ? (pe + 7) : xml.size();
    }
    if (partRanges.empty()) {
        outError = L"MusicXML 中未找到 <part> 声部";
        return false;
    }

    std::vector<SongNote> parsedNotes;
    std::vector<RepeatSection> parsedRepeats;
    std::vector<DynamicMark> parsedDynamics;
    std::vector<SongLyric> parsedLyrics;
    std::vector<SongSection> parsedSections;
    double maxSongBeats = 4.0;

    for (size_t partIdx = 0; partIdx < partRanges.size(); ++partIdx) {
        size_t partStart = partRanges[partIdx].first;
        size_t partEnd = partRanges[partIdx].second;
        int partDivisions = 1;
        std::map<std::pair<int, int>, size_t> openTies; // (hand, midi) -> index in parsedNotes
        double measureStartBeat = 0.0;
        int measureIndex = 0;
        int curRepeatStart = 0;
        int curVolta1Start = -1;

        size_t mPos = partStart;
        while (mPos < partEnd) {
            size_t ms = xml.find("<measure", mPos);
            if (ms == std::string::npos || ms >= partEnd) break;
            size_t msGt = xml.find('>', ms);
            if (msGt == std::string::npos || msGt >= partEnd) break;
            size_t me = xml.find("</measure>", msGt);
            if (me == std::string::npos || me > partEnd) break;

            std::string meas = xml.substr(msGt + 1, me - msGt - 1);
            mPos = me + 10;

            // Parse Repeat Barlines & Volta 1./2. Endings only from primary part (avoid duplicates)
            if (partIdx == 0) {
                if (meas.find("repeat direction=\"forward\"") != std::string::npos) {
                    curRepeatStart = measureIndex;
                    curVolta1Start = -1;
                }
                if (meas.find("ending") != std::string::npos && meas.find("type=\"start\"") != std::string::npos) {
                    if (meas.find("number=\"1\"") != std::string::npos) {
                        curVolta1Start = measureIndex;
                    } else if (meas.find("number=\"2\"") != std::string::npos && !parsedRepeats.empty()) {
                        if (parsedRepeats.back().volta2Start < 0 && parsedRepeats.back().endMeasure < measureIndex) {
                            parsedRepeats.back().volta2Start = measureIndex;
                        }
                    }
                }
                if (meas.find("repeat direction=\"backward\"") != std::string::npos) {
                    RepeatSection rep{};
                    rep.startMeasure = curRepeatStart;
                    rep.endMeasure = measureIndex;
                    rep.volta1Start = curVolta1Start;
                    rep.volta2Start = -1;
                    parsedRepeats.push_back(rep);
                    curRepeatStart = measureIndex + 1;
                    curVolta1Start = -1;
                }
            }

            // Parse <attributes> if present
            std::string divStr = extractTagText(meas, "divisions");
            if (!divStr.empty()) partDivisions = std::max(1, parseIntSafe(divStr, partDivisions));
            if (partIdx == 0) {
                std::string fifthStr = extractTagText(meas, "fifths");
                if (!fifthStr.empty()) detectedFifths = std::clamp(parseIntSafe(fifthStr, detectedFifths), -7, 7);
                std::string beatsStr = extractTagText(meas, "beats");
                std::string typeStr  = extractTagText(meas, "beat-type");
                if (!beatsStr.empty() && !typeStr.empty()) {
                    detectedBpb = std::clamp(parseIntSafe(beatsStr, detectedBpb), 1, 12);
                    detectedUnit = std::clamp(parseIntSafe(typeStr, detectedUnit), 1, 16);
                }
            }

            double cursorDiv = 0.0;
            double lastNoteStartDiv = 0.0;
            double maxMeasureDiv = 0.0;

            // Scan <note>, <backup>, <forward>, <direction> in exact document order
            size_t c = 0;
            while (c < meas.size()) {
                size_t nextNote = meas.find("<note", c);
                size_t nextBack = meas.find("<backup", c);
                size_t nextFwd  = meas.find("<forward", c);
                size_t nextDir  = meas.find("<direction", c);
                size_t best = std::min({ nextNote, nextBack, nextFwd, nextDir });
                if (best == std::string::npos) break;

                if (best == nextDir) {
                    size_t endTag = meas.find("</direction>", best);
                    if (endTag == std::string::npos) break;
                    std::string db = meas.substr(best, endTag - best);
                    c = endTag + 12;
                    if (partIdx == 0 && db.find("<dynamics") != std::string::npos) {
                        static const std::pair<const char*, const wchar_t*> kDynTags[] = {
                            {"<ppp", L"ppp"}, {"<fff", L"fff"},
                            {"<pp",  L"pp"},  {"<ff",  L"ff"},
                            {"<mp",  L"mp"},  {"<mf",  L"mf"},
                            {"<p/",  L"p"},   {"<p>",  L"p"},
                            {"<f/",  L"f"},   {"<f>",  L"f"}
                        };
                        for (const auto& kv : kDynTags) {
                            if (db.find(kv.first) != std::string::npos) {
                                double dynBeat = measureStartBeat + (cursorDiv / static_cast<double>(partDivisions));
                                parsedDynamics.push_back({ dynBeat, kv.second });
                                break;
                            }
                        }
                    }
                    if (partIdx == 0) {
                        std::string reh = extractTagText(db, "rehearsal");
                        if (!reh.empty()) {
                            parsedSections.push_back({ measureIndex, utf8ToWide(reh) });
                        } else {
                            std::string words = extractTagText(db, "words");
                            if (!words.empty() && words.size() <= 32) {
                                parsedSections.push_back({ measureIndex, utf8ToWide(words) });
                            }
                        }
                    }
                } else if (best == nextBack) {
                    size_t endTag = meas.find("</backup>", best);
                    if (endTag == std::string::npos) break;
                    int dur = parseIntSafe(extractTagText(meas.substr(best, endTag - best), "duration"), 0);
                    cursorDiv = std::max(0.0, cursorDiv - dur);
                    c = endTag + 9;
                } else if (best == nextFwd) {
                    size_t endTag = meas.find("</forward>", best);
                    if (endTag == std::string::npos) break;
                    int dur = parseIntSafe(extractTagText(meas.substr(best, endTag - best), "duration"), 0);
                    cursorDiv += dur;
                    maxMeasureDiv = std::max(maxMeasureDiv, cursorDiv);
                    c = endTag + 10;
                } else {
                    size_t endTag = meas.find("</note>", best);
                    if (endTag == std::string::npos) break;
                    std::string nb = meas.substr(best, endTag - best);
                    c = endTag + 7;

                    if (nb.find("<grace") != std::string::npos) continue;
                    bool isChord = (nb.find("<chord") != std::string::npos);
                    bool isRest  = (nb.find("<rest") != std::string::npos);
                    int durDiv   = std::max(0, parseIntSafe(extractTagText(nb, "duration"), 0));

                    double startDiv = isChord ? lastNoteStartDiv : cursorDiv;
                    if (!isChord) {
                        lastNoteStartDiv = cursorDiv;
                        cursorDiv += durDiv;
                        maxMeasureDiv = std::max(maxMeasureDiv, cursorDiv);
                    }
                    if (isRest || durDiv == 0) continue;

                    std::string stepStr = extractTagText(nb, "step");
                    if (stepStr.empty()) continue;
                    int oct = parseIntSafe(extractTagText(nb, "octave"), 4);
                    int alter = parseIntSafe(extractTagText(nb, "alter"), 0);
                    int basePc = 0;
                    switch (stepStr[0]) {
                        case 'C': basePc = 0; break;
                        case 'D': basePc = 2; break;
                        case 'E': basePc = 4; break;
                        case 'F': basePc = 5; break;
                        case 'G': basePc = 7; break;
                        case 'A': basePc = 9; break;
                        case 'B': basePc = 11; break;
                        default: continue;
                    }
                    int midi = (oct + 1) * 12 + basePc + alter;
                    if (midi < 21 || midi > 108) continue;

                    int staffNum = parseIntSafe(extractTagText(nb, "staff"), 0);
                    int hand = 0;
                    if (staffNum == 2) hand = 1;
                    else if (staffNum == 1) hand = 0;
                    else if (partRanges.size() >= 2) hand = (partIdx == 0) ? 0 : 1;
                    else hand = (midi < 60 ? 1 : 0);

                    int trackIdx = (partRanges.size() >= 2) ? static_cast<int>(partIdx) : hand;
                    int finger = std::clamp(parseIntSafe(extractTagText(nb, "fingering"), 0), 0, 5);

                    double beatStart = measureStartBeat + (startDiv / static_cast<double>(partDivisions));
                    double beatDur   = static_cast<double>(durDiv) / static_cast<double>(partDivisions);

                    if (nb.find("<lyric") != std::string::npos) {
                        std::string lyrText = extractTagText(nb, "text");
                        if (!lyrText.empty()) {
                            parsedLyrics.push_back({ beatStart, utf8ToWide(lyrText) });
                        }
                    }

                    bool tieStop  = (nb.find("tie type=\"stop\"") != std::string::npos);
                    bool tieStart = (nb.find("tie type=\"start\"") != std::string::npos);

                    auto key = std::make_pair(hand, midi);
                    if (tieStop && openTies.count(key)) {
                        size_t idx = openTies[key];
                        parsedNotes[idx].durationBeat += beatDur;
                        if (!tieStart) openTies.erase(key);
                    } else {
                        SongNote sn{};
                        sn.midiNote = midi;
                        sn.velocity = (hand == 1) ? 76 : 88;
                        sn.startBeat = beatStart;
                        sn.durationBeat = std::max(0.12, beatDur * 0.94);
                        sn.hand = hand;
                        sn.finger = finger;
                        sn.trackIndex = trackIdx;
                        parsedNotes.push_back(sn);
                        if (tieStart) openTies[key] = parsedNotes.size() - 1;
                    }
                }
            }

            double barBeatsNominal = static_cast<double>(detectedBpb) * (4.0 / std::max(1, detectedUnit));
            double measBeats = (maxMeasureDiv > 0.0) ? (maxMeasureDiv / static_cast<double>(partDivisions)) : barBeatsNominal;
            measureStartBeat += measBeats;
            measureIndex++;
        }
        maxSongBeats = std::max(maxSongBeats, measureStartBeat);
    }

    (void)divisions;

    if (parsedNotes.empty()) {
        outError = L"MusicXML 中未解析出可演奏的钢琴音符";
        return false;
    }

    std::filesystem::path fp(filePath);
    std::string workTitle = extractTagText(xml, "work-title");
    if (workTitle.empty()) workTitle = extractTagText(xml, "movement-title");

    outSong = SongData{};
    outSong.id = "mxml_" + std::to_string(std::hash<std::wstring>{}(fp.wstring()));
    outSong.title = fp.stem().wstring();
    outSong.bookTitle = L"我的教材 (MusicXML)";
    outSong.lessonTip = L"外部导入 MusicXML 真乐谱 · 已保留原谱左右手分谱、调号、精确时值与指法，支持整曲五线谱与瀑布流双模跟弹。";
    outSong.bookIndex = 3;
    outSong.defaultBpm = detectedBpm;
    outSong.beatsPerBar = detectedBpb;
    outSong.beatUnit = detectedUnit;
    outSong.keyFifths = detectedFifths;
    outSong.isExternalMidi = true;
    outSong.filePath = filePath;
    outSong.notes = std::move(parsedNotes);
    outSong.repeats = std::move(parsedRepeats);
    outSong.dynamics = std::move(parsedDynamics);
    outSong.lyrics = std::move(parsedLyrics);
    outSong.sections = std::move(parsedSections);
    outSong.totalBeats = std::max(4.0, maxSongBeats);
    finalizeSong(outSong);
    return true;
}

} // namespace piano
