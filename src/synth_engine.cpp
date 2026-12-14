#include "synth_engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>

namespace piano {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

// Fast xorshift32 for hammer felt transient
inline float fastNoise(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return (static_cast<float>(state & 0xFFFFu) / 32768.0f) - 1.0f;
}

inline float timecentsToSec(int16_t tc) {
    if (tc <= -12000) return 0.001f;
    float s = std::pow(2.0f, static_cast<float>(tc) / 1200.0f);
    return std::clamp(s, 0.001f, 30.0f);
}

inline float centibelsToGain(int16_t cb) {
    if (cb <= 0) return 1.0f;
    return std::pow(10.0f, -static_cast<float>(cb) / 200.0f);
}

#pragma pack(push, 1)
struct Sf2PresetHdr {
    char name[20];
    uint16_t preset;
    uint16_t bank;
    uint16_t bagNdx;
    uint32_t library;
    uint32_t genre;
    uint32_t morphology;
};
struct Sf2Bag {
    uint16_t genNdx;
    uint16_t modNdx;
};
struct Sf2Gen {
    uint16_t genOper;
    union {
        struct { uint8_t lo; uint8_t hi; } range;
        int16_t shAmount;
        uint16_t wAmount;
    } amount;
};
struct Sf2InstHdr {
    char name[20];
    uint16_t bagNdx;
};
struct Sf2SampleHdr {
    char name[20];
    uint32_t start;
    uint32_t end;
    uint32_t startLoop;
    uint32_t endLoop;
    uint32_t sampleRate;
    uint8_t originalPitch;
    int8_t pitchCorrection;
    uint16_t sampleLink;
    uint16_t sampleType;
};
#pragma pack(pop)

// Extract filename without extension from path
std::wstring baseFileName(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    std::wstring name = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos) name = name.substr(0, dot);
    return name;
}

} // namespace

// ============================================================================
// StereoReverb
// ============================================================================
void PianoSynthEngine::StereoReverb::init(int sampleRate) {
    float scale = static_cast<float>(sampleRate) / 44100.0f;
    static const int kCombSizesL[kNumCombs] = { 1116, 1188, 1277, 1356 };
    static const int kCombSizesR[kNumCombs] = { 1139, 1211, 1300, 1379 };
    static const int kApSizesL[kNumAllpass] = { 225, 556 };
    static const int kApSizesR[kNumAllpass] = { 248, 579 };

    for (int i = 0; i < kNumCombs; ++i) {
        combL[i].size = std::clamp(static_cast<int>(kCombSizesL[i] * scale), 64, kMaxBuf - 1);
        combR[i].size = std::clamp(static_cast<int>(kCombSizesR[i] * scale), 64, kMaxBuf - 1);
        combL[i].feedback = 0.80f;
        combR[i].feedback = 0.80f;
        combL[i].damp = 0.30f;
        combR[i].damp = 0.30f;
    }
    for (int i = 0; i < kNumAllpass; ++i) {
        apL[i].size = std::clamp(static_cast<int>(kApSizesL[i] * scale), 32, 1023);
        apR[i].size = std::clamp(static_cast<int>(kApSizesR[i] * scale), 32, 1023);
    }
    reset();
}

void PianoSynthEngine::StereoReverb::reset() {
    for (int i = 0; i < kNumCombs; ++i) {
        std::memset(combL[i].buf, 0, sizeof(combL[i].buf));
        std::memset(combR[i].buf, 0, sizeof(combR[i].buf));
        combL[i].idx = 0;
        combR[i].idx = 0;
        combL[i].filterStore = 0.0f;
        combR[i].filterStore = 0.0f;
    }
    for (int i = 0; i < kNumAllpass; ++i) {
        std::memset(apL[i].buf, 0, sizeof(apL[i].buf));
        std::memset(apR[i].buf, 0, sizeof(apR[i].buf));
        apL[i].idx = 0;
        apR[i].idx = 0;
    }
}

void PianoSynthEngine::StereoReverb::process(float inL, float inR, float& outL, float& outR) {
    float input = (inL + inR) * 0.15f;
    float sumL = 0.0f;
    float sumR = 0.0f;

    for (int i = 0; i < kNumCombs; ++i) {
        auto& cL = combL[i];
        float oL = cL.buf[cL.idx];
        cL.filterStore = oL * (1.0f - cL.damp) + cL.filterStore * cL.damp;
        cL.buf[cL.idx] = input + cL.filterStore * cL.feedback;
        if (++cL.idx >= cL.size) cL.idx = 0;
        sumL += oL;

        auto& cR = combR[i];
        float oR = cR.buf[cR.idx];
        cR.filterStore = oR * (1.0f - cR.damp) + cR.filterStore * cR.damp;
        cR.buf[cR.idx] = input + cR.filterStore * cR.feedback;
        if (++cR.idx >= cR.size) cR.idx = 0;
        sumR += oR;
    }

    for (int i = 0; i < kNumAllpass; ++i) {
        auto& aL = apL[i];
        float bL = aL.buf[aL.idx];
        aL.buf[aL.idx] = sumL + bL * 0.5f;
        sumL = bL - sumL;
        if (++aL.idx >= aL.size) aL.idx = 0;

        auto& aR = apR[i];
        float bR = aR.buf[aR.idx];
        aR.buf[aR.idx] = sumR + bR * 0.5f;
        sumR = bR - sumR;
        if (++aR.idx >= aR.size) aR.idx = 0;
    }

    outL = sumL;
    outR = sumR;
}

// ============================================================================
// PianoSynthEngine
// ============================================================================
PianoSynthEngine::PianoSynthEngine() {
    reverb_.init(44100);
    reverbSampleRate_ = 44100;
}

PianoSynthEngine::~PianoSynthEngine() {
    activeBankPtr_.store(nullptr, std::memory_order_seq_cst);
    std::lock_guard<std::mutex> lock(bankMutex_);
    activeBankOwner_.reset();
    retiredBanks_.clear();
}

void PianoSynthEngine::setSampleRate(int sampleRate) {
    if (sampleRate < 8000 || sampleRate > 192000) return;
    sampleRate_.store(sampleRate, std::memory_order_release);
}

void PianoSynthEngine::pushCmd(uint8_t type, uint8_t d1, uint8_t d2) {
    std::lock_guard<std::mutex> lock(pushMutex_);
    int head = cmdHead_.load(std::memory_order_relaxed);
    int next = (head + 1) % kCmdQueueSize;
    if (next == cmdTail_.load(std::memory_order_acquire)) {
        return; // queue full
    }
    cmdQueue_[head] = SynthCmd{ type, d1, d2 };
    cmdHead_.store(next, std::memory_order_release);
}

void PianoSynthEngine::noteOn(uint8_t note, uint8_t velocity) {
    if (velocity == 0) {
        noteOff(note);
        return;
    }
    pushCmd(1, note, velocity);
}

void PianoSynthEngine::noteOff(uint8_t note) {
    pushCmd(2, note, 0);
}

void PianoSynthEngine::controlChange(uint8_t cc, uint8_t value) {
    pushCmd(3, cc, value);
}

void PianoSynthEngine::allNotesOff() {
    pushCmd(4, 0, 0);
}

bool PianoSynthEngine::hasSoundFont() const {
    return activeBankPtr_.load(std::memory_order_acquire) != nullptr;
}

std::wstring PianoSynthEngine::loadedSoundFontPath() const {
    std::lock_guard<std::mutex> lock(bankMutex_);
    return activeBankOwner_ ? activeBankOwner_->filePath : L"";
}

std::wstring PianoSynthEngine::activeSoundName() const {
    std::lock_guard<std::mutex> lock(bankMutex_);
    if (activeBankOwner_) return L"SF2: " + activeBankOwner_->name;
    switch (static_cast<BuiltinTimbre>(builtinTimbre_.load(std::memory_order_relaxed))) {
        case BuiltinTimbre::ElectricPiano: return L"内置 · 复古电钢琴 (Rhodes)";
        case BuiltinTimbre::ConcertOrgan:  return L"内置 · 音乐厅管风琴";
        case BuiltinTimbre::WarmGrand:
        default:                           return L"内置 · 温暖三角钢琴";
    }
}

void PianoSynthEngine::swapActiveBank(std::unique_ptr<Sf2Bank> nextBank) {
    std::lock_guard<std::mutex> lock(bankMutex_);
    activeBankPtr_.store(nextBank.get(), std::memory_order_seq_cst);
    if (activeBankOwner_) {
        uint64_t snapEpoch = renderEpoch_.load(std::memory_order_seq_cst);
        retiredBanks_.push_back(RetiredBank{ std::move(activeBankOwner_), snapEpoch });
    }
    activeBankOwner_ = std::move(nextBank);
    reclaimRetiredBanksLocked();
}

void PianoSynthEngine::reclaimRetiredBanksLocked() {
    uint64_t curEpoch = renderEpoch_.load(std::memory_order_seq_cst);
    auto it = retiredBanks_.begin();
    while (it != retiredBanks_.end()) {
        // Safe to destroy on non-audio thread iff audio thread was quiescent at retirement
        // OR has exited the render() call that was active at retirement.
        bool wasQuiescent = ((it->retiredEpoch & 1ULL) == 0ULL);
        bool passedEpoch  = (curEpoch > it->retiredEpoch);
        if (wasQuiescent || passedEpoch) {
            it = retiredBanks_.erase(it);
        } else {
            ++it;
        }
    }
}

void PianoSynthEngine::reclaimRetiredBanks() {
    std::lock_guard<std::mutex> lock(bankMutex_);
    reclaimRetiredBanksLocked();
}

size_t PianoSynthEngine::retiredBankCount() const {
    std::lock_guard<std::mutex> lock(bankMutex_);
    return retiredBanks_.size();
}

void PianoSynthEngine::unloadSoundFont() {
    swapActiveBank(nullptr);
    allNotesOff();
}

// Minimal, robust SoundFont 2 (.sf2) parser supporting standard Grand Piano soundfonts
bool PianoSynthEngine::loadSoundFont(const std::wstring& filePath, std::wstring& outError) {
    // Open file using wide path via _wfopen
    FILE* fp = _wfopen(filePath.c_str(), L"rb");
    if (!fp) {
        outError = L"无法打开 SF2 文件";
        return false;
    }
    fseek(fp, 0, SEEK_END);
    long fileSizeLong = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fileSizeLong < 64) {
        fclose(fp);
        outError = L"SF2 文件过小或损坏";
        return false;
    }

    std::vector<uint8_t> data(static_cast<size_t>(fileSizeLong));
    size_t readCount = fread(data.data(), 1, data.size(), fp);
    fclose(fp);
    if (readCount != data.size()) {
        outError = L"读取 SF2 文件失败";
        return false;
    }

    auto matchFourCC = [&](size_t off, const char* id) -> bool {
        return off + 4 <= data.size() && std::memcmp(data.data() + off, id, 4) == 0;
    };
    auto readU32 = [&](size_t off) -> uint32_t {
        uint32_t v = 0;
        if (off + 4 <= data.size()) std::memcpy(&v, data.data() + off, 4);
        return v;
    };

    if (!matchFourCC(0, "RIFF") || !matchFourCC(8, "sfbk")) {
        outError = L"不是有效的 SoundFont 2 (.sf2) 格式";
        return false;
    }

    std::vector<Sf2PresetHdr> phdrs;
    std::vector<Sf2Bag> pbags;
    std::vector<Sf2Gen> pgens;
    std::vector<Sf2InstHdr> insts;
    std::vector<Sf2Bag> ibags;
    std::vector<Sf2Gen> igens;
    std::vector<Sf2SampleHdr> shdrs;
    const uint8_t* smplPtr = nullptr;
    uint32_t smplBytes = 0;

    size_t pos = 12;
    while (pos + 8 <= data.size()) {
        uint32_t chunkSize = readU32(pos + 4);
        size_t chunkStart = pos + 8;
        size_t chunkEnd = std::min(data.size(), chunkStart + static_cast<size_t>(chunkSize));

        if (matchFourCC(pos, "LIST") && chunkStart + 4 <= chunkEnd) {
            size_t subPos = chunkStart + 4;
            while (subPos + 8 <= chunkEnd) {
                uint32_t subSize = readU32(subPos + 4);
                size_t subData = subPos + 8;
                size_t subEnd = std::min(chunkEnd, subData + static_cast<size_t>(subSize));

                if (matchFourCC(subPos, "smpl")) {
                    smplPtr = data.data() + subData;
                    smplBytes = static_cast<uint32_t>(subEnd - subData);
                } else if (matchFourCC(subPos, "phdr")) {
                    size_t n = (subEnd - subData) / sizeof(Sf2PresetHdr);
                    phdrs.resize(n);
                    if (n > 0) std::memcpy(phdrs.data(), data.data() + subData, n * sizeof(Sf2PresetHdr));
                } else if (matchFourCC(subPos, "pbag")) {
                    size_t n = (subEnd - subData) / sizeof(Sf2Bag);
                    pbags.resize(n);
                    if (n > 0) std::memcpy(pbags.data(), data.data() + subData, n * sizeof(Sf2Bag));
                } else if (matchFourCC(subPos, "pgen")) {
                    size_t n = (subEnd - subData) / sizeof(Sf2Gen);
                    pgens.resize(n);
                    if (n > 0) std::memcpy(pgens.data(), data.data() + subData, n * sizeof(Sf2Gen));
                } else if (matchFourCC(subPos, "inst")) {
                    size_t n = (subEnd - subData) / sizeof(Sf2InstHdr);
                    insts.resize(n);
                    if (n > 0) std::memcpy(insts.data(), data.data() + subData, n * sizeof(Sf2InstHdr));
                } else if (matchFourCC(subPos, "ibag")) {
                    size_t n = (subEnd - subData) / sizeof(Sf2Bag);
                    ibags.resize(n);
                    if (n > 0) std::memcpy(ibags.data(), data.data() + subData, n * sizeof(Sf2Bag));
                } else if (matchFourCC(subPos, "igen")) {
                    size_t n = (subEnd - subData) / sizeof(Sf2Gen);
                    igens.resize(n);
                    if (n > 0) std::memcpy(igens.data(), data.data() + subData, n * sizeof(Sf2Gen));
                } else if (matchFourCC(subPos, "shdr")) {
                    size_t n = (subEnd - subData) / sizeof(Sf2SampleHdr);
                    shdrs.resize(n);
                    if (n > 0) std::memcpy(shdrs.data(), data.data() + subData, n * sizeof(Sf2SampleHdr));
                }

                subPos = subEnd + (subSize & 1u);
            }
        }
        pos = chunkEnd + (chunkSize & 1u);
    }

    if (!smplPtr || smplBytes < 4 || phdrs.size() < 2 || insts.size() < 2 || shdrs.size() < 2) {
        outError = L"SF2 缺少必需的采样或音色元数据";
        return false;
    }

    // Pick Piano preset: prefer Bank 0 Preset 0, else first valid preset
    size_t chosenPreset = 0;
    for (size_t i = 0; i + 1 < phdrs.size(); ++i) {
        if (phdrs[i].bank == 0 && phdrs[i].preset == 0) {
            chosenPreset = i;
            break;
        }
    }

    auto bank = std::make_unique<Sf2Bank>();
    bank->name = baseFileName(filePath);
    bank->filePath = filePath;
    size_t numSamples = smplBytes / 2;
    bank->pcmSamples.resize(numSamples);
    std::memcpy(bank->pcmSamples.data(), smplPtr, numSamples * 2);

    // Inspect preset bags to find instruments referenced
    uint16_t pbagStart = phdrs[chosenPreset].bagNdx;
    uint16_t pbagEnd   = phdrs[chosenPreset + 1].bagNdx;

    struct InstRef {
        int instIdx = -1;
        int keyLo = 0, keyHi = 127;
        int velLo = 0, velHi = 127;
        int coarseTuneAdd = 0;
        int fineTuneAdd = 0;
        int attenAdd = 0;
        int panAdd = 0;
    };
    std::vector<InstRef> instRefs;
    InstRef globalPRef{};

    for (uint16_t pb = pbagStart; pb < pbagEnd && static_cast<size_t>(pb) + 1 < pbags.size(); ++pb) {
        uint16_t g0 = pbags[pb].genNdx;
        uint16_t g1 = pbags[pb + 1].genNdx;
        InstRef ref = globalPRef;
        bool hasInst = false;
        for (uint16_t g = g0; g < g1 && g < pgens.size(); ++g) {
            uint16_t op = pgens[g].genOper;
            if (op == 43) { ref.keyLo = pgens[g].amount.range.lo; ref.keyHi = pgens[g].amount.range.hi; }
            else if (op == 44) { ref.velLo = pgens[g].amount.range.lo; ref.velHi = pgens[g].amount.range.hi; }
            else if (op == 51) ref.coarseTuneAdd += pgens[g].amount.shAmount;
            else if (op == 52) ref.fineTuneAdd += pgens[g].amount.shAmount;
            else if (op == 48) ref.attenAdd += pgens[g].amount.shAmount;
            else if (op == 17) ref.panAdd += pgens[g].amount.shAmount;
            else if (op == 41) { ref.instIdx = pgens[g].amount.wAmount; hasInst = true; }
        }
        if (hasInst) {
            instRefs.push_back(ref);
        } else if (pb == pbagStart) {
            globalPRef = ref;
        }
    }

    // Parse zones of each referenced instrument
    for (const auto& iref : instRefs) {
        if (iref.instIdx < 0 || static_cast<size_t>(iref.instIdx + 1) >= insts.size()) continue;
        uint16_t ibStart = insts[iref.instIdx].bagNdx;
        uint16_t ibEnd   = insts[iref.instIdx + 1].bagNdx;

        struct GenState {
            int keyLo = 0, keyHi = 127;
            int velLo = 0, velHi = 127;
            int startOff = 0, endOff = 0, startLoopOff = 0, endLoopOff = 0;
            int startCoarse = 0, endCoarse = 0, startLoopCoarse = 0, endLoopCoarse = 0;
            int attackTc = -12000;
            int decayTc = 2000;
            int sustainCb = 1000; // default decay to silent
            int releaseTc = -1800; // ~0.35s
            int rootOverride = -1;
            int coarseTune = 0;
            int fineTune = 0;
            int sampleMode = 0;
            int attenCb = 0;
            int pan = 0;
            int sampleId = -1;
        };

        GenState globalI{};
        for (uint16_t ib = ibStart; ib < ibEnd && static_cast<size_t>(ib) + 1 < ibags.size(); ++ib) {
            uint16_t g0 = ibags[ib].genNdx;
            uint16_t g1 = ibags[ib + 1].genNdx;
            GenState st = globalI;
            st.sampleId = -1;

            for (uint16_t g = g0; g < g1 && g < igens.size(); ++g) {
                uint16_t op = igens[g].genOper;
                int16_t sh = igens[g].amount.shAmount;
                switch (op) {
                    case 0:  st.startOff = sh; break;
                    case 1:  st.endOff = sh; break;
                    case 2:  st.startLoopOff = sh; break;
                    case 3:  st.endLoopOff = sh; break;
                    case 4:  st.startCoarse = sh; break;
                    case 12: st.endCoarse = sh; break;
                    case 17: st.pan = sh; break;
                    case 34: st.attackTc = sh; break;
                    case 36: st.decayTc = sh; break;
                    case 37: st.sustainCb = sh; break;
                    case 38: st.releaseTc = sh; break;
                    case 43: st.keyLo = igens[g].amount.range.lo; st.keyHi = igens[g].amount.range.hi; break;
                    case 44: st.velLo = igens[g].amount.range.lo; st.velHi = igens[g].amount.range.hi; break;
                    case 45: st.startLoopCoarse = sh; break;
                    case 48: st.attenCb = sh; break;
                    case 50: st.endLoopCoarse = sh; break;
                    case 51: st.coarseTune = sh; break;
                    case 52: st.fineTune = sh; break;
                    case 53: st.sampleId = igens[g].amount.wAmount; break;
                    case 54: st.sampleMode = sh; break;
                    case 58: st.rootOverride = sh; break;
                    default: break;
                }
            }

            if (st.sampleId < 0) {
                if (ib == ibStart) globalI = st;
                continue;
            }
            if (static_cast<size_t>(st.sampleId) >= shdrs.size() - 1) continue;

            const auto& shdr = shdrs[st.sampleId];
            if (shdr.sampleType & 0x8000) continue; // ROM sample unsupported

            Sf2Zone z{};
            z.keyLo = std::max(st.keyLo, iref.keyLo);
            z.keyHi = std::min(st.keyHi, iref.keyHi);
            z.velLo = std::max(st.velLo, iref.velLo);
            z.velHi = std::min(st.velHi, iref.velHi);
            if (z.keyLo > z.keyHi || z.velLo > z.velHi) continue;

            int64_t sStart = static_cast<int64_t>(shdr.start) + st.startOff + static_cast<int64_t>(st.startCoarse) * 32768;
            int64_t sEnd   = static_cast<int64_t>(shdr.end) + st.endOff + static_cast<int64_t>(st.endCoarse) * 32768;
            int64_t lStart = static_cast<int64_t>(shdr.startLoop) + st.startLoopOff + static_cast<int64_t>(st.startLoopCoarse) * 32768;
            int64_t lEnd   = static_cast<int64_t>(shdr.endLoop) + st.endLoopOff + static_cast<int64_t>(st.endLoopCoarse) * 32768;

            sStart = std::clamp<int64_t>(sStart, 0, static_cast<int64_t>(numSamples) - 1);
            sEnd   = std::clamp<int64_t>(sEnd, sStart + 1, static_cast<int64_t>(numSamples));
            lStart = std::clamp<int64_t>(lStart, sStart, sEnd - 1);
            lEnd   = std::clamp<int64_t>(lEnd, lStart + 1, sEnd);

            z.sampleStart = static_cast<uint32_t>(sStart);
            z.sampleEnd   = static_cast<uint32_t>(sEnd);
            z.loopStart   = static_cast<uint32_t>(lStart);
            z.loopEnd     = static_cast<uint32_t>(lEnd);
            z.sampleRate  = (shdr.sampleRate > 0) ? shdr.sampleRate : 44100;
            z.rootKey     = (st.rootOverride >= 0 && st.rootOverride <= 127)
                            ? st.rootOverride
                            : ((shdr.originalPitch <= 127) ? shdr.originalPitch : 60);
            z.coarseTune    = st.coarseTune + iref.coarseTuneAdd;
            z.fineTuneCents = st.fineTune + iref.fineTuneAdd + shdr.pitchCorrection;
            z.sampleMode    = st.sampleMode;
            z.attackSec     = timecentsToSec(static_cast<int16_t>(st.attackTc));
            z.decaySec      = std::max(0.15f, timecentsToSec(static_cast<int16_t>(st.decayTc)));
            z.sustainLevel  = (st.sustainCb >= 960) ? 0.0f : centibelsToGain(static_cast<int16_t>(st.sustainCb));
            z.releaseSec    = std::clamp(timecentsToSec(static_cast<int16_t>(st.releaseTc)), 0.08f, 3.0f);
            z.attenuationGain = centibelsToGain(static_cast<int16_t>(std::max(0, st.attenCb + iref.attenAdd)));

            float panVal = static_cast<float>(st.pan + iref.panAdd) / 500.0f;
            if (shdr.sampleType == 2 && panVal == 0.0f) panVal = 1.0f;       // rightSample
            else if (shdr.sampleType == 4 && panVal == 0.0f) panVal = -1.0f; // leftSample
            z.pan = std::clamp(panVal, -1.0f, 1.0f);

            bank->zones.push_back(z);
        }
    }

    if (bank->zones.empty()) {
        outError = L"SF2 中未找到可用钢琴采样区";
        return false;
    }

    swapActiveBank(std::move(bank));
    allNotesOff();
    return true;
}

float PianoSynthEngine::applyVelocityCurve(uint8_t velocity) const {
    float x = std::clamp(static_cast<float>(velocity) / 127.0f, 0.02f, 1.0f);
    auto curve = static_cast<VelocityCurve>(velocityCurve_.load(std::memory_order_relaxed));
    switch (curve) {
        case VelocityCurve::Light:  return std::pow(x, 0.72f);
        case VelocityCurve::Heavy:  return std::pow(x, 1.45f);
        case VelocityCurve::Normal:
        default:                    return std::pow(x, 1.05f);
    }
}

int PianoSynthEngine::allocateVoice() {
    for (int i = 0; i < kMaxVoices; ++i) {
        if (!voices_[i].active) return i;
    }
    // Steal oldest releasing voice first, else oldest quietest voice
    int best = 0;
    uint64_t bestScore = UINT64_MAX;
    for (int i = 0; i < kMaxVoices; ++i) {
        const auto& v = voices_[i];
        uint64_t score = v.age;
        if (v.stage == Voice::EnvStage::Release || v.stage == Voice::EnvStage::QuickKill) {
            score /= 4;
        }
        if (score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

void PianoSynthEngine::triggerNoteOn(uint8_t rawNote, uint8_t velocity, const Sf2Bank* bank) {
    int sr = sampleRate_.load(std::memory_order_relaxed);
    int tr = transpose_.load(std::memory_order_relaxed);
    int note = std::clamp(static_cast<int>(rawNote) + tr, 0, 127);
    float velGain = applyVelocityCurve(velocity);

    // Softly re-trigger if exact same rawNote is already sounding to avoid muddiness
    for (auto& v : voices_) {
        if (v.active && v.rawNote == rawNote && v.stage != Voice::EnvStage::QuickKill) {
            v.stage = Voice::EnvStage::QuickKill;
            v.held = false;
            v.sustained = false;
        }
    }

    if (bank && !bank->zones.empty()) {
        int matched = 0;
        for (const auto& z : bank->zones) {
            if (note >= z.keyLo && note <= z.keyHi && velocity >= z.velLo && velocity <= z.velHi) {
                int idx = allocateVoice();
                auto& v = voices_[idx];
                v = Voice{};
                v.active = true;
                v.held = true;
                v.sustained = false;
                v.useSf2 = true;
                v.midiNote = static_cast<uint8_t>(note);
                v.rawNote = rawNote;
                v.zone = &z;
                v.age = ++voiceCounter_;
                v.samplePos = static_cast<double>(z.sampleStart);

                double semitones = static_cast<double>(note - z.rootKey + z.coarseTune)
                                 + static_cast<double>(z.fineTuneCents) / 100.0;
                v.sampleStep = (static_cast<double>(z.sampleRate) / static_cast<double>(sr))
                             * std::pow(2.0, semitones / 12.0);

                // Velocity-sensitive warm lowpass filter (soft touch = mellow felt, loud touch = open bright)
                float brightCutoff = 1400.0f + velGain * velGain * 14000.0f;
                float rc = 1.0f / (kTwoPi * std::min(brightCutoff, static_cast<float>(sr) * 0.45f));
                float dt = 1.0f / static_cast<float>(sr);
                v.lpCoeff = std::clamp(dt / (rc + dt), 0.08f, 1.0f);
                v.lpState = 0.0f;

                // Stereo pan law
                float panAngle = (z.pan * 0.5f + 0.5f) * (kPi * 0.5f);
                float baseGain = velGain * z.attenuationGain * 0.88f;
                v.gainL = baseGain * std::cos(panAngle);
                v.gainR = baseGain * std::sin(panAngle);

                v.stage = Voice::EnvStage::Attack;
                v.env = 0.0f;
                v.attackRate = 1.0f / std::max(1.0f, z.attackSec * static_cast<float>(sr));
                v.decayCoeff = std::exp(-4.6f / std::max(0.05f, z.decaySec * static_cast<float>(sr)));
                v.sustainLevel = z.sustainLevel;
                v.releaseCoeff = std::exp(-6.2f / std::max(0.06f, z.releaseSec * static_cast<float>(sr)));

                if (++matched >= 4) break; // safety cap per keypress (stereo = 2)
            }
        }
        if (matched > 0) return;
    }

    // Built-in 3-timbre synthesizer (Warm Grand / Vintage Electric Piano / Concert Organ)
    int idx = allocateVoice();
    auto& v = voices_[idx];
    v = Voice{};
    v.active = true;
    v.held = true;
    v.sustained = false;
    v.useSf2 = false;
    v.midiNote = static_cast<uint8_t>(note);
    v.rawNote = rawNote;
    v.age = ++voiceCounter_;
    v.rngState = 0x9E3779B9u ^ static_cast<uint32_t>(note * 2654435761u + voiceCounter_);

    auto timbre = static_cast<BuiltinTimbre>(builtinTimbre_.load(std::memory_order_relaxed));
    double freq = 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0);
    float pitchFactor = std::clamp(static_cast<float>(note - 21) / 87.0f, 0.0f, 1.0f);
    float bright = 0.35f + 0.65f * velGain;

    v.numPartials = 0;
    float ampSum = 0.0f;

    if (timbre == BuiltinTimbre::ElectricPiano) {
        // Vintage Rhodes tine-bell + warm rounded fundamental
        static const double kRatios[5]  = { 1.0, 2.0, 3.0, 4.0, 7.0 };
        static const float  kWeights[5] = { 1.00f, 0.24f, 0.14f, 0.05f, 0.16f };
        float baseDecaySec = 6.2f * std::pow(0.18f, pitchFactor);
        for (int p = 0; p < 5; ++p) {
            double pf = freq * kRatios[p];
            if (pf >= static_cast<double>(sr) * 0.44) break;
            v.partialPhase[p] = 0.0f;
            v.partialInc[p] = static_cast<float>(kTwoPi * pf / static_cast<double>(sr));
            float w = kWeights[p] * (p == 4 ? (0.4f + 0.9f * velGain * velGain) : std::pow(bright, p * 0.45f));
            v.partialAmp[p] = w;
            ampSum += w;
            float pDecay = (p == 4) ? 0.19f : (baseDecaySec / (1.0f + p * 0.75f));
            v.partialDecay[p] = std::exp(-4.5f / std::max(0.05f, pDecay * static_cast<float>(sr)));
            v.numPartials++;
        }
        double unisonFreq = freq * 1.0012; // lush Rhodes stereo shimmer
        v.unisonInc = static_cast<float>(kTwoPi * unisonFreq / static_cast<double>(sr));
        v.unisonPhase = 0.5f;
        v.hammerEnv = 0.06f * velGain;
        v.attackRate = 1.0f / std::max(1.0f, 0.0035f * static_cast<float>(sr));
        v.releaseCoeff = std::exp(-6.5f / (0.34f * static_cast<float>(sr)));
    } else if (timbre == BuiltinTimbre::ConcertOrgan) {
        // Classic Baroque drawbar pipe organ (sustains evenly while held, clean pipe release)
        static const double kRatios[6]  = { 0.5, 1.0, 2.0, 3.0, 4.0, 6.0 };
        static const float  kWeights[6] = { 0.42f, 1.00f, 0.62f, 0.26f, 0.28f, 0.10f };
        for (int p = 0; p < 6; ++p) {
            double pf = freq * kRatios[p];
            if (pf < 25.0 || pf >= static_cast<double>(sr) * 0.44) continue;
            int slot = v.numPartials;
            v.partialPhase[slot] = 0.0f;
            v.partialInc[slot] = static_cast<float>(kTwoPi * pf / static_cast<double>(sr));
            v.partialAmp[slot] = kWeights[p];
            ampSum += kWeights[p];
            v.partialDecay[slot] = 1.0f; // continuous pipe airflow while key is held!
            v.numPartials++;
        }
        double unisonFreq = freq * 1.0007; // gentle pipe chorus celeste
        v.unisonInc = static_cast<float>(kTwoPi * unisonFreq / static_cast<double>(sr));
        v.unisonPhase = 0.2f;
        v.hammerEnv = 0.0f;
        v.attackRate = 1.0f / std::max(1.0f, 0.018f * static_cast<float>(sr));
        v.releaseCoeff = std::exp(-6.5f / (0.16f * static_cast<float>(sr)));
    } else {
        // Warm Acoustic Concert Grand
        double bCoeff = 0.00012 * std::pow(2.0, (static_cast<double>(note) - 48.0) / 24.0);
        bCoeff = std::clamp(bCoeff, 0.00004, 0.0035);
        float baseDecaySec = 7.5f * std::pow(0.11f, pitchFactor);
        static const float kBaseWeights[kMaxPartials] = { 1.00f, 0.52f, 0.28f, 0.16f, 0.10f, 0.06f, 0.035f };
        for (int p = 0; p < kMaxPartials; ++p) {
            double n = static_cast<double>(p + 1);
            double pf = freq * n * std::sqrt(1.0 + bCoeff * n * n);
            if (pf >= static_cast<double>(sr) * 0.44) break;

            v.partialPhase[p] = 0.0f;
            v.partialInc[p] = static_cast<float>(kTwoPi * pf / static_cast<double>(sr));
            float w = kBaseWeights[p] * std::pow(bright, static_cast<float>(p) * 0.65f);
            if (note < 48 && (p == 1 || p == 2)) w *= 1.35f;
            v.partialAmp[p] = w;
            ampSum += w;

            float partialDecaySec = baseDecaySec / (1.0f + static_cast<float>(p) * 0.85f);
            v.partialDecay[p] = std::exp(-4.5f / std::max(0.06f, partialDecaySec * static_cast<float>(sr)));
            v.numPartials++;
        }
        double unisonFreq = freq * 1.00042;
        v.unisonInc = static_cast<float>(kTwoPi * unisonFreq / static_cast<double>(sr));
        v.unisonPhase = 0.35f;
        v.hammerEnv = 0.18f * velGain * (0.6f + 0.4f * pitchFactor);
        v.attackRate = 1.0f / std::max(1.0f, (0.0022f - 0.0012f * velGain) * static_cast<float>(sr));
        v.releaseCoeff = std::exp(-6.5f / (0.28f * static_cast<float>(sr)));
    }
    if (ampSum > 0.0f) {
        for (int p = 0; p < v.numPartials; ++p) v.partialAmp[p] /= ampSum;
    }
    v.hammerLp = 0.0f;

    // Stereo positioning from player's seat: bass left (-0.38) to treble right (+0.38)
    float pan = (pitchFactor - 0.5f) * 0.76f;
    float panAngle = (pan * 0.5f + 0.5f) * (kPi * 0.5f);
    float gain = (timbre == BuiltinTimbre::ConcertOrgan ? (0.24f + 0.14f * velGain) : (velGain * 0.42f));
    v.gainL = gain * std::cos(panAngle);
    v.gainR = gain * std::sin(panAngle);

    v.stage = Voice::EnvStage::Attack;
    v.env = 0.0f;
}

void PianoSynthEngine::triggerNoteOff(uint8_t rawNote) {
    for (auto& v : voices_) {
        if (v.active && v.rawNote == rawNote && v.held) {
            v.held = false;
            if (sustainDown_) {
                v.sustained = true;
            } else {
                v.stage = Voice::EnvStage::Release;
            }
        }
    }
}

void PianoSynthEngine::triggerSustain(bool down) {
    sustainDown_ = down;
    if (!down) {
        for (auto& v : voices_) {
            if (v.active && !v.held && v.sustained) {
                v.sustained = false;
                v.stage = Voice::EnvStage::Release;
            }
        }
    }
}

void PianoSynthEngine::processPendingCommands(const Sf2Bank* bank) {
    int tail = cmdTail_.load(std::memory_order_relaxed);
    int head = cmdHead_.load(std::memory_order_acquire);
    while (tail != head) {
        const SynthCmd cmd = cmdQueue_[tail];
        tail = (tail + 1) % kCmdQueueSize;
        cmdTail_.store(tail, std::memory_order_release);

        if (cmd.type == 1) {
            triggerNoteOn(cmd.d1, cmd.d2, bank);
        } else if (cmd.type == 2) {
            triggerNoteOff(cmd.d1);
        } else if (cmd.type == 3) {
            if (cmd.d1 == 64) {
                triggerSustain(cmd.d2 >= 64);
            } else if (cmd.d1 == 120 || cmd.d1 == 123) {
                for (auto& v : voices_) {
                    if (v.active) v.stage = Voice::EnvStage::QuickKill;
                }
                sustainDown_ = false;
            }
        } else if (cmd.type == 4) {
            for (auto& v : voices_) {
                if (v.active) v.stage = Voice::EnvStage::QuickKill;
            }
            sustainDown_ = false;
        }
    }
}

void PianoSynthEngine::render(float* interleavedStereo, int numFrames) {
    std::memset(interleavedStereo, 0, static_cast<size_t>(numFrames) * 2 * sizeof(float));

    // Lock-free real-time epoch entry (even -> odd). Zero locks, zero allocs, zero frees!
    struct ScopedRenderEpoch {
        std::atomic<uint64_t>& epoch;
        explicit ScopedRenderEpoch(std::atomic<uint64_t>& e) : epoch(e) {
            epoch.fetch_add(1, std::memory_order_seq_cst);
        }
        ~ScopedRenderEpoch() {
            epoch.fetch_add(1, std::memory_order_release);
        }
    } epochGuard(renderEpoch_);

    int sr = sampleRate_.load(std::memory_order_relaxed);
    if (sr != reverbSampleRate_) {
        reverb_.init(sr);
        reverbSampleRate_ = sr;
    }

    const Sf2Bank* bank = activeBankPtr_.load(std::memory_order_acquire);
    if (bank != lastRenderedBank_) {
        // Safely detach any SF2 voices referencing the retired bank before accessing zones
        for (auto& v : voices_) {
            if (v.useSf2) {
                v.active = false;
                v.zone = nullptr;
            }
        }
        lastRenderedBank_ = bank;
    }

    processPendingCommands(bank);

    float masterVol = masterVolume_.load(std::memory_order_relaxed);
    float revMix = reverbAmount_.load(std::memory_order_relaxed);
    float quickKillCoeff = std::exp(-6.0f / (0.006f * static_cast<float>(sr)));
    float hammerDecay = std::exp(-5.0f / (0.011f * static_cast<float>(sr)));

    int liveVoices = 0;

    for (auto& v : voices_) {
        if (!v.active) continue;
        if (v.useSf2 && (!bank || !v.zone)) {
            v.active = false;
            continue;
        }
        liveVoices++;

        if (v.useSf2) {
            const auto& z = *v.zone;
            const int16_t* pcm = bank->pcmSamples.data();
            const double loopLen = static_cast<double>(z.loopEnd - z.loopStart);
            const bool canLoop = (z.sampleMode == 1) || (z.sampleMode == 3 && (v.held || v.sustained));

            for (int f = 0; f < numFrames; ++f) {
                uint32_t i0 = static_cast<uint32_t>(v.samplePos);
                if (i0 + 1 >= z.sampleEnd) {
                    if (canLoop && loopLen > 1.0) {
                        while (v.samplePos >= static_cast<double>(z.loopEnd)) {
                            v.samplePos -= loopLen;
                        }
                        i0 = static_cast<uint32_t>(v.samplePos);
                    } else {
                        v.active = false;
                        break;
                    }
                }
                double frac = v.samplePos - static_cast<double>(i0);
                // 4-point cubic Hermite interpolation for silky aliasing-free piano pitch-shifting
                uint32_t im1 = (i0 > z.sampleStart) ? (i0 - 1) : i0;
                uint32_t i1 = i0 + 1;
                if (canLoop && i1 >= z.loopEnd) i1 = z.loopStart;
                uint32_t i2 = i1 + 1;
                if (canLoop && i2 >= z.loopEnd) i2 = z.loopStart;
                else if (i2 >= z.sampleEnd) i2 = z.sampleEnd - 1;

                float y0 = static_cast<float>(pcm[im1]);
                float y1 = static_cast<float>(pcm[i0]);
                float y2 = static_cast<float>(pcm[i1]);
                float y3 = static_cast<float>(pcm[i2]);
                float t = static_cast<float>(frac);
                float c0 = y1;
                float c1 = 0.5f * (y2 - y0);
                float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
                float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                float s = (((c3 * t + c2) * t + c1) * t + c0) * (1.0f / 32768.0f);

                // Smooth velocity-dependent warmth filter
                v.lpState += v.lpCoeff * (s - v.lpState);
                s = v.lpState;

                v.samplePos += v.sampleStep;
                if (canLoop && loopLen > 1.0 && v.samplePos >= static_cast<double>(z.loopEnd)) {
                    v.samplePos -= loopLen;
                }

                // Envelope
                switch (v.stage) {
                    case Voice::EnvStage::Attack:
                        v.env += v.attackRate;
                        if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Voice::EnvStage::Decay; }
                        break;
                    case Voice::EnvStage::Decay:
                        v.env = v.sustainLevel + (v.env - v.sustainLevel) * v.decayCoeff;
                        if (v.env <= 0.00025f && v.sustainLevel <= 0.0001f) { v.active = false; }
                        break;
                    case Voice::EnvStage::Sustain:
                        break;
                    case Voice::EnvStage::Release:
                        v.env *= v.releaseCoeff;
                        if (v.env < 0.00025f) { v.active = false; }
                        break;
                    case Voice::EnvStage::QuickKill:
                        v.env *= quickKillCoeff;
                        if (v.env < 0.0003f) { v.active = false; }
                        break;
                }

                float sampleOut = s * v.env;
                interleavedStereo[f * 2]     += sampleOut * v.gainL;
                interleavedStereo[f * 2 + 1] += sampleOut * v.gainR;
                if (!v.active) break;
            }
        } else {
            // Built-in warm acoustic piano model
            for (int f = 0; f < numFrames; ++f) {
                float sum = 0.0f;
                for (int p = 0; p < v.numPartials; ++p) {
                    sum += std::sin(v.partialPhase[p]) * v.partialAmp[p];
                    v.partialPhase[p] += v.partialInc[p];
                    if (v.partialPhase[p] >= kTwoPi) v.partialPhase[p] -= kTwoPi;
                    v.partialAmp[p] *= v.partialDecay[p];
                }
                // Warm detuned unison string on fundamental
                sum += std::sin(v.unisonPhase) * (v.partialAmp[0] * 0.42f);
                v.unisonPhase += v.unisonInc;
                if (v.unisonPhase >= kTwoPi) v.unisonPhase -= kTwoPi;

                // Soft felt hammer strike transient
                if (v.hammerEnv > 0.0005f) {
                    float n = fastNoise(v.rngState);
                    v.hammerLp = v.hammerLp * 0.72f + n * 0.28f;
                    sum += v.hammerLp * v.hammerEnv;
                    v.hammerEnv *= hammerDecay;
                }

                // Envelope
                switch (v.stage) {
                    case Voice::EnvStage::Attack:
                        v.env += v.attackRate;
                        if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Voice::EnvStage::Decay; }
                        break;
                    case Voice::EnvStage::Decay:
                    case Voice::EnvStage::Sustain:
                        if (v.partialAmp[0] < 0.0004f) v.active = false;
                        break;
                    case Voice::EnvStage::Release:
                        v.env *= v.releaseCoeff;
                        if (v.env < 0.0003f) v.active = false;
                        break;
                    case Voice::EnvStage::QuickKill:
                        v.env *= quickKillCoeff;
                        if (v.env < 0.0004f) v.active = false;
                        break;
                }

                float sampleOut = sum * v.env;
                interleavedStereo[f * 2]     += sampleOut * v.gainL;
                interleavedStereo[f * 2 + 1] += sampleOut * v.gainR;
                if (!v.active) break;
            }
        }
    }

    activeVoices_.store(liveVoices, std::memory_order_relaxed);

    // Stereo reverb + master gain + soft-clip limiter
    for (int f = 0; f < numFrames; ++f) {
        float l = interleavedStereo[f * 2];
        float r = interleavedStereo[f * 2 + 1];

        if (revMix > 0.001f) {
            float rl = 0.0f, rr = 0.0f;
            reverb_.process(l, r, rl, rr);
            l += rl * revMix;
            r += rr * revMix;
        }

        l *= masterVol;
        r *= masterVol;

        // Gentle soft limiter prevents digital clipping on dense 10-finger chords
        interleavedStereo[f * 2]     = std::tanh(l);
        interleavedStereo[f * 2 + 1] = std::tanh(r);
    }
}

} // namespace piano
