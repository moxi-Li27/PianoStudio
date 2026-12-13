#include "song_library.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace piano {

namespace {

// Helper to append a rhythmic note sequence concisely
struct SeqItem {
    int midi;        // <= 0 for rest
    double dur;      // in beats (quarter note = 1.0)
    int finger = 0;  // 1..5
    int vel = 86;
};

void appendVoice(SongData& song, int hand, double startBeat, const std::vector<SeqItem>& items) {
    double t = startBeat;
    for (const auto& it : items) {
        if (it.midi >= 21 && it.midi <= 108) {
            SongNote n{};
            n.midiNote = it.midi;
            n.velocity = it.vel;
            n.startBeat = t;
            n.durationBeat = std::max(0.12, it.dur * 0.92); // clean articulation gap
            n.hand = hand;
            n.finger = it.finger;
            song.notes.push_back(n);
        }
        t += it.dur;
    }
    song.totalBeats = std::max(song.totalBeats, t);
}

void addChord(SongData& song, int hand, double startBeat, double dur,
              std::initializer_list<int> notes, int vel = 76) {
    for (int m : notes) {
        if (m < 21 || m > 108) continue;
        SongNote n{};
        n.midiNote = m;
        n.velocity = vel;
        n.startBeat = startBeat;
        n.durationBeat = std::max(0.15, dur * 0.92);
        n.hand = hand;
        n.finger = 0;
        song.notes.push_back(n);
    }
    song.totalBeats = std::max(song.totalBeats, startBeat + dur);
}

void finalizeSong(SongData& s) {
    std::sort(s.notes.begin(), s.notes.end(), [](const SongNote& a, const SongNote& b) {
        if (std::fabs(a.startBeat - b.startBeat) > 1e-4) return a.startBeat < b.startBeat;
        return a.midiNote < b.midiNote;
    });
    // Round totalBeats up to full measure
    double barBeats = static_cast<double>(s.beatsPerBar) * (4.0 / std::max(1, s.beatUnit));
    if (barBeats > 0.0) {
        s.totalBeats = std::ceil(s.totalBeats / barBeats) * barBeats;
    }
}

uint16_t readBE16(const uint8_t* p) {
    return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

uint32_t readBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

bool readVLQ(const uint8_t* data, size_t size, size_t& pos, uint32_t& outVal) {
    outVal = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= size) return false;
        uint8_t b = data[pos++];
        outVal = (outVal << 7) | (b & 0x7Fu);
        if ((b & 0x80u) == 0) return true;
    }
    return true;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

} // namespace

SongLibrary::SongLibrary() = default;

void SongLibrary::reload(const std::wstring& songsDir, const std::wstring& progressFile) {
    songsDir_ = songsDir;
    progressFile_ = progressFile;
    songs_.clear();
    loadProgressFile();
    buildCurriculum();
    if (!songsDir_.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(songsDir_, ec);
        scanSongsFolder(songsDir_);
    }
}

const SongData* SongLibrary::findById(const std::string& id) const {
    for (const auto& s : songs_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

int SongLibrary::addOrUpdateExternalSong(const SongData& song) {
    for (size_t i = 0; i < songs_.size(); ++i) {
        if (songs_[i].id == song.id) {
            songs_[i] = song;
            return static_cast<int>(i);
        }
    }
    songs_.push_back(song);
    return static_cast<int>(songs_.size() - 1);
}

LessonProgress SongLibrary::getProgress(const std::string& songId) const {
    auto it = progress_.find(songId);
    return (it != progress_.end()) ? it->second : LessonProgress{};
}

void SongLibrary::recordCompletion(const std::string& songId, int accuracyPct) {
    accuracyPct = std::clamp(accuracyPct, 0, 100);
    if (accuracyPct < 60) return; // Require >= 60% real accuracy to pass & earn stars
    auto& p = progress_[songId];
    p.completions++;
    p.bestAccuracy = std::max(p.bestAccuracy, accuracyPct);
    int stars = (accuracyPct >= 95) ? 3 : (accuracyPct >= 80 ? 2 : 1);
    p.stars = std::max(p.stars, stars);
    saveProgressFile();
}

void SongLibrary::loadProgressFile() {
    progress_.clear();
    if (progressFile_.empty()) return;
    std::ifstream ifs{ std::filesystem::path(progressFile_) };
    if (!ifs.is_open()) return;
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string id;
        int stars = 0, acc = 0, comp = 0;
        if (iss >> id >> stars >> acc >> comp) {
            progress_[id] = { std::clamp(stars, 0, 3), std::clamp(acc, 0, 100), std::max(0, comp) };
        }
    }
}

void SongLibrary::saveProgressFile() const {
    if (progressFile_.empty()) return;
    std::ofstream ofs(std::filesystem::path(progressFile_), std::ios::trunc);
    if (!ofs.is_open()) return;
    ofs << "# PianoStudio Lesson Progress (id stars bestAccuracy completions)\n";
    for (const auto& [id, p] : progress_) {
        ofs << id << " " << p.stars << " " << p.bestAccuracy << " " << p.completions << "\n";
    }
}

void SongLibrary::scanSongsFolder(const std::wstring& rootDir) {
    std::error_code ec;
    std::filesystem::path root(rootDir);
    if (!std::filesystem::exists(root, ec)) return;

    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); ++it) {
        if (!it->is_regular_file(ec)) continue;
        auto ext = it->path().extension().wstring();
        std::wstring lowExt = ext;
        for (auto& ch : lowExt) ch = towlower(ch);
        if (lowExt != L".mid" && lowExt != L".midi" &&
            lowExt != L".musicxml" && lowExt != L".xml" && lowExt != L".mxl") continue;

        SongData s{};
        std::wstring err;
        if (loadExternalScore(it->path().wstring(), s, err)) {
            auto relParent = it->path().parent_path().lexically_relative(root);
            if (!relParent.empty() && relParent != L".") {
                s.bookTitle = L"我的教材 · " + relParent.wstring();
            } else {
                s.bookTitle = L"我的教材 (songs/)";
            }
            songs_.push_back(std::move(s));
        }
    }
}

bool SongLibrary::loadExternalScore(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const {
    std::filesystem::path fp(filePath);
    std::wstring lowExt = fp.extension().wstring();
    for (auto& ch : lowExt) ch = towlower(ch);
    if (lowExt == L".musicxml" || lowExt == L".xml" || lowExt == L".mxl") {
        return loadExternalMusicXml(filePath, outSong, outError);
    }
    return loadExternalMidi(filePath, outSong, outError);
}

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
        auto rd16 = [](const uint8_t* p) -> uint16_t { return static_cast<uint16_t>(p[0] | (p[1] << 8)); };
        auto rd32 = [](const uint8_t* p) -> uint32_t {
            return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
        };
        // Find End of Central Directory (PK\x05\x06)
        size_t eocd = std::string::npos;
        size_t minSearch = (raw.size() > 65560) ? (raw.size() - 65560) : 0;
        for (size_t i = raw.size() - 22; i >= minSearch; --i) {
            if (raw[i] == 'P' && raw[i + 1] == 'K' && raw[i + 2] == 0x05 && raw[i + 3] == 0x06) {
                eocd = i;
                break;
            }
            if (i == 0) break;
        }
        if (eocd == std::string::npos) {
            outError = L"无法解析 .mxl 压缩包结构";
            return false;
        }
        uint16_t cdCount = rd16(raw.data() + eocd + 10);
        uint32_t cdOffset = rd32(raw.data() + eocd + 16);
        size_t p = cdOffset;
        std::string bestXml;
        for (uint16_t idx = 0; idx < cdCount && p + 46 <= raw.size(); ++idx) {
            if (raw[p] != 'P' || raw[p + 1] != 'K' || raw[p + 2] != 0x01 || raw[p + 3] != 0x02) break;
            uint16_t method = rd16(raw.data() + p + 10);
            uint32_t compSize = rd32(raw.data() + p + 20);
            uint32_t uncompSize = rd32(raw.data() + p + 24);
            uint16_t nameLen = rd16(raw.data() + p + 28);
            uint16_t extraLen = rd16(raw.data() + p + 30);
            uint16_t commLen = rd16(raw.data() + p + 32);
            uint32_t locOff = rd32(raw.data() + p + 42);
            if (p + 46 + nameLen > raw.size()) break;
            std::string entryName(reinterpret_cast<const char*>(raw.data() + p + 46), nameLen);
            p += 46 + nameLen + extraLen + commLen;

            std::string lowName = toLowerAscii(entryName);
            if (lowName.find("meta-inf/") != std::string::npos) continue;
            if (lowName.size() < 4) continue;
            bool isXmlEntry = (lowName.rfind(".xml") == lowName.size() - 4) ||
                              (lowName.rfind(".musicxml") == lowName.size() - 9);
            if (!isXmlEntry) continue;

            if (locOff + 30 > raw.size()) continue;
            uint16_t lNameLen = rd16(raw.data() + locOff + 26);
            uint16_t lExtraLen = rd16(raw.data() + locOff + 28);
            size_t dataOff = static_cast<size_t>(locOff) + 30 + lNameLen + lExtraLen;
            if (dataOff + compSize > raw.size()) continue;

            std::string extracted;
            if (method == 0) {
                extracted.assign(reinterpret_cast<const char*>(raw.data() + dataOff), compSize);
            } else if (method == 8) {
                extracted.resize(std::max<size_t>(uncompSize, 1024));
                z_stream zs{};
                zs.next_in = const_cast<Bytef*>(raw.data() + dataOff);
                zs.avail_in = compSize;
                if (inflateInit2(&zs, -MAX_WBITS) == Z_OK) {
                    int ret = Z_OK;
                    size_t totalOut = 0;
                    while (ret == Z_OK) {
                        if (totalOut >= extracted.size()) extracted.resize(extracted.size() * 2);
                        zs.next_out = reinterpret_cast<Bytef*>(extracted.data() + totalOut);
                        zs.avail_out = static_cast<uInt>(extracted.size() - totalOut);
                        ret = inflate(&zs, Z_NO_FLUSH);
                        totalOut = zs.total_out;
                    }
                    inflateEnd(&zs);
                    extracted.resize(totalOut);
                }
            }
            if (extracted.size() > bestXml.size()) bestXml = std::move(extracted);
        }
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

    // Parse first <part> (piano grand staff)
    size_t partStart = xml.find("<part ");
    if (partStart == std::string::npos) partStart = xml.find("<part>");
    if (partStart == std::string::npos) {
        outError = L"MusicXML 中未找到 <part> 声部";
        return false;
    }
    size_t partEnd = xml.find("</part>", partStart);
    if (partEnd == std::string::npos) partEnd = xml.size();

    std::vector<SongNote> parsedNotes;
    std::vector<RepeatSection> parsedRepeats;
    std::vector<DynamicMark> parsedDynamics;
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

        // Parse Repeat Barlines & Volta 1./2. Endings from MusicXML <barline>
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

        // Parse <attributes> if present
        std::string divStr = extractTagText(meas, "divisions");
        if (!divStr.empty()) divisions = std::max(1, parseIntSafe(divStr, divisions));
        std::string fifthStr = extractTagText(meas, "fifths");
        if (!fifthStr.empty()) detectedFifths = std::clamp(parseIntSafe(fifthStr, detectedFifths), -7, 7);
        std::string beatsStr = extractTagText(meas, "beats");
        std::string typeStr  = extractTagText(meas, "beat-type");
        if (!beatsStr.empty() && !typeStr.empty()) {
            detectedBpb = std::clamp(parseIntSafe(beatsStr, detectedBpb), 1, 12);
            detectedUnit = std::clamp(parseIntSafe(typeStr, detectedUnit), 1, 16);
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
                if (db.find("<dynamics") != std::string::npos) {
                    static const std::pair<const char*, const wchar_t*> kDynTags[] = {
                        {"<ppp", L"ppp"}, {"<fff", L"fff"},
                        {"<pp",  L"pp"},  {"<ff",  L"ff"},
                        {"<mp",  L"mp"},  {"<mf",  L"mf"},
                        {"<p/",  L"p"},   {"<p>",  L"p"},
                        {"<f/",  L"f"},   {"<f>",  L"f"}
                    };
                    for (const auto& kv : kDynTags) {
                        if (db.find(kv.first) != std::string::npos) {
                            double dynBeat = measureStartBeat + (cursorDiv / static_cast<double>(divisions));
                            parsedDynamics.push_back({ dynBeat, kv.second });
                            break;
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
                int hand = (staffNum == 2) ? 1 : ((staffNum == 1) ? 0 : (midi < 60 ? 1 : 0));
                int finger = std::clamp(parseIntSafe(extractTagText(nb, "fingering"), 0), 0, 5);

                double beatStart = measureStartBeat + (startDiv / static_cast<double>(divisions));
                double beatDur   = static_cast<double>(durDiv) / static_cast<double>(divisions);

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
                    parsedNotes.push_back(sn);
                    if (tieStart) openTies[key] = parsedNotes.size() - 1;
                }
            }
        }

        double barBeatsNominal = static_cast<double>(detectedBpb) * (4.0 / std::max(1, detectedUnit));
        double measBeats = (maxMeasureDiv > 0.0) ? (maxMeasureDiv / static_cast<double>(divisions)) : barBeatsNominal;
        measureStartBeat += measBeats;
        measureIndex++;
    }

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
    outSong.totalBeats = std::max(4.0, measureStartBeat);
    finalizeSong(outSong);
    return true;
}

bool SongLibrary::loadExternalMidi(const std::wstring& filePath, SongData& outSong, std::wstring& outError) const {
    std::ifstream ifs(std::filesystem::path(filePath), std::ios::binary);
    if (!ifs.is_open()) {
        outError = L"无法打开 MIDI 文件";
        return false;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (data.size() < 14 || std::memcmp(data.data(), "MThd", 4) != 0) {
        outError = L"不是有效的标准 MIDI 文件 (缺少 MThd 头)";
        return false;
    }

    uint32_t hdrLen = readBE32(data.data() + 4);
    uint16_t numTracks = readBE16(data.data() + 10);
    uint16_t division = readBE16(data.data() + 12);
    if (division == 0 || (division & 0x8000u)) {
        outError = L"暂不支持 SMPTE 时间格式的 MIDI 文件";
        return false;
    }
    double ticksPerBeat = static_cast<double>(division);

    size_t pos = 8 + hdrLen;
    int detectedBpm = 96;
    int detectedBpb = 4;
    int detectedUnit = 4;
    int detectedFifths = 0;

    struct RawNote {
        int trackIdx;
        int midi;
        int vel;
        double startBeat;
        double durBeat;
    };
    std::vector<RawNote> allNotes;
    std::vector<std::string> trackNames(numTracks);

    for (uint16_t trk = 0; trk < numTracks && pos + 8 <= data.size(); ++trk) {
        if (std::memcmp(data.data() + pos, "MTrk", 4) != 0) break;
        uint32_t trkLen = readBE32(data.data() + pos + 4);
        size_t trkStart = pos + 8;
        size_t trkEnd = std::min(data.size(), trkStart + trkLen);
        pos = trkEnd;

        size_t p = trkStart;
        uint64_t absTicks = 0;
        uint8_t runningStatus = 0;

        struct ActiveKey { bool on = false; uint64_t tick = 0; int vel = 80; };
        ActiveKey active[16][128]{};

        while (p < trkEnd) {
            uint32_t delta = 0;
            if (!readVLQ(data.data(), trkEnd, p, delta)) break;
            absTicks += delta;
            if (p >= trkEnd) break;

            uint8_t status = data[p];
            if (status < 0x80) {
                status = runningStatus;
            } else {
                p++;
                if (status < 0xF0) runningStatus = status;
            }

            if (status == 0xFF) {
                // Meta event
                if (p >= trkEnd) break;
                uint8_t metaType = data[p++];
                uint32_t mLen = 0;
                if (!readVLQ(data.data(), trkEnd, p, mLen)) break;
                if (p + mLen > trkEnd) break;

                if (metaType == 0x51 && mLen == 3) {
                    uint32_t usPerBeat = (static_cast<uint32_t>(data[p]) << 16) |
                                         (static_cast<uint32_t>(data[p + 1]) << 8) |
                                         static_cast<uint32_t>(data[p + 2]);
                    if (usPerBeat > 0) {
                        detectedBpm = std::clamp(static_cast<int>(std::round(60000000.0 / usPerBeat)), 30, 240);
                    }
                } else if (metaType == 0x58 && mLen >= 2) {
                    detectedBpb = std::clamp<int>(data[p], 1, 12);
                    detectedUnit = 1 << std::clamp<int>(data[p + 1], 0, 4);
                } else if (metaType == 0x59 && mLen == 2) {
                    detectedFifths = std::clamp<int>(static_cast<int8_t>(data[p]), -7, 7);
                } else if (metaType == 0x03 && mLen > 0) {
                    trackNames[trk] = std::string(reinterpret_cast<const char*>(data.data() + p), mLen);
                }
                p += mLen;
            } else if (status == 0xF0 || status == 0xF7) {
                uint32_t sLen = 0;
                if (!readVLQ(data.data(), trkEnd, p, sLen)) break;
                p = std::min(trkEnd, p + sLen);
            } else {
                uint8_t type = status & 0xF0;
                uint8_t ch = status & 0x0F;
                if (type == 0xC0 || type == 0xD0) {
                    if (p + 1 > trkEnd) break;
                    p += 1;
                } else if (type >= 0x80 && type <= 0xE0) {
                    if (p + 2 > trkEnd) break;
                    uint8_t d1 = data[p++];
                    uint8_t d2 = data[p++];
                    if (ch == 9) continue; // skip GM percussion channel

                    if (type == 0x90 && d2 > 0) {
                        if (active[ch][d1].on) {
                            double st = active[ch][d1].tick / ticksPerBeat;
                            double dur = std::max(0.1, (absTicks - active[ch][d1].tick) / ticksPerBeat);
                            allNotes.push_back({ trk, d1, active[ch][d1].vel, st, dur });
                        }
                        active[ch][d1] = { true, absTicks, d2 };
                    } else if (type == 0x80 || (type == 0x90 && d2 == 0)) {
                        if (active[ch][d1].on) {
                            double st = active[ch][d1].tick / ticksPerBeat;
                            double dur = std::max(0.1, (absTicks - active[ch][d1].tick) / ticksPerBeat);
                            allNotes.push_back({ trk, d1, active[ch][d1].vel, st, dur });
                            active[ch][d1].on = false;
                        }
                    }
                }
            }
        }
    }

    if (allNotes.empty()) {
        outError = L"该 MIDI 文件中未找到可演奏的钢琴音符";
        return false;
    }

    // Shift earliest note to beat 0 so there is no long dead silence at start
    double minStart = allNotes[0].startBeat;
    for (const auto& n : allNotes) minStart = std::min(minStart, n.startBeat);
    double shiftBeat = std::floor(minStart);

    // Determine hand mapping per track
    std::map<int, std::pair<double, int>> trackPitchSum;
    for (const auto& n : allNotes) {
        trackPitchSum[n.trackIdx].first += n.midi;
        trackPitchSum[n.trackIdx].second += 1;
    }

    std::map<int, int> trackHand; // -1 = split by C4, 0 = Right, 1 = Left
    if (trackPitchSum.size() == 2) {
        auto it1 = trackPitchSum.begin();
        auto it2 = std::next(it1);
        double avg1 = it1->second.first / it1->second.second;
        double avg2 = it2->second.first / it2->second.second;
        if (avg1 >= avg2) {
            trackHand[it1->first] = 0;
            trackHand[it2->first] = 1;
        } else {
            trackHand[it1->first] = 1;
            trackHand[it2->first] = 0;
        }
    } else {
        for (const auto& [trk, sum] : trackPitchSum) {
            std::string low = toLowerAscii(trackNames[trk]);
            if (low.find("left") != std::string::npos || low.find("bass") != std::string::npos) {
                trackHand[trk] = 1;
            } else if (low.find("right") != std::string::npos || low.find("treble") != std::string::npos) {
                trackHand[trk] = 0;
            } else {
                trackHand[trk] = -1; // split around middle C
            }
        }
    }

    std::filesystem::path fp(filePath);
    outSong = SongData{};
    outSong.id = "ext_" + std::to_string(std::hash<std::wstring>{}(fp.wstring()));
    outSong.title = fp.stem().wstring();
    outSong.bookTitle = L"我的教材 / 导入曲目";
    outSong.lessonTip = L"外部导入 MIDI 曲目 · 已自动识别左右手分轨，可使用等待模式、单手拆分伴奏与变速跟弹。";
    outSong.bookIndex = 3;
    outSong.defaultBpm = detectedBpm;
    outSong.beatsPerBar = detectedBpb;
    outSong.beatUnit = detectedUnit;
    outSong.keyFifths = detectedFifths;
    outSong.isExternalMidi = true;
    outSong.filePath = filePath;

    double maxEnd = 4.0;
    for (const auto& rn : allNotes) {
        if (rn.midi < 21 || rn.midi > 108) continue;
        SongNote sn{};
        sn.midiNote = rn.midi;
        sn.velocity = std::clamp(rn.vel, 30, 127);
        sn.startBeat = std::max(0.0, rn.startBeat - shiftBeat);
        sn.durationBeat = std::clamp(rn.durBeat, 0.1, 16.0);
        int th = trackHand[rn.trackIdx];
        sn.hand = (th >= 0) ? th : ((rn.midi < 60) ? 1 : 0);
        sn.finger = 0;
        outSong.notes.push_back(sn);
        maxEnd = std::max(maxEnd, sn.startBeat + sn.durationBeat);
    }
    outSong.totalBeats = maxEnd;
    finalizeSong(outSong);
    return !outSong.notes.empty();
}

// ============================================================================
// Built-in 3-Book Progressive Piano Curriculum (15 Musically Verified Lessons)
// ============================================================================
void SongLibrary::buildCurriculum() {
    // MIDI note constants for clean, bug-free engraving
    constexpr int E2 = 40, G2 = 43, A2 = 45, B2 = 47;
    constexpr int C3 = 48, D3 = 50, E3 = 52, F3 = 53, Fs3 = 54, G3 = 55, Gs3 = 56, A3 = 57, B3 = 59;
    constexpr int C4 = 60, D4 = 62, Ds4 = 63, E4 = 64, F4 = 65, Fs4 = 66, G4 = 67, Gs4 = 68, A4 = 69, B4 = 71;
    constexpr int C5 = 72, D5 = 74, Ds5 = 75, E5 = 76, F5 = 77, G5 = 79;

    // ------------------------------------------------------------------------
    // BOOK 1 · 零基础入门（对标小汤 1 进度）
    // ------------------------------------------------------------------------
    {
        SongData s{};
        s.id = "b1_l1_middle_c";
        s.title = L"1-1 认识中央 C 与基础节拍";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】双大拇指(1指)轻放中央 C4：右手负责 C4-D4-E4，左手负责 C4-B3-A3。感受四分(1拍)、二分(2拍)、全音符(4拍)的稳定时值。";
        s.bookIndex = 0; s.defaultBpm = 72; s.beatsPerBar = 4; s.beatUnit = 4;
        // Bar 1-4: Right hand C4-D4-E4
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{C4,1,1},{D4,1,2},{D4,1,2},
            {E4,2,3},{D4,2,2},
            {C4,1,1},{D4,1,2},{E4,1,3},{D4,1,2},
            {C4,4,1}
        });
        // Bar 5-8: Left hand C4-B3-A3
        appendVoice(s, 1, 16.0, {
            {C4,1,1},{C4,1,1},{B3,1,2},{B3,1,2},
            {A3,2,3},{B3,2,2},
            {C4,1,1},{B3,1,2},{A3,1,3},{B3,1,2},
            {C4,4,1}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l2_five_finger_relay";
        s.title = L"1-2 左右手五指接力漫步";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】右手 1-5 指摆在 C4–G4，左手 5-1 指摆在 F3–C4。左右手像对话一样交替接力，保持手腕自然放松不僵硬。";
        s.bookIndex = 0; s.defaultBpm = 80; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,4}, {G4,2,5},{E4,2,3},
            {0,8,0},
            {G4,1,5},{F4,1,4},{E4,1,3},{D4,1,2}, {C4,2,1},{E4,2,3},
            {0,4,0}, {C4,4,1}
        });
        appendVoice(s, 1, 8.0, {
            {C4,1,1},{B3,1,2},{A3,1,3},{G3,1,4}, {F3,2,5},{G3,2,4},
            {0,8,0},
            {G3,1,4},{A3,1,3},{B3,1,2},{G3,1,4}, {C4,4,1}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l3_mary_lamb";
        s.title = L"1-3 玛丽有只小羊羔（左手长音托底）";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】人生第一次双手同时弹！左手只需每小节第 1 拍轻按住 C3 或 G3 托底，右手专注弹稳五指旋律。";
        s.bookIndex = 0; s.defaultBpm = 88; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {E4,1,3},{D4,1,2},{C4,1,1},{D4,1,2},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {D4,1,2},{D4,1,2},{D4,2,2},
            {E4,1,3},{G4,1,5},{G4,2,5},
            {E4,1,3},{D4,1,2},{C4,1,1},{D4,1,2},
            {E4,1,3},{E4,1,3},{E4,1,3},{E4,1,3},
            {D4,1,2},{D4,1,2},{E4,1,3},{D4,1,2},
            {C4,4,1}
        });
        appendVoice(s, 1, 0.0, {
            {C3,4,5},{C3,4,5},{G3,4,1},{C3,4,5},
            {C3,4,5},{C3,4,5},{G3,4,1},{C3,4,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l4_twinkle";
        s.title = L"1-4 小星星（双手经典启蒙）";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】右手覆盖 C4–A4（弹 A4 时 5 指微向右伸一下），左手每两拍换一次低音（C3 / F3 / G3），练稳双手同步落键！";
        s.bookIndex = 0; s.defaultBpm = 88; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{C4,1,1},{G4,1,5},{G4,1,5}, {A4,1,5},{A4,1,5},{G4,2,4},
            {F4,1,3},{F4,1,3},{E4,1,2},{E4,1,2}, {D4,1,2},{D4,1,2},{C4,2,1},
            {G4,1,5},{G4,1,5},{F4,1,4},{F4,1,4}, {E4,1,3},{E4,1,3},{D4,2,2},
            {G4,1,5},{G4,1,5},{F4,1,4},{F4,1,4}, {E4,1,3},{E4,1,3},{D4,2,2},
            {C4,1,1},{C4,1,1},{G4,1,5},{G4,1,5}, {A4,1,5},{A4,1,5},{G4,2,4},
            {F4,1,3},{F4,1,3},{E4,1,2},{E4,1,2}, {D4,1,2},{D4,1,2},{C4,2,1}
        });
        appendVoice(s, 1, 0.0, {
            {C3,2,5},{E3,2,3}, {F3,2,2},{E3,2,3},
            {D3,2,4},{C3,2,5}, {G3,2,1},{C3,2,5},
            {E3,2,3},{D3,2,4}, {C3,2,5},{G3,2,1},
            {E3,2,3},{D3,2,4}, {C3,2,5},{G3,2,1},
            {C3,2,5},{E3,2,3}, {F3,2,2},{E3,2,3},
            {D3,2,4},{C3,2,5}, {G3,2,1},{C3,2,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l5_ode_to_joy";
        s.title = L"1-5 贝多芬《欢乐颂》（含 1./2. 反复跳房子）";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】右手固定 C4–G4 五指！体验真实乐谱反复记号：第 1 遍弹进「1. 房子」遇到 :|| 自动跳回第 1 小节；第 2 遍自动跳过 1. 房子进入「2. 房子」结束！";
        s.bookIndex = 0; s.defaultBpm = 92; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            // Bar 1-3 (shared)
            {E4,1,3},{E4,1,3},{F4,1,4},{G4,1,5},
            {G4,1,5},{F4,1,4},{E4,1,3},{D4,1,2},
            {C4,1,1},{C4,1,1},{D4,1,2},{E4,1,3},
            // Bar 4: Volta 1. (:||)
            {E4,1.5,3},{D4,0.5,2},{D4,2,2},
            // Bar 5: Volta 2. (||)
            {D4,1.5,2},{C4,0.5,1},{C4,2,1}
        });
        addChord(s, 1, 0.0, 4.0, {C3, G3});
        addChord(s, 1, 4.0, 4.0, {G2, G3});
        addChord(s, 1, 8.0, 4.0, {C3, G3});
        addChord(s, 1, 12.0, 4.0, {G2, G3});
        addChord(s, 1, 16.0, 2.0, {G2, G3});
        addChord(s, 1, 18.0, 2.0, {C3, G3});
        s.repeats.push_back({ 0, 3, 3, 4 }); // Repeat bars 1..4; 1st ending = bar 4, 2nd ending = bar 5
        s.dynamics = { {0.0, L"mf"}, {16.0, L"f"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    // ------------------------------------------------------------------------
    // BOOK 2 · 双手协调进阶（对标小汤 2 / 拜厄前段）
    // ------------------------------------------------------------------------
    {
        SongData s{};
        s.id = "b2_l1_lightly_row";
        s.title = L"2-1 划小船（左手双音律动伴奏）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】右手连贯歌唱，左手开始练「柱式双音」节奏推进。建议先选「只练左手」听着右手伴奏练顺，再切回「双手」合奏！";
        s.bookIndex = 1; s.defaultBpm = 96; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {G4,1,5},{E4,1,3},{E4,2,3},
            {F4,1,4},{D4,1,2},{D4,2,2},
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,4},
            {G4,1,5},{G4,1,5},{G4,2,5},
            {G4,1,5},{E4,1,3},{E4,2,3},
            {F4,1,4},{D4,1,2},{D4,2,2},
            {C4,1,1},{E4,1,3},{G4,1,5},{G4,1,5},
            {C4,4,1}
        });
        for (int bar = 0; bar < 8; ++bar) {
            double b = bar * 4.0;
            bool isG = (bar == 1 || bar == 5);
            if (isG) {
                appendVoice(s, 1, b, { {G3,2,1},{D3,2,4} });
            } else if (bar == 7) {
                addChord(s, 1, b, 4.0, {C3, E3, G3});
            } else {
                appendVoice(s, 1, b, { {C3,1,5},{G3,1,1},{E3,1,3},{G3,1,1} });
            }
        }
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l2_happy_birthday";
        s.title = L"2-2 生日快乐（3/4 拍圆舞曲律动）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】体验 3/4 拍「强-弱-弱」圆舞曲摇曳感：左手第 1 拍弹低音根音，第 2、3 拍轻巧点出和弦（蹦-嚓-嚓）。";
        s.bookIndex = 1; s.defaultBpm = 100; s.beatsPerBar = 3; s.beatUnit = 4;
        // Start with 1-beat pickup on beat 2 -> aligned neatly at beat 0 (with 2-beat pickup bar)
        appendVoice(s, 0, 2.0, {
            {G4,0.5,1},{G4,0.5,1},
            {A4,1,2},{G4,1,1},{C5,1,4}, {B4,2,3},{G4,0.5,1},{G4,0.5,1},
            {A4,1,2},{G4,1,1},{D5,1,5}, {C5,2,4},{G4,0.5,1},{G4,0.5,1},
            {G5,1,5},{E5,1,3},{C5,1,2}, {B4,1,2},{A4,1,1},{F5,0.5,5},{F5,0.5,5},
            {E5,1,4},{C5,1,2},{D5,1,3}, {C5,3,2}
        });
        auto waltzBar = [&](double beat, int bass, std::initializer_list<int> top) {
            appendVoice(s, 1, beat, {{bass, 1.0, 5, 80}});
            addChord(s, 1, beat + 1.0, 1.0, top, 66);
            addChord(s, 1, beat + 2.0, 1.0, top, 64);
        };
        waltzBar(3.0,  C3, {E3, G3});
        waltzBar(6.0,  G2, {F3, G3});
        waltzBar(9.0,  G2, {F3, G3});
        waltzBar(12.0, C3, {E3, G3});
        waltzBar(15.0, C3, {E3, G3});
        waltzBar(18.0, F3, {A3, C4});
        waltzBar(21.0, G2, {F3, G3});
        addChord(s, 1, 24.0, 3.0, {C3, E3, G3}, 78);
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l3_jingle_bells";
        s.title = L"2-3 铃儿响叮当（欢快节奏与三和弦）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】左手练习 C / F / G7 三个最核心的流行与古典三和弦切换，右手注意同音重复时手指轻快弹跳不粘键。";
        s.bookIndex = 1; s.defaultBpm = 112; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{G4,1,5},{C4,1.5,1},{D4,0.5,2},
            {E4,4,3},
            {F4,1,4},{F4,1,4},{F4,1.5,4},{F4,0.5,4},
            {F4,1,4},{E4,1,3},{E4,1,3},{E4,0.5,3},{E4,0.5,3},
            {E4,1,3},{D4,1,2},{D4,1,2},{E4,1,3},
            {D4,2,2},{G4,2,5},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{G4,1,5},{C4,1.5,1},{D4,0.5,2},
            {E4,4,3},
            {F4,1,4},{F4,1,4},{F4,1.5,4},{F4,0.5,4},
            {F4,1,4},{E4,1,3},{E4,1,3},{E4,0.5,3},{E4,0.5,3},
            {G4,1,5},{G4,1,5},{F4,1,4},{D4,1,2},
            {C4,4,1}
        });
        for (int bar = 0; bar < 16; ++bar) {
            double b = bar * 4.0;
            if (bar == 4 || bar == 12) {
                addChord(s, 1, b, 2.0, {F3, A3, C4});
                addChord(s, 1, b + 2.0, 2.0, {F3, A3, C4});
            } else if (bar == 6 || bar == 7 || bar == 14) {
                addChord(s, 1, b, 2.0, {G3, B3, D4});
                addChord(s, 1, b + 2.0, 2.0, {G3, B3, D4});
            } else if (bar == 15) {
                addChord(s, 1, b, 4.0, {C3, E3, G3});
            } else {
                addChord(s, 1, b, 2.0, {C3, E3, G3});
                addChord(s, 1, b + 2.0, 2.0, {C3, E3, G3});
            }
        }
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l4_alberti_bass";
        s.title = L"2-4 阿尔贝蒂低音（双手分脑神技）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】莫扎特最爱用的左手「低-高-中-高」分解和弦！这是克服双手「互相打架」的必经黄金练习，左手越轻柔均匀越好。";
        s.bookIndex = 1; s.defaultBpm = 84; s.beatsPerBar = 4; s.beatUnit = 4;
        // 8 bars of Alberti bass: C - C - F - C - G7 - C - G7 - C
        auto alberti = [&](double b, int n1, int n2, int n3) {
            appendVoice(s, 1, b, {
                {n1,0.5,5,72},{n3,0.5,1,64},{n2,0.5,3,64},{n3,0.5,1,64},
                {n1,0.5,5,70},{n3,0.5,1,62},{n2,0.5,3,62},{n3,0.5,1,62}
            });
        };
        alberti(0.0,  C3, E3, G3);
        alberti(4.0,  C3, E3, G3);
        alberti(8.0,  C3, F3, A3);
        alberti(12.0, C3, E3, G3);
        alberti(16.0, B2, F3, G3);
        alberti(20.0, C3, E3, G3);
        alberti(24.0, B2, D3, G3);
        addChord(s, 1, 28.0, 4.0, {C3, E3, G3}, 76);

        appendVoice(s, 0, 0.0, {
            {E4,2,3},{G4,2,5},
            {C5,1,5},{B4,1,4},{A4,1,3},{G4,1,2},
            {A4,2,4},{F4,2,2},
            {G4,2,3},{E4,2,1},
            {D4,1,2},{E4,1,3},{F4,1,4},{D4,1,2},
            {E4,2,3},{G4,2,5},
            {F4,1,4},{E4,1,3},{D4,1,2},{B3,1,1},
            {C4,4,1}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l5_c_major_scale";
        s.title = L"2-5 C 大调完整音阶（穿指与跨指）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】打破五指限制的关键技法！右手上行 1-2-3 后大拇指从下方「穿指」弹 F4；左手下行 1-2-3 后同样大拇指穿指。看清音条上的指法数字！";
        s.bookIndex = 1; s.defaultBpm = 84; s.beatsPerBar = 4; s.beatUnit = 4;
        // Bars 1-4: Right hand up & down
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,1},
            {G4,1,2},{A4,1,3},{B4,1,4},{C5,1,5},
            {B4,1,4},{A4,1,3},{G4,1,2},{F4,1,1},
            {E4,1,3},{D4,1,2},{C4,2,1}
        });
        // Bars 5-8: Left hand up & down
        appendVoice(s, 1, 16.0, {
            {C3,1,5},{D3,1,4},{E3,1,3},{F3,1,2},
            {G3,1,1},{A3,1,3},{B3,1,2},{C4,1,1},
            {B3,1,2},{A3,1,3},{G3,1,1},{F3,1,2},
            {E3,1,3},{D3,1,4},{C3,2,5}
        });
        // Bars 9-12: Both hands together parallel 1 octave
        appendVoice(s, 0, 32.0, {
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,1},
            {G4,1,2},{A4,1,3},{B4,1,4},{C5,1,5},
            {B4,1,4},{A4,1,3},{G4,1,2},{F4,1,1},
            {E4,1,3},{D4,1,2},{C4,2,1}
        });
        appendVoice(s, 1, 32.0, {
            {C3,1,5},{D3,1,4},{E3,1,3},{F3,1,2},
            {G3,1,1},{A3,1,3},{B3,1,2},{C4,1,1},
            {B3,1,2},{A3,1,3},{G3,1,1},{F3,1,2},
            {E3,1,3},{D3,1,4},{C3,2,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    // ------------------------------------------------------------------------
    // BOOK 3 · 流畅名曲与古典经典（对标小汤 3 / 拜厄后段）
    // ------------------------------------------------------------------------
    {
        SongData s{};
        s.id = "b3_l1_beyer_etude";
        s.title = L"3-1 拜厄风格双手独立性练习曲";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】对标《拜厄 Op.101》中后段：右手练流畅八分音符跑动，左手同步做稳健四分音符反向/平行线条，极大提升双手独立控制力。";
        s.bookIndex = 2; s.defaultBpm = 92; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {C4,0.5,1},{D4,0.5,2},{E4,0.5,3},{F4,0.5,4}, {G4,0.5,5},{F4,0.5,4},{E4,0.5,3},{D4,0.5,2},
            {E4,0.5,3},{F4,0.5,4},{G4,0.5,5},{E4,0.5,3}, {D4,1,2},{G4,1,5},
            {C4,0.5,1},{E4,0.5,3},{G4,0.5,5},{E4,0.5,3}, {F4,0.5,4},{D4,0.5,2},{B3,0.5,1},{D4,0.5,2},
            {C4,0.5,1},{E4,0.5,3},{G4,0.5,5},{E4,0.5,3}, {C4,2,1},
            {G4,0.5,5},{F4,0.5,4},{E4,0.5,3},{D4,0.5,2}, {E4,0.5,3},{F4,0.5,4},{G4,0.5,5},{E4,0.5,3},
            {F4,0.5,4},{E4,0.5,3},{D4,0.5,2},{C4,0.5,1}, {D4,1,2},{B3,1,1},
            {C4,0.5,1},{D4,0.5,2},{E4,0.5,3},{F4,0.5,4}, {G4,0.5,5},{E4,0.5,3},{D4,0.5,2},{B3,0.5,1},
            {C4,4,1}
        });
        appendVoice(s, 1, 0.0, {
            {C3,1,5},{E3,1,3},{G3,1,1},{E3,1,3},
            {C3,1,5},{E3,1,3},{G3,1,1},{B3,1,1},
            {C3,1,5},{G3,1,1},{F3,1,2},{G3,1,1},
            {C3,1,5},{G3,1,1},{C3,2,5},
            {E3,1,3},{G3,1,1},{C3,1,5},{G3,1,1},
            {D3,1,4},{F3,1,2},{G3,1,1},{G2,1,5},
            {C3,1,5},{F3,1,2},{G3,1,1},{G2,1,5},
            {C3,4,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l2_minuet_in_g";
        s.title = L"3-2 巴赫《G 大调小步舞曲》（BWV Anh. 114）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】最经典的巴洛克复调启蒙！注意 G 大调固定 1 个升号（所有 F 弹黑键 F♯），左右手各自都是优美的独立旋律。";
        s.bookIndex = 2; s.defaultBpm = 104; s.beatsPerBar = 3; s.beatUnit = 4; s.keyFifths = 1;
        // Authentic 16-bar A section of Minuet in G (Petzold / Bach Notebook)
        appendVoice(s, 0, 0.0, {
            {D5,1,5},{G4,0.5,1},{A4,0.5,2},{B4,0.5,3},{C5,0.5,4},
            {D5,1,5},{G4,1,1},{G4,1,1},
            {E5,1,5},{C5,0.5,3},{D5,0.5,4},{E5,0.5,5},{Fs4+12,0.5,4},
            {G5,1,5},{G4,1,1},{G4,1,1},
            {C5,1,4},{D5,0.5,5},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},
            {B4,1,3},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},{G4,0.5,1},
            {Fs4,1,2},{G4,0.5,3},{A4,0.5,4},{B4,0.5,5},{G4,0.5,2},
            {A4,3,3},
            {D5,1,5},{G4,0.5,1},{A4,0.5,2},{B4,0.5,3},{C5,0.5,4},
            {D5,1,5},{G4,1,1},{G4,1,1},
            {E5,1,5},{C5,0.5,3},{D5,0.5,4},{E5,0.5,5},{Fs4+12,0.5,4},
            {G5,1,5},{G4,1,1},{G4,1,1},
            {C5,1,4},{D5,0.5,5},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},
            {B4,1,3},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},{G4,0.5,1},
            {A4,1,2},{B4,0.5,3},{A4,0.5,2},{G4,0.5,1},{Fs4,0.5,2},
            {G4,3,3}
        });
        appendVoice(s, 1, 0.0, {
            {G3,2,2},{A3,1,1},
            {B3,3,1},
            {C4,3,1},
            {B3,3,2},
            {A3,3,3},
            {G3,3,4},
            {D3,1,5},{B3,1,1},{G3,1,2},
            {D3,1,5},{D3,0.5,5},{C4,0.5,1},{B3,0.5,2},{A3,0.5,3},
            {B3,2,2},{A3,1,3},
            {G3,1,4},{B3,1,2},{G3,1,4},
            {C4,3,1},
            {B3,1,2},{C4,0.5,1},{B3,0.5,2},{A3,0.5,3},{G3,0.5,4},
            {A3,3,3},
            {G3,3,4},
            {D3,2,5},{D3,1,5},
            {G2,3,5}
        });
        s.repeats.push_back({ 0, 15, -1, -1 }); // Authentic baroque A-section repeat :||
        s.dynamics = { {0.0, L"mf"}, {12.0, L"p"}, {24.0, L"mf"}, {36.0, L"f"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l3_canon_in_c";
        s.title = L"3-3 帕赫贝尔《卡农》（新手双手经典版）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】黄金万能和弦走向 C → G → Am → Em → F → C → F → G！左手用流畅的三音分解琵音托起右手卡农主题，踩下延音踏板效果惊艳。";
        s.bookIndex = 2; s.defaultBpm = 76; s.beatsPerBar = 4; s.beatUnit = 4;
        // 8 bars (16 chords, 2 beats each): C G | Am Em | F C | F G  (x2)
        auto arp2 = [&](double b, int r, int f, int o) {
            appendVoice(s, 1, b, { {r,0.5,5,74},{f,0.5,2,68},{o,1.0,1,68} });
        };
        auto canonBass = [&](double off) {
            arp2(off + 0.0,  C3, G3, C4); arp2(off + 2.0,  G2, D3, G3);
            arp2(off + 4.0,  A2, E3, A3); arp2(off + 6.0,  E3, B3, E4);
            arp2(off + 8.0,  F3, C4, F4); arp2(off + 10.0, C3, G3, C4);
            arp2(off + 12.0, F3, C4, F4); arp2(off + 14.0, G2, D3, G3);
        };
        canonBass(0.0);
        canonBass(16.0);
        addChord(s, 1, 32.0, 4.0, {C3, G3, C4}, 76);

        // Phrase 1: lyrical half-note theme; Phrase 2: flowing 8th-note variation
        appendVoice(s, 0, 0.0, {
            {E5,2,5},{D5,2,4}, {C5,2,3},{B4,2,2},
            {A4,2,1},{G4,2,1}, {A4,2,2},{B4,2,3},
            {E5,0.5,5},{C5,0.5,3},{D5,0.5,4},{E5,0.5,5}, {D5,0.5,4},{B4,0.5,2},{G4,0.5,1},{B4,0.5,2},
            {C5,0.5,3},{A4,0.5,1},{B4,0.5,2},{C5,0.5,3}, {B4,0.5,2},{G4,0.5,1},{E4,0.5,1},{G4,0.5,2},
            {A4,0.5,3},{F4,0.5,1},{G4,0.5,2},{A4,0.5,3}, {G4,0.5,2},{E4,0.5,1},{C4,0.5,1},{E4,0.5,2},
            {F4,0.5,3},{A4,0.5,4},{G4,0.5,3},{F4,0.5,2}, {G4,0.5,3},{B4,0.5,4},{D5,0.5,5},{B4,0.5,3},
            {C5,4,4}
        });
        s.dynamics = { {0.0, L"p"}, {16.0, L"mf"}, {32.0, L"p"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l4_fur_elise";
        s.title = L"3-4 贝多芬《致爱丽丝》（经典 A 段）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】每位钢琴学习者的第一首浪漫派名曲！注意右手黑键 D♯5 与左手黑键 G♯3，感受 3/8 拍轻盈流动的接力呼吸感。";
        s.bookIndex = 2; s.defaultBpm = 68; s.beatsPerBar = 3; s.beatUnit = 8;
        // 3/8 bar = 1.5 quarter-note beats; each 16th note = 0.25 quarter beats
        constexpr double s16 = 0.25;
        appendVoice(s, 0, 1.0, {
            // Pickup + Bar 1-4
            {E5,s16,5},{Ds5,s16,4},
            {E5,s16,5},{Ds5,s16,4},{E5,s16,5},{B4,s16,2},{D5,s16,4},{C5,s16,3},
            {A4,0.5,1},{0,s16,0},{C4,s16,1},{E4,s16,2},{A4,s16,4},
            {B4,0.5,5},{0,s16,0},{E4,s16,1},{Gs4,s16,3},{B4,s16,4},
            {C5,0.5,5},{0,s16,0},{E4,s16,1},{E5,s16,5},{Ds5,s16,4},
            // Bar 5-8
            {E5,s16,5},{Ds5,s16,4},{E5,s16,5},{B4,s16,2},{D5,s16,4},{C5,s16,3},
            {A4,0.5,1},{0,s16,0},{C4,s16,1},{E4,s16,2},{A4,s16,4},
            {B4,0.5,5},{0,s16,0},{E4,s16,1},{C5,s16,4},{B4,s16,3},
            {A4,1.0,2}
        });
        // Authentic Left hand arpeggios aligned with bars 2,3,4 and 6,7,8
        appendVoice(s, 1, 3.0, {
            {A2,s16,5,74},{E3,s16,2,68},{A3,s16,1,68}, {0,0.75,0},
            {E2,s16,5,74},{E3,s16,2,68},{Gs3,s16,1,68}, {0,0.75,0},
            {A2,s16,5,74},{E3,s16,2,68},{A3,s16,1,68}, {0,2.25,0},
            {A2,s16,5,74},{E3,s16,2,68},{A3,s16,1,68}, {0,0.75,0},
            {E2,s16,5,74},{E3,s16,2,68},{Gs3,s16,1,68}, {0,0.75,0},
            {A2,s16,5,74},{E3,s16,2,68},{A3,0.5,1,68}
        });
        s.dynamics = { {1.0, L"pp"}, {7.5, L"p"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l5_lullaby";
        s.title = L"3-5 舒伯特《摇篮曲》（连奏与弱奏表达）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】练习右手歌唱般的连奏（Legato）与左右手音量层次：右手温暖清晰（mf），左手像摇篮一样轻柔摇晃（p）。";
        s.bookIndex = 2; s.defaultBpm = 72; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {E4,1.5,3,80},{E4,0.5,3,74},{G4,1,5,82},{E4,1,3,76},
            {D4,1.5,2,78},{C4,0.5,1,72},{D4,2,2,76},
            {E4,1,3,78},{F4,1,4,82},{G4,1,5,84},{E4,1,3,76},
            {D4,3,2,74},{0,1,0},
            {E4,1.5,3,82},{G4,0.5,5,80},{A4,1,5,86},{G4,1,4,80},
            {F4,1.5,3,80},{E4,0.5,2,74},{D4,2,1,76},
            {E4,1,3,78},{C4,1,1,74},{D4,1,2,76},{B3,1,1,72},
            {C4,4,1,76}
        });
        auto rockBar = [&](double b, int root, int fifth, int third) {
            appendVoice(s, 1, b, {
                {root,1,5,62},{fifth,1,1,56},{third,1,3,56},{fifth,1,1,54}
            });
        };
        rockBar(0.0,  C3, G3, E3);
        rockBar(4.0,  G2, G3, D3);
        rockBar(8.0,  C3, G3, E3);
        rockBar(12.0, G2, G3, D3);
        rockBar(16.0, C3, G3, E3);
        rockBar(20.0, F3, C4, A3);
        rockBar(24.0, G2, G3, D3);
        addChord(s, 1, 28.0, 4.0, {C3, E3, G3}, 62);
        s.dynamics = { {0.0, L"p"}, {16.0, L"mf"}, {24.0, L"p"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }
}

} // namespace piano
