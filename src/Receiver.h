#pragma once
#include "QzqsmParser.h"
#include "QzssFrameBits.h"
#include "QzssReportId.h"
#include "QzssMessageFormat.h"
#include "QzssDcxMessageFormat.h"
#include "QzssDcrCodeTables.h"
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <algorithm>
#include <iterator>
#include <span>
#include "JmaAreas.h"
#include "AdministrativeWards.h"

struct MapOverlay {
    uint64_t prefectures = 0;
    uint8_t seismicIntensityByPrefecture[48]{};
    uint16_t regionCount = 0;
    uint16_t regionsOutsideJapan = 0;
    double latitude = 0;
    double longitude = 0;
    bool hasCoordinate = false;
    uint8_t coordinateHazard = 0;
    std::vector<const JmaAreas::Area *> details;
    std::vector<QzssDcx::Ellipse> ellipses;
};

namespace MapOverlayBuilder {
using Code = QzssDcrCodeTables::Id;

template<class Visit>
inline void visitAreaPaths(const JmaAreas::Area &area,Visit visit) {
    const bool ward=area.key/10000000==15;
    const auto *paths=ward?AdministrativeWards::paths:JmaAreas::paths;
    if (ward) {
        for (auto offset=area.start;offset<area.end;) {
            const auto pathOffset=offset;
            const int count=paths[offset++];
            visit(pathOffset,paths+offset,count);
            offset+=count*2;
        }
        return;
    }
    for (auto reference=area.start;reference<area.end;++reference) {
        const auto pathOffset=JmaAreas::pathRefs[reference];
        const int count=JmaAreas::paths[pathOffset];
        visit(pathOffset,JmaAreas::paths+pathOffset+1,count);
    }
}

inline bool addDetail(MapOverlay &overlay,unsigned hazard,unsigned code) {
    const uint32_t key=hazard*10000000u+code;
    const std::span<const JmaAreas::Area> areas=hazard==15?
        std::span<const JmaAreas::Area>(AdministrativeWards::areas):
        std::span<const JmaAreas::Area>(JmaAreas::areas);
    const auto area=std::lower_bound(areas.begin(),areas.end(),key,
        [](const auto &item,uint32_t value){return item.key<value;});
    if (area==areas.end() || area->key!=key) return false;
    auto &details=overlay.details;
    const auto *entry=&*area;
    if (std::find(details.begin(),details.end(),entry)==details.end()) {
        details.push_back(entry);
        ++overlay.regionCount;
    }
    return true;
}

inline void addPrefecture(MapOverlay &overlay, unsigned prefecture) {
    if (prefecture>=1 && prefecture<=47) overlay.prefectures |= uint64_t{1} << (prefecture-1);
}

inline void addRange(MapOverlay &overlay, unsigned first, unsigned last) {
    for (unsigned code=first; code<=last; ++code) addPrefecture(overlay,code);
}

inline uint64_t prefecturesForName(std::string_view name) {
    uint64_t mask=0;
    for (unsigned code=1; code<=47; ++code) {
        const char *entry=QzssDcrCodeTables::lookup(Code::Prefecture,code,nullptr,0);
        if (!entry) continue;
        const std::string_view full(entry);
        std::string_view shortName=full;
        if (full.ends_with("県") || full.ends_with("府") || full.ends_with("都")) shortName.remove_suffix(3);
        if (name.find(full)!=name.npos || name.find(shortName)!=name.npos)
            mask |= uint64_t{1} << (code-1);
    }
    const auto includes=[name](std::string_view text) { return name.find(text)!=name.npos; };
    if (includes("北海道") || includes("宗谷") || includes("上川") || includes("留萌") || includes("網走") ||
        includes("北見") || includes("紋別") || includes("根室") || includes("釧路") || includes("十勝") ||
        includes("胆振") || includes("日高") || includes("石狩") || includes("空知") || includes("後志") ||
        includes("渡島") || includes("檜山")) mask |= uint64_t{1} << 0;
    if (includes("東北")) for (unsigned p=2;p<=7;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("関東")) for (unsigned p=8;p<=14;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("北陸")) for (unsigned p=15;p<=18;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("甲信")) for (unsigned p=19;p<=20;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("東海")) for (unsigned p=22;p<=24;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("近畿")) for (unsigned p=25;p<=30;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("中国地方")) for (unsigned p=31;p<=35;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("四国")) for (unsigned p=36;p<=39;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("九州")) for (unsigned p=40;p<=46;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("奄美")) mask|=uint64_t{1}<<45;
    if (includes("沖縄")) mask|=uint64_t{1}<<46;
    if (includes("伊豆諸島") || includes("小笠原")) mask|=uint64_t{1}<<12;
    if (includes("陸奥湾")) mask|=uint64_t{1}<<1;
    if (includes("オホーツク海沿岸")) mask|=uint64_t{1};
    if (includes("伊勢・三河湾")) mask|=uint64_t{1}<<23;
    if (includes("淡路島")) mask|=uint64_t{1}<<27;
    if (includes("隠岐")) mask|=uint64_t{1}<<31;
    if (includes("有明・八代海")) for (unsigned p=40;p<=43;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("壱岐・対馬")) mask|=uint64_t{1}<<41;
    if (includes("種子島") || includes("薩南諸島")) mask|=uint64_t{1}<<45;
    if (includes("東京湾")) { mask|=uint64_t{1}<<11; mask|=uint64_t{1}<<12; mask|=uint64_t{1}<<13; }
    if (includes("九十九里") || includes("外房") || includes("内房") || includes("房総")) mask|=uint64_t{1}<<11;
    if (includes("相模湾") || includes("三浦半島")) mask|=uint64_t{1}<<13;
    if (includes("佐渡")) mask|=uint64_t{1}<<14;
    if (includes("能登") || includes("加賀")) mask|=uint64_t{1}<<16;
    if (includes("若狭")) mask|=uint64_t{1}<<17;
    if (includes("遠州灘")) mask|=uint64_t{1}<<21;
    if (includes("伊勢湾")) { mask|=uint64_t{1}<<22; mask|=uint64_t{1}<<23; }
    if (includes("三河湾")) mask|=uint64_t{1}<<22;
    if (includes("大阪湾")) { mask|=uint64_t{1}<<26; mask|=uint64_t{1}<<27; }
    if (includes("紀伊水道")) { mask|=uint64_t{1}<<29; mask|=uint64_t{1}<<35; mask|=uint64_t{1}<<38; }
    if (includes("瀬戸内海")) for (unsigned p=33;p<=39;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("豊後水道")) { mask|=uint64_t{1}<<37; mask|=uint64_t{1}<<43; }
    if (includes("有明海")) for (unsigned p=41;p<=43;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("八代海")) mask|=uint64_t{1}<<42;
    if (includes("日向灘")) mask|=uint64_t{1}<<44;
    if (includes("薩摩") || includes("大隅")) mask|=uint64_t{1}<<45;
    if (includes("宮古島") || includes("八重山") || includes("大東島")) mask|=uint64_t{1}<<46;
    if (includes("八丈島") || includes("鳥島")) mask|=uint64_t{1}<<12;
    if (includes("日本海中部")) for (unsigned p=15;p<=18;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("日本海西部")) for (unsigned p=31;p<=35;++p) mask|=uint64_t{1}<<(p-1);
    if (includes("山陰")) { mask|=uint64_t{1}<<30; mask|=uint64_t{1}<<31; mask|=uint64_t{1}<<34; }
    if (includes("若狭湾")) mask|=uint64_t{1}<<17;
    if (includes("津軽海峡")) { mask|=uint64_t{1}<<0; mask|=uint64_t{1}<<1; }
    return mask;
}

inline void addNameRegion(MapOverlay &overlay, std::string_view name) {
    if (name.empty()) return;
    ++overlay.regionCount;
    const uint64_t mask=prefecturesForName(name);
    if (mask) overlay.prefectures |= mask;
    else ++overlay.regionsOutsideJapan;
}

inline void addRegionCode(MapOverlay &overlay, Code table, uint64_t code) {
    if (!code) return;
    if (table==Code::WeatherForecastRegion && addDetail(overlay,10,code)) return;
    if (table==Code::TsunamiForecastRegion && addDetail(overlay,5,code)) return;
    if (table==Code::LocalGovernment) {
        if (addDetail(overlay,8,code)) return;
        ++overlay.regionCount;
        const unsigned prefecture=static_cast<unsigned>(code/100000ULL);
        if (prefecture>=1 && prefecture<=47) addPrefecture(overlay,prefecture);
        else ++overlay.regionsOutsideJapan;
        return;
    }
    if (table==Code::FloodForecastRegion) {
        ++overlay.regionCount;
        const char *name=QzssDcrCodeTables::lookup(table,code,nullptr,0);
        const uint64_t prefectures=name?prefecturesForName(name):0;
        if (prefectures) overlay.prefectures|=prefectures;
        else ++overlay.regionsOutsideJapan;
        return;
    }
    const char *name=QzssDcrCodeTables::lookup(table,code,nullptr,0);
    addNameRegion(overlay,name?std::string_view(name):std::string_view{});
}

inline void addEewRegion(MapOverlay &overlay, unsigned code) {
    if (addDetail(overlay,1,code)) return;
    ++overlay.regionCount;
    if (code>=1 && code<=4) addPrefecture(overlay,1);
    else if (code>=5 && code<=16) addPrefecture(overlay,code-3);
    else if (code==17 || code==18 || code==60 || code==61) addPrefecture(overlay,13);
    else if (code>=19 && code<=51) addPrefecture(overlay,code-5);
    else if (code==52) addPrefecture(overlay,46);
    else if (code>=53 && code<=56) addPrefecture(overlay,47);
    else switch (code) {
    case 57: addPrefecture(overlay,1); break;
    case 58: addRange(overlay,2,7); break;
    case 59: addRange(overlay,8,14); break;
    case 62: addRange(overlay,15,18); break;
    case 63: addRange(overlay,19,20); break;
    case 64: addRange(overlay,22,24); break;
    case 65: addRange(overlay,25,30); break;
    case 66: addRange(overlay,31,35); break;
    case 67: addRange(overlay,36,39); break;
    case 68: addRange(overlay,40,46); break;
    case 69: addPrefecture(overlay,46); break;
    case 70: addPrefecture(overlay,47); break;
    case 80: ++overlay.regionsOutsideJapan; break;
    default: ++overlay.regionsOutsideJapan; break;
    }
}

inline void addMarineRegion(MapOverlay &overlay, uint64_t code) {
    if (!code) return;
    if (addDetail(overlay,14,code)) return;
    ++overlay.regionCount;
    const uint64_t before=overlay.prefectures;
    if (const char *name=QzssDcrCodeTables::lookup(Code::MarineForecastRegion,code,nullptr,0))
        overlay.prefectures |= prefecturesForName(name);
    if (code>=1000 && code<1200) addPrefecture(overlay,1);
    if (code==1140 || code==1150) addPrefecture(overlay,2);
    if (code>=2000 && code<3000) addRange(overlay,3,4);
    if (code>=3000 && code<3100) addRange(overlay,8,14);
    if (code==3120) addPrefecture(overlay,5);
    if (code==3130) addPrefecture(overlay,15);
    if (code==3140) addPrefecture(overlay,17);
    if (code>=3200 && code<3300) addRange(overlay,22,24);
    if (code==4010) addRange(overlay,33,39);
    else if (code>=4000 && code<4100) addRange(overlay,36,39);
    if (code>=4100 && code<4200) addRange(overlay,31,35);
    if (code==5000) addRange(overlay,40,42);
    if (code==5100) addRange(overlay,40,43);
    if (code==5120) addPrefecture(overlay,42);
    if (code==5130) { addPrefecture(overlay,42); addPrefecture(overlay,46); }
    if (code>=5200 && code<5300) addRange(overlay,43,46);
    if (code>=6000 && code<6100) addPrefecture(overlay,47);
    if (code==6010) addPrefecture(overlay,46);
    if (overlay.prefectures==before) ++overlay.regionsOutsideJapan;
}

inline bool coordinate(const uint8_t *frame, unsigned firstBit, double &latitude, double &longitude) {
    const unsigned latDegrees=QzssDcr::getBits(frame,firstBit+1,7);
    const unsigned latMinutes=QzssDcr::getBits(frame,firstBit+8,6);
    const unsigned latSeconds=QzssDcr::getBits(frame,firstBit+14,6);
    const unsigned lonDegrees=QzssDcr::getBits(frame,firstBit+21,8);
    const unsigned lonMinutes=QzssDcr::getBits(frame,firstBit+29,6);
    const unsigned lonSeconds=QzssDcr::getBits(frame,firstBit+35,6);
    if (latDegrees>90 || lonDegrees>180 || latMinutes>=60 || lonMinutes>=60 || latSeconds>=60 || lonSeconds>=60)
        return false;
    latitude=latDegrees+(latMinutes+latSeconds/60.0)/60.0;
    longitude=lonDegrees+(lonMinutes+lonSeconds/60.0)/60.0;
    if (QzssDcr::getBit(frame,firstBit)) latitude=-latitude;
    if (QzssDcr::getBit(frame,firstBit+20)) longitude=-longitude;
    return true;
}

inline MapOverlay decode(const uint8_t *frame, uint8_t hazard) {
    MapOverlay overlay;
    if (hazard==2) overlay.hasCoordinate=coordinate(frame,122,overlay.latitude,overlay.longitude);
    else if (hazard==12) overlay.hasCoordinate=coordinate(frame,102,overlay.latitude,overlay.longitude);
    if (overlay.hasCoordinate) overlay.coordinateHazard=hazard;
    switch (hazard) {
    case 1:
        for (unsigned i=0;i<80;++i) if (QzssDcr::getBit(frame,130+i)) addEewRegion(overlay,i+1);
        break;
    case 3:
        for (unsigned i=0;i<16;++i) {
            const unsigned bit=69+i*9;
            const unsigned intensity=QzssDcr::getBits(frame,bit,3);
            if (intensity) {
                const unsigned code=QzssDcr::getBits(frame,bit+3,6);
                if (code) {
                    ++overlay.regionCount;
                    addPrefecture(overlay,code);
                    if (code<=47 && intensity>overlay.seismicIntensityByPrefecture[code])
                        overlay.seismicIntensityByPrefecture[code]=intensity;
                }
            }
        }
        break;
    case 5:
        for (unsigned i=0;i<5;++i) addRegionCode(overlay,Code::TsunamiForecastRegion,QzssDcr::getBits(frame,100+i*26,10));
        break;
    case 6:
        for (unsigned i=0;i<5;++i) addRegionCode(overlay,Code::CoastalRegion,QzssDcr::getBits(frame,77+i*28,7));
        break;
    case 8:
        for (unsigned i=0;i<5;++i) addRegionCode(overlay,Code::LocalGovernment,QzssDcr::getBits(frame,88+i*23,23));
        break;
    case 9:
        for (unsigned i=0;i<4;++i) addRegionCode(overlay,Code::LocalGovernment,QzssDcr::getBits(frame,89+i*29,23));
        break;
    case 10:
        for (unsigned i=0;i<6;++i) addRegionCode(overlay,Code::WeatherForecastRegion,QzssDcr::getBits(frame,61+i*24,19));
        break;
    case 11:
        for (unsigned i=0;i<3;++i) addRegionCode(overlay,Code::FloodForecastRegion,QzssDcr::getBits64(frame,57+i*44,40));
        break;
    case 14:
        for (unsigned i=0;i<8;++i) addMarineRegion(overlay,QzssDcr::getBits(frame,58+i*19,14));
        break;
    default: break;
    }
    return overlay;
}

inline MapOverlay decodeDcx(const QzssDcx::Message &message) {
    MapOverlay overlay;
    using QzssDcrCodeTables::Id;
    auto addMunicipality=[&](unsigned code) {
        if (!addDetail(overlay,15,code*100u))
            addRegionCode(overlay,Id::LocalGovernment,code*100u);
    };
    if (message.targetLayoutSupported && message.jAlert && message.townList) {
        for (unsigned i=0;i<message.townCount;++i)
            addMunicipality(message.towns[i]);
    } else if (message.targetLayoutSupported && message.jAlert) {
        for (unsigned i=0;i<47;++i) if (message.prefectures&(uint64_t{1}<<i)) {
            addPrefecture(overlay,i+1);
            ++overlay.regionCount;
        }
    } else if (message.targetLayoutSupported && message.municipality) {
        addMunicipality(message.municipality);
    }
    for (const auto &ellipse:message.ellipse) if (ellipse.present) {
        overlay.ellipses.push_back(ellipse);
        if (!overlay.hasCoordinate) {
            overlay.latitude=ellipse.latitude;
            overlay.longitude=ellipse.longitude;
            overlay.hasCoordinate=true;
            overlay.coordinateHazard=15;
        }
    }
    return overlay;
}
} // namespace MapOverlayBuilder

inline bool validL1s(const uint8_t *frame) {
    if (frame[0] != 0x53 && frame[0] != 0x9a && frame[0] != 0xc6) return false;
    uint32_t crc = 0;
    for (int i = 0; i < 226; ++i) {
        bool feedback = (crc >> 23) != QzssDcr::getBit(frame, i);
        crc = (crc << 1) & 0xffffff;
        if (feedback) crc ^= 0x864cfb;
    }
    return crc == QzssDcr::getBits(frame, 226, 24);
}

inline unsigned satellite(unsigned id) {
    if (id <= 10) return id ? id : 10;
    if (id >= 55 && id <= 64) return id - 54;
    if (id >= 183 && id <= 192) return id - 182;
    if (id >= 193 && id <= 202) return id - 192;
    return 0;
}

struct Report {
    uint64_t id;
    uint64_t groupKey;
    uint8_t hazard;
    unsigned sv, repeats;
    bool training;
    time_t received;
    std::string text;
    MapOverlay map;
    uint8_t frame[32]{};
    uint32_t started=0;
    time_t issued=0;
    std::vector<std::string> instructions{};
    std::vector<std::string> targets{};
    std::vector<QzssDcr::RegionGroup> regionGroups{};
    bool dcx=false;
    uint8_t dcxProvider=0, dcxMessageType=0, dcxDuration=0;
    bool dcxCleared=false;
    uint64_t dcxTargetKey=0;
    std::string previousBody;
    std::vector<QzssDcr::RegionGroup> previousRegionGroups;
    std::vector<std::string> previousTargets;
    uint8_t unchangedRegionalParts=0;
};

class ReportList {
public:
    static constexpr uint8_t dcxLAlertBit=15, dcxJAlertFireBit=16, dcxJAlertAgencyBit=17;
    static constexpr uint8_t dcxMunicipalBit=18, dcxOtherBit=19;
    static constexpr uint32_t dcxAllMask=
        (uint32_t{1}<<dcxLAlertBit)|(uint32_t{1}<<dcxJAlertFireBit)|
        (uint32_t{1}<<dcxJAlertAgencyBit)|(uint32_t{1}<<dcxMunicipalBit)|
        (uint32_t{1}<<dcxOtherBit);
    static constexpr uint32_t dcxFilterBit(unsigned provider) {
        switch (provider) {
        case 1: return uint32_t{1}<<dcxLAlertBit;
        case 2: return uint32_t{1}<<dcxJAlertFireBit;
        case 3: return uint32_t{1}<<dcxJAlertAgencyBit;
        case 4: return uint32_t{1}<<dcxMunicipalBit;
        default: return uint32_t{1}<<dcxOtherBit;
        }
    }
protected:
    static constexpr unsigned DEFAULT_HISTORY_CAPACITY=32;
    std::vector<Report> history;
    unsigned historyCapacity;
    unsigned head=0;
    void invalidateGroups() { groupsValid=false; }
private:
    struct Group { uint64_t key; std::vector<unsigned> members; };
    mutable bool groupsValid=false;
    mutable std::vector<Group> groups;

    void indexGroups() const {
        if (groupsValid) return;
        groups.clear();
        for (unsigned i=0;i<count;++i) {
            const auto key=at(i).groupKey;
            const auto group=std::find_if(groups.begin(),groups.end(),
                [&](const auto &item){ return item.key==key; });
            if (group==groups.end()) groups.push_back({key,{i}});
            else group->members.push_back(i);
        }
        groupsValid=true;
    }
public:
    explicit ReportList(unsigned capacity=DEFAULT_HISTORY_CAPACITY):history(capacity),historyCapacity(capacity) {}
    bool setCapacity(unsigned capacity) {
        if (!capacity || count) return false;
        try { history.resize(capacity); } catch (...) { return false; }
        historyCapacity=capacity;
        head=0;
        invalidateGroups();
        return true;
    }
    unsigned count=0;
    uint32_t displayMask=0xffffffffu;
    const Report &at(unsigned offset) const { return history[(head + offset) % historyCapacity]; }

    static bool enabled(uint32_t mask,const Report &report) {
        const uint32_t bit=report.dcx
            ?dcxFilterBit(report.dcxProvider)
            :(report.hazard<15?(uint32_t{1}<<report.hazard):0);
        return bit && (mask&bit);
    }

    unsigned groupCount() const {
        indexGroups();
        return groups.size();
    }

    uint64_t groupKey(unsigned groupIndex) const {
        indexGroups();
        return groupIndex<groups.size()?groups[groupIndex].key:0;
    }

    unsigned groupSize(unsigned groupIndex) const {
        indexGroups();
        return groupIndex<groups.size()?groups[groupIndex].members.size():0;
    }

    const Report &groupMember(unsigned groupIndex,unsigned memberIndex) const {
        indexGroups();
        if (groupIndex<groups.size() && memberIndex<groups[groupIndex].members.size())
            return at(groups[groupIndex].members[memberIndex]);
        return history[head];
    }

    unsigned groupRepeats(unsigned groupIndex) const {
        indexGroups();
        unsigned total=0;
        if (groupIndex<groups.size())
            for (unsigned i:groups[groupIndex].members) total+=at(i).repeats;
        return total;
    }

    unsigned groupCoordinateCount(unsigned groupIndex) const {
        indexGroups();
        unsigned total=0;
        if (groupIndex<groups.size())
            for (unsigned i:groups[groupIndex].members) total+=at(i).map.hasCoordinate;
        return total;
    }

    MapOverlay groupMap(unsigned groupIndex,bool excludeRegional=false) const {
        indexGroups();
        MapOverlay combined;
        if (groupIndex>=groups.size()) return combined;
        for (unsigned i:groups[groupIndex].members) {
            const auto &r=at(i);
            const auto &map=r.map;
            if (excludeRegional && !r.dcx && (r.hazard==14 || r.hazard==10)) continue;
            combined.prefectures|=map.prefectures;
            combined.ellipses.insert(combined.ellipses.end(),map.ellipses.begin(),map.ellipses.end());
            for (unsigned p=1;p<=47;++p)
                if (map.seismicIntensityByPrefecture[p]>combined.seismicIntensityByPrefecture[p])
                    combined.seismicIntensityByPrefecture[p]=map.seismicIntensityByPrefecture[p];
            for (auto area:map.details) {
                auto &v=combined.details;
                if (std::find(v.begin(),v.end(),area)==v.end()) v.push_back(area);
                else --combined.regionCount;
            }
            combined.regionCount=static_cast<uint16_t>(combined.regionCount+map.regionCount);
            combined.regionsOutsideJapan=static_cast<uint16_t>(combined.regionsOutsideJapan+map.regionsOutsideJapan);
            if (!combined.hasCoordinate && map.hasCoordinate) {
                combined.latitude=map.latitude;
                combined.longitude=map.longitude;
                combined.hasCoordinate=true;
                combined.coordinateHazard=map.coordinateHazard;
            }
        }
        return combined;
    }

    void setDisplayMask(uint32_t mask) {
        if (displayMask == mask) return;
        displayMask = mask;
        unsigned kept=0;
        for (unsigned i=0;i<count;++i) {
            auto &r=history[(head+i)%historyCapacity];
            if (!enabled(mask,r)) continue;
            if (kept!=i) history[(head+kept)%historyCapacity]=std::move(r);
            ++kept;
        }
        if (count!=kept) invalidateGroups();
        count=kept;
    }

};

class Receiver : public ReportList {
    Qzqsm::Parser parser;
    Qzqsm::Message msg;
    QzssDcr::NankaiPages pending[2]{};
    uint32_t frameSerial=0;
    uint64_t lastFrameId=0;
    unsigned lastFrameRepeats=0;
    bool lastFrameAccepted=false, lastFrameDuplicate=false;
    static uint64_t issueGroupKey(const uint8_t *frame) {
        const unsigned month=QzssDcr::getBits(frame,21,4);
        const unsigned day=QzssDcr::getBits(frame,25,5);
        const unsigned hour=QzssDcr::getBits(frame,30,5);
        const unsigned minute=QzssDcr::getBits(frame,35,6);
        const unsigned classification=QzssDcr::getBits(frame,14,3);
        if (month<1 || month>12 || day<1 || day>31 || hour>23 || minute>59)
            return QzssDcr::reportId(frame);

        return (static_cast<uint64_t>(month)<<20) |
               (static_cast<uint64_t>(day)<<15) | (static_cast<uint64_t>(hour)<<10) |
               (static_cast<uint64_t>(minute)<<4) | classification;
    }

    bool receiveDcx(const uint8_t *frame,uint32_t now) {
        // A valid DCX Null Message means there is no bulletin to display.
        // It is not a decoding failure.
        if (QzssDcx::isNullMessage(frame)) return false;
        QzssDcx::Message decoded;
        if (!QzssDcx::decode(frame,decoded)) { ++failed; return false; }
        // This dashboard decodes Japan's assigned DCX providers and known hazard codes.
        // Do not retain reserved or unsupported CAMF headers as live reports.
        if (!decoded.targetLayoutSupported || !QzssDcx::providerName(decoded.provider) ||
            !QzssDcx::hazardName(decoded.hazard)) {
            ++failed;
            return false;
        }
        if (!(displayMask&dcxFilterBit(decoded.provider))) return false;
        const auto id=QzssDcr::reportId(frame);
        lastFrameId=id;
        for (unsigned i=0;i<count;++i) if (at(i).id==id) {
            auto &duplicate=history[(head+i)%historyCapacity];
            lastFrameDuplicate=true;
            lastFrameRepeats=++duplicate.repeats;
            return false;
        }
        std::string body;
        std::vector<std::string> instructions,targets;
        const time_t received=QzssDcr::receiverTime();
        if (!QzssDcx::format(decoded,body,received,&instructions,&targets) || body.empty()) {
            ++failed;
            return false;
        }
        invalidateGroups();
        head=(head+historyCapacity-1)%historyCapacity;
        if (count<historyCapacity) ++count;
        auto &report=history[head];
        report={};
        report.id=id;
        report.groupKey=id;
        report.hazard=static_cast<uint8_t>(decoded.hazard);
        report.sv=sv;
        report.repeats=1;
        report.training=decoded.test;
        report.received=received;
        report.text=std::move(body);
        report.map=MapOverlayBuilder::decodeDcx(decoded);
        std::memcpy(report.frame,frame,sizeof report.frame);
        report.started=now;
        report.issued=received;
        report.instructions=std::move(instructions);
        report.targets=std::move(targets);
        report.dcx=true;
        report.dcxProvider=static_cast<uint8_t>(decoded.provider);
        report.dcxMessageType=static_cast<uint8_t>(decoded.messageType);
        report.dcxDuration=static_cast<uint8_t>(decoded.duration);
        report.dcxCleared=decoded.cleared;
        report.dcxTargetKey=QzssDcx::targetKey(decoded);
        lastFrameAccepted=true;
        return true;
    }

public:
    unsigned qsm = 0, valid = 0, mt43 = 0, mt44 = 0, badNmea = 0, badFrame = 0, failed = 0;
    unsigned sv = 0, mt = 0;
    uint32_t lastValid = 0, lastQsm = 0, lastMt43 = 0, lastMt44 = 0;
    uint32_t processedFrameSerial() const { return frameSerial; }
    uint64_t processedFrameId() const { return lastFrameId; }
    unsigned processedFrameRepeats() const { return lastFrameRepeats; }
    bool processedFrameAccepted() const { return lastFrameAccepted; }
    bool processedFrameDuplicate() const { return lastFrameDuplicate; }

    void resetInput() {
        parser=Qzqsm::Parser{};
        msg={};
        pending[0]={};
        pending[1]={};
        lastFrameId=0;
        lastFrameRepeats=0;
        lastFrameAccepted=lastFrameDuplicate=false;
    }

    bool importDecoded(Report report) {
        if (!enabled(displayMask,report)) return false;
        for (unsigned i=0;i<count;++i) {
            if (at(i).id==report.id) {
                auto &duplicate=history[(head+i)%historyCapacity];
                ++duplicate.repeats;
                return false;
            }
        }
        invalidateGroups();
        head=(head+historyCapacity-1)%historyCapacity;
        if (count<historyCapacity) ++count;
        history[head]=std::move(report);
        return true;
    }

    bool importRepeat(uint64_t id,unsigned repeats) {
        for (unsigned i=0;i<count;++i) {
            auto &report=history[(head+i)%historyCapacity];
            if (report.id!=id) continue;
            report.repeats=std::max(report.repeats,repeats);
            return true;
        }
        return false;
    }

    // Accept an already reconstructed L1S frame from binary GNSS protocols.
    bool feedFrame(const uint8_t *frame, unsigned satelliteId, uint32_t now, time_t reference=0) {
        using namespace QzssDcr;
        lastFrameId=0;
        lastFrameRepeats=0;
        lastFrameAccepted=lastFrameDuplicate=false;
        if (!frame || !satellite(satelliteId) || !validL1s(frame)) {
            ++badFrame;
            return false;
        }
        ++frameSerial;
        ++valid;
        lastValid = now;
        sv = satellite(satelliteId);
        mt = frame[1] >> 2;
        if (mt==44) {
            ++mt44;
            lastMt44=now;
            lastFrameAccepted=receiveDcx(frame,now);
            return lastFrameAccepted;
        }
        if (mt != 43) return false;
        ++mt43;
        lastMt43 = now;
        const uint8_t hazard = static_cast<uint8_t>(getBits(frame, 17, 4));
        if (!(displayMask & (1u << hazard))) return false;
        auto id = reportId(frame);
        lastFrameId=id;
        for (unsigned i = 0; i < count; ++i) {
            if (at(i).id == id) {
                auto &duplicate=history[(head+i)%historyCapacity];
                lastFrameDuplicate=true;
                lastFrameRepeats=++duplicate.repeats;
                return false;
            }
        }
        std::string body;
        std::vector<std::string> instructions;
        std::vector<std::string> targets;
        std::vector<QzssDcr::RegionGroup> regionGroups;
        const auto issued=issueTime(frame,reference);
        auto *assembly=hazard==4?&pending[getBits(frame,14,3)==7]:nullptr;
        if (!formatDcrMessage(frame, body, issued, assembly, &instructions, &targets, &regionGroups) || body.empty()) {
            if (assembly && assembly->waiting) return false;
            ++failed;
            return false;
        }
        invalidateGroups();
        head = (head + historyCapacity - 1) % historyCapacity;
        if (count < historyCapacity) ++count;
        auto &report = history[head];
        report = {id, issueGroupKey(frame), hazard, sv, 1, getBits(frame, 14, 3) == 7,
                  receiverTime(), std::move(body), MapOverlayBuilder::decode(frame,hazard)};
        std::memcpy(report.frame,frame,sizeof report.frame);
        report.started=now;
        report.issued=issued;
        report.instructions=std::move(instructions);
        report.targets=std::move(targets);
        report.regionGroups=std::move(regionGroups);
        lastFrameAccepted=true;
        return true;
    }

    // True only for a newly decoded bulletin.
    bool feed(uint8_t byte, uint32_t now, time_t reference=0) {
        using namespace QzssDcr;
        auto result = parser.feed(byte, msg);
        if (result == Qzqsm::Result::None) return false;
        if (result == Qzqsm::Result::BadChecksum || result == Qzqsm::Result::BadFormat) {
            ++badNmea;
            return false;
        }
        ++qsm;
        lastQsm = now;
        if (result == Qzqsm::Result::Empty) return false;
        return feedFrame(msg.frame,msg.satelliteId,now,reference);
    }
};
