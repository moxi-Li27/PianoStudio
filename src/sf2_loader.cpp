#include "sf2_loader.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace piano {

namespace {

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

std::wstring baseFileName(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    std::wstring name = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos) name = name.substr(0, dot);
    return name;
}

} // namespace

bool loadSf2BankFromFile(const std::wstring& filePath,
                         std::unique_ptr<Sf2Bank>& outBank,
                         std::wstring& outError) {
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
            int sustainCb = 1000;
            int releaseTc = -1800;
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
            if (shdr.sampleType & 0x8000) continue;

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
            if (shdr.sampleType == 2 && panVal == 0.0f) panVal = 1.0f;
            else if (shdr.sampleType == 4 && panVal == 0.0f) panVal = -1.0f;
            z.pan = std::clamp(panVal, -1.0f, 1.0f);

            bank->zones.push_back(z);
        }
    }

    if (bank->zones.empty()) {
        outError = L"SF2 中未找到可用钢琴采样区";
        return false;
    }

    outBank = std::move(bank);
    return true;
}

} // namespace piano
