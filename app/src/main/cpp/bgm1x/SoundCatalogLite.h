// ff-audio1x: 소리 분류가 없는 기본판에서 SoundCatalog 대신 쓰는 최소 구현 (빌드 옵션 FFBGM_SOUND_LAB 이 꺼졌을 때).
//
// 사용자 분류·볼륨·나온 소리 목록·분류 파일·롬 전체 소리 목록은 없다. 모든 질의는 "자동 판단, 볼륨 100%" 를 돌려준다.
// 남기는 것은 스트림(STRM) 연출 감지에 필요한 STRM 데이터 위치뿐이다: 게임이 카트에서 읽는 롬 위치가
// 어느 STRM 인지 알아야 그 소리가 나오는 동안 배속을 멈출 수 있다. 위치 계산은 64비트로, SDAT 머리에 적힌 크기 안에서만 한다.
#ifndef SOUNDCATALOGLITE_H
#define SOUNDCATALOGLITE_H

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#ifdef FFBGM_DESMUME
#include "ffbgm_glue.h"
#else
#include "types.h"
#endif

class SoundCatalog
{
public:
    enum Kind
    {
        Kind_Unknown = -2,
        Kind_Auto = -1,
        Kind_None = 0,
        Kind_Bgm = 1,
        Kind_Jingle = 2,
        Kind_Cutscene = 3,
        Kind_Sfx = 4,
    };
    enum Type
    {
        Type_Seq = 0,
        Type_Ssar = 1,
        Type_Strm = 2,
    };
    struct SeqEntry
    {
        int sdat = 0, index = 0;
        std::string name;
    };
    struct SsarSeq
    {
        std::string name;
    };
    struct SsarArc
    {
        int sdat = 0, index = 0;
        std::string name;
        std::vector<SsarSeq> seqs;
    };
    struct StrmEntry
    {
        int sdat = 0, index = 0;
        melonDS::u32 fileOff = 0, fileSize = 0, dataOff = 0;
        std::string name;
    };

    // 롬에서 STRM 데이터 위치만 모은다
    void index(const melonDS::u8* rom, melonDS::u32 romlen, bool = true)
    {
        strms.clear();
        if (!rom || romlen < 0x200) return;
        static const melonDS::u8 magic[6] = {'S', 'D', 'A', 'T', 0xFF, 0xFE};
        auto rd16 = [](const melonDS::u8* p) { return (melonDS::u32)(p[0] | (p[1] << 8)); };
        auto rd32 = [](const melonDS::u8* p) { melonDS::u32 v; std::memcpy(&v, p, 4); return v; };
        int sdatNo = 0;
        for (const melonDS::u8* it = rom;;)
        {
            it = std::search(it, rom + romlen, magic, magic + 6);
            if (it == rom + romlen) break;
            const melonDS::u8* sd = it;
            it += 4;
            const melonDS::u64 romLeft = (melonDS::u64)(rom + romlen - sd);
            if (romLeft < 0x40) break;
            const melonDS::u64 left = std::min<melonDS::u64>(romLeft, rd32(sd + 8));
            if (left < 0x40) continue;
            const melonDS::u64 infoOff = rd32(sd + 0x18), fatOff = rd32(sd + 0x20);
            if (infoOff + 0x40 > left || fatOff + 0x10 > left || std::memcmp(sd + infoOff, "INFO", 4) != 0) continue;
            const melonDS::u8* info = sd + infoOff;
            const melonDS::u8* fat = sd + fatOff;
            const melonDS::u32 fatCount = rd32(fat + 8);
            const melonDS::u32 base = (melonDS::u32)(sd - rom);
            const int thisSdat = sdatNo++;
            const melonDS::u32 rec = rd32(info + 8 + 4 * 7);  // INFO 7 번째 기록 = STRM
            if (!rec || infoOff + rec + 4 > left) continue;
            const melonDS::u32 count = std::min<melonDS::u32>(rd32(info + rec), 0x10000);
            for (melonDS::u32 i = 0; i < count; i++)
            {
                if (infoOff + rec + 8 + 4ull * i > left) break;
                const melonDS::u32 e = rd32(info + rec + 4 + 4 * i);
                if (!e || infoOff + e + 8 > left) continue;
                const melonDS::u32 id = rd16(info + e);
                if (id >= fatCount || fatOff + 12 + 16ull * id + 8 > left) continue;
                const melonDS::u64 off = rd32(fat + 12 + 16 * id), size = rd32(fat + 12 + 16 * id + 4);
                if (off >= left || size > left - off || size < 0x40) continue;
                const melonDS::u8* f = sd + off;
                if (std::memcmp(f, "STRM", 4) != 0) continue;
                const melonDS::u32 dataOff = rd32(f + 0x28);
                if (dataOff >= size) continue;
                StrmEntry s;
                s.sdat = thisSdat;
                s.index = (int)i;
                s.fileOff = base + (melonDS::u32)off;
                s.fileSize = (melonDS::u32)size;
                s.dataOff = dataOff;
                strms.push_back(s);
            }
        }
        std::sort(strms.begin(), strms.end(),
                  [](const StrmEntry& a, const StrmEntry& b) { return a.fileOff + a.dataOff < b.fileOff + b.dataOff; });
    }
    const StrmEntry* findStrmData(melonDS::u32 addr) const
    {
        auto it = std::upper_bound(strms.begin(), strms.end(), addr,
                                   [](melonDS::u32 a, const StrmEntry& r) { return a < r.fileOff + r.dataOff; });
        if (it == strms.begin()) return nullptr;
        --it;
        return addr < it->fileOff + it->fileSize ? &*it : nullptr;
    }
    static std::string strmKey(const StrmEntry& e)
    {
        return "strm:" + std::to_string(e.sdat) + ":" + std::to_string(e.index);
    }

    // 소리 분류가 없으므로 항상 자동 판단·기본 볼륨
    using Reader = std::function<bool(melonDS::u32 off, melonDS::u32 len, melonDS::u8* out)>;
    void setReader(Reader) {}
    void setStorageDir(const std::string&) {}
    bool load() { return false; }
    const SeqEntry* findSeq(melonDS::u32) const { return nullptr; }
    const SsarArc* findSsar(const melonDS::u8*, melonDS::u32, melonDS::u32, int& seqNo) const { seqNo = -1; return nullptr; }
    static std::string seqKey(const SeqEntry&) { return {}; }
    static std::string ssarKey(const SsarArc&, int) { return {}; }
    int noteSeen(const std::string&, int, const std::string&, int autoKind) { return autoKind; }
    bool collecting() const { return false; }
    melonDS::u32 seenVersion() const { return 0; }
    int userKind(const std::string&) const { return Kind_Auto; }
    int volume(const std::string&) const { return 100; }
    bool readRom(melonDS::u32, melonDS::u32, std::vector<melonDS::u8>&) const { return false; }
    static float perceivedGain(float percent)
    {
        // 사람이 듣는 크기에 맞춘 배율 (SoundCatalog 와 같은 식, 효과음 볼륨에도 쓴다)
        return percent <= 0.0f ? 0.0f : std::pow(percent / 100.0f, 1.661f);
    }

private:
    std::vector<StrmEntry> strms;  // 데이터 시작 위치 순
};

#endif // SOUNDCATALOGLITE_H
