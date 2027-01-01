#pragma once

#include "QzssFrameBits.h"
#include "QzssDcrCodeTables.h"
#include "QzssMessageFormat.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

namespace QzssDcx {
struct Ellipse {
    double latitude=0, longitude=0, majorKm=0, minorKm=0, angle=0;
    bool present=false;
};

struct Message {
    unsigned version=0, country=0, provider=0, hazard=0, messageType=0;
    unsigned severity=0, duration=0, instruction=0, library=0, libraryVersion=0;
    unsigned onsetWeek=0, onsetMinute=0;
    bool targetLayoutSupported=false, jAlert=false, townList=false;
    bool refinementUnsupported=false, evacuationDirection=false;
    unsigned refinementCode=0;
    uint64_t prefectures=0;
    uint16_t towns[4]{};
    unsigned townCount=0;
    uint16_t municipality=0;
    Ellipse ellipse[2]{};
    bool test=false, cleared=false;
};

inline bool isNullMessage(const uint8_t *frame) {
    if (!frame) return false;
    using QzssDcr::getBits;
    using QzssDcr::getBits64;
    return getBits(frame,24,2)==0 && getBits(frame,26,9)==111 &&
           getBits64(frame,35,64)==0 && getBits64(frame,99,47)==0 &&
           getBits64(frame,146,64)==0 && getBits(frame,210,10)==0;
}

inline const char *hazardName(unsigned code) {
    switch (code) {
    case 1: return "危険物質等による空爆";
    case 2: return "危険物質等を用いた情報システム攻撃";
    case 3: return "核兵器による攻撃";
    case 4: return "生物災害";
    case 5: return "化学災害";
    case 6: return "爆発物災害";
    case 7: return "隕石衝突";
    case 8: return "ミサイル攻撃";
    case 9: return "核災害";
    case 10: return "原子力発電所事故";
    case 11: return "放射線災害";
    case 12: return "宇宙デブリ再突入";
    case 13: return "サイレン試験";
    case 14: return "酸性雨";
    case 15: return "大気汚染";
    case 16: return "飲料水汚染";
    case 17: return "ガス漏れ";
    case 18: return "海洋汚染";
    case 19: return "騒音";
    case 20: return "害虫大量発生";
    case 21: return "河川汚染";
    case 22: return "浮遊粉じん";
    case 23: return "紫外線";
    case 24: return "大規模火災";
    case 25: return "消防出動";
    case 26: return "火災ガス";
    case 27: return "森林火災";
    case 28: return "煙・有害ガス";
    case 29: return "悪臭";
    case 30: return "火災危険";
    case 31: return "建物・工場火災";
    case 32: return "降灰";
    case 33: return "雪崩";
    case 34: return "地割れ・陥没";
    case 35: return "土石流";
    case 36: return "地震";
    case 37: return "地磁気・太陽嵐";
    case 38: return "氷河雪崩";
    case 39: return "地滑り";
    case 40: return "溶岩流";
    case 41: return "火砕流";
    case 42: return "吹きだまり";
    case 43: return "潮位・高波";
    case 44: return "津波";
    case 45: return "火山泥流";
    case 46: return "火山噴火";
    case 47: return "高潮・風浪";
    case 48: return "家畜伝染病";
    case 49: return "食品安全警報";
    case 50: return "健康被害";
    case 51: return "パンデミック";
    case 52: return "害虫被害";
    case 53: return "感染リスク";
    case 54: return "建物崩壊";
    case 55: return "緊急通報停止";
    case 56: return "ガス供給停止";
    case 57: return "情報システム停止";
    case 58: return "停電";
    case 59: return "下水未処理放出";
    case 60: return "電話回線停止";
    case 61: return "路面凍結";
    case 62: return "沿岸洪水";
    case 63: return "寒波";
    case 64: return "デレーチョ（直線状風）";
    case 65: return "干ばつ";
    case 66: return "砂嵐";
    case 67: return "流氷・氷山";
    case 68: return "洪水";
    case 69: return "霧";
    case 70: return "雹";
    case 71: return "熱波";
    case 72: return "雷";
    case 73: return "花粉";
    case 74: return "降雨";
    case 75: return "暴風雪";
    case 76: return "降雪";
    case 77: return "暴風雨・雷雨";
    case 78: return "雪解け";
    case 79: return "竜巻";
    case 80: return "熱帯低気圧・ハリケーン";
    case 81: return "風冷え・霜";
    case 82: return "台風";
    case 83: return "ダム決壊";
    case 84: return "堤防決壊";
    case 85: return "不発弾処理";
    case 86: return "工場事故";
    case 87: return "鉱山災害";
    case 88: return "爆弾・弾薬発見";
    case 89: return "デモ";
    case 90: return "危険物事故";
    case 91: return "生命の危険";
    case 92: return "大規模イベント";
    case 93: return "行方不明・誘拐";
    case 94: return "爆発の危険";
    case 95: return "安全上の警報";
    case 96: return "未確認飛行物体";
    case 97: return "未確認動物";
    case 98: return "化学攻撃";
    case 99: return "ゲリラ攻撃";
    case 100: return "ハイジャック";
    case 101: return "銃撃・武器の危険";
    case 102: return "特殊部隊攻撃";
    case 103: return "テロ";
    case 104: return "航空機事故";
    case 105: return "橋梁崩落";
    case 106: return "危険物事故";
    case 107: return "内陸水路事故";
    case 108: return "海上保安事故";
    case 109: return "油流出";
    case 110: return "道路交通事故";
    case 111: return "鉄道事故";
    case 112: return "トンネル事故";
    case 113: return "試験情報";
    default: return nullptr;
    }
}

inline const char *providerName(unsigned provider) {
    switch (provider) {
    case 1: return "Lアラート";
    case 2: return "Jアラート・消防庁";
    case 3: return "Jアラート・関係省庁";
    case 4: return "自治体";
    default: return nullptr;
    }
}

inline const char *instructionText(unsigned code) {
    switch (code) {
    case 0: return "指示なし";
    case 1: case 127: return "直ちに命を守る最善の行動を。";
    case 126: return "DCXの試験配信です。";
    case 128: return "ミサイル発射。建物内か地下へ避難。";
    case 129: return "ミサイル通過。不審物に近づかず警察・消防へ通報。";
    case 130: return "ミサイルは海に落下。不審物に注意。";
    case 131: return "ミサイルは日本へ飛来しない見込み。";
    case 132: return "周辺に落下のおそれ。直ちに建物内か地下へ避難。";
    case 133: return "ミサイル迎撃。破片落下のおそれ。屋内へ避難。";
    case 134: return "周辺にミサイル落下。続報に注意し屋内へ避難。";
    case 135: return "ミサイルは日本へ落下しない見込み。";
    case 255: return "直ちに命を守る最善の行動を。";
    case 256: return "その場で待機。";
    case 257: return "頑丈な建物内・下で待機。";
    case 258: return "3階以上で待機。";
    case 259: return "地下で待機。";
    case 260: return "山で待機。";
    case 261: return "水辺で待機。";
    case 262: return "化学物質を扱う建物で待機。";
    case 263: return "崖など崩れやすい場所で待機。";
    case 512: return "速やかに移動。";
    case 513: return "頑丈な建物内・下へ移動。";
    case 514: return "3階以上へ移動。";
    case 515: return "地下へ移動。";
    case 516: return "山へ移動。";
    case 517: return "水辺へ移動。";
    case 518: return "化学物質を扱う建物へ移動。";
    case 519: return "崖など崩れやすい場所へ移動。";
    case 768: return "接近禁止。";
    case 769: return "頑丈な建物内・下に接近禁止。";
    case 770: return "3階以上に接近禁止。";
    case 771: return "地下に接近禁止。";
    case 772: return "山に接近禁止。";
    case 773: return "水辺に接近禁止。";
    case 774: return "化学物質を扱う建物に接近禁止。";
    case 775: return "崖など崩れやすい場所に接近禁止。";
    default: return nullptr;
    }
}

inline const char *fullInstructionText(unsigned code) {
    switch (code) {
    case 0: return "指示なし";
    case 1: case 127: return "直ちに命を守るための最善の行動を。";
    case 126: return "これはDCXの試験です。";
    case 128: return "ミサイル発射。建物内または地下へ避難。";
    case 129: return "ミサイル通過。避難解除。不審物に近づかず警察・消防へ通報。";
    case 130: return "ミサイルは海に落下。避難解除。不審物に注意。";
    case 131: return "ミサイルは日本に飛来しない見込み。避難解除。";
    case 132: return "直ちに建物内または地下へ避難。";
    case 133: return "ミサイル迎撃。破片落下のおそれ。屋内へ避難。";
    case 134: return "ミサイルが周辺に落下。続報に注意し屋内へ避難。";
    case 135: return "ミサイルは日本に落下しない見込み。避難解除。";
    case 136: return "これはJアラートのテストです。";
    case 255: return "直ちに命を守るための最善の行動を。";
    case 256: return "留まってください。";
    case 257: return "頑丈な建物の中または下で留まってください。";
    case 258: return "3階以上で留まってください。";
    case 259: return "地下で留まってください。";
    case 260: return "山で留まってください。";
    case 261: return "水辺で留まってください。";
    case 262: return "化学物質を扱う建物で留まってください。";
    case 263: return "崖など崩れやすい場所で留まってください。";
    case 512: return "移動してください。";
    case 513: return "頑丈な建物の中または下へ移動してください。";
    case 514: return "3階以上へ移動してください。";
    case 515: return "地下へ移動してください。";
    case 516: return "山へ移動してください。";
    case 517: return "水辺へ移動してください。";
    case 518: return "化学物質を扱う建物へ移動してください。";
    case 519: return "崖など崩れやすい場所へ移動してください。";
    case 768: return "近づかないでください。";
    case 769: return "頑丈な建物の中または下に近づかないでください。";
    case 770: return "3階以上に近づかないでください。";
    case 771: return "地下に近づかないでください。";
    case 772: return "山に近づかないでください。";
    case 773: return "水辺に近づかないでください。";
    case 774: return "化学物質を扱う建物に近づかないでください。";
    case 775: return "崖など崩れやすい場所に近づかないでください。";
    default: return nullptr;
    }
}

inline const char *severityName(unsigned code) {
    switch (code) {
    case 1: return "中程度";
    case 2: return "重大";
    case 3: return "極めて重大";
    default: return nullptr;
    }
}

inline bool decode(const uint8_t *frame,Message &out) {
    using QzssDcr::getBits;
    static constexpr double radii[]={.216,.292,.395,.535,.723,.978,1.322,1.788,2.418,3.269,4.421,5.979,8.085,10.933,14.784,19.992,
        27.035,36.559,49.439,66.855,90.407,122.255,165.324,223.564,302.322,408.824,552.846,747.603,1010.970,1367.116,1848.727,2500};
    out=Message{};
    out.version=getBits(frame,214,6);
    out.messageType=getBits(frame,24,2);
    out.country=getBits(frame,26,9);
    out.provider=getBits(frame,35,5);
    out.hazard=getBits(frame,40,7);
    out.severity=getBits(frame,47,2);
    out.onsetWeek=getBits(frame,49,1);
    out.onsetMinute=getBits(frame,50,14);
    out.duration=getBits(frame,64,2);
    out.library=getBits(frame,66,1);
    out.libraryVersion=getBits(frame,67,3);
    out.instruction=getBits(frame,70,10);
    out.targetLayoutSupported=out.country==111 && out.provider>=1 && out.provider<=4;
    out.jAlert=(out.provider==2 || out.provider==3) && out.targetLayoutSupported;
    if (out.jAlert) {
        out.townList=getBits(frame,146,1)!=0;
        if (out.townList) {
            for (unsigned i=0;i<4;++i) {
                const auto code=static_cast<uint16_t>(getBits(frame,147+i*16,16));
                if (code) out.towns[out.townCount++]=code;
            }
        } else for (unsigned i=0;i<47;++i)
            if (getBits(frame,193-i,1)) out.prefectures|=uint64_t{1}<<i;
    } else if (out.targetLayoutSupported) {
        out.municipality=static_cast<uint16_t>(getBits(frame,146,16));
        auto readEllipse=[&](unsigned first,unsigned latWidth,unsigned lonWidth,unsigned azWidth,double lonOrigin,double lonSpan) {
            Ellipse e;
            const auto lat=getBits(frame,first,latWidth);
            const auto lon=getBits(frame,first+latWidth,lonWidth);
            const auto major=getBits(frame,first+latWidth+lonWidth,5);
            const auto minor=getBits(frame,first+latWidth+lonWidth+5,5);
            const auto azimuth=getBits(frame,first+latWidth+lonWidth+10,azWidth);
            e.present=lat||lon||major||minor||azimuth;
            if (e.present) {
                e.latitude=-90.0+double(lat)*180.0/((uint32_t{1}<<latWidth)-1);
                e.longitude=lonOrigin+double(lon)*lonSpan/((uint32_t{1}<<lonWidth)-1);
                if (e.longitude>180.0) e.longitude-=360.0;
                e.majorKm=radii[major];
                e.minorKm=radii[minor];
                e.angle=-90.0+double(azimuth)*180.0/(uint32_t{1}<<azWidth);
            }
            return e;
        };
        out.ellipse[0]=readEllipse(80,16,17,6,-180.0,360.0);
        if (out.ellipse[0].present) {
            const auto setting=getBits(frame,129,2);
            if (setting==0) {
                static constexpr double latitudeRefinement[]={0,.000343,.000687,.001030,.001373,.001717,.002060,.002403};
                auto refinedRadius=[&](unsigned index,unsigned factor) {
                    const double lower=index?radii[index-1]:0;
                    return radii[index]-(radii[index]-lower)*factor/8.0;
                };
                const auto latitude=getBits(frame,131,3);
                const auto longitude=getBits(frame,134,3);
                const auto major=getBits(frame,137,3);
                const auto minor=getBits(frame,140,3);
                out.ellipse[0].latitude+=latitudeRefinement[latitude];
                out.ellipse[0].longitude+=longitude*360.0/(131071.0*8.0);
                if (out.ellipse[0].longitude>180.0) out.ellipse[0].longitude-=360.0;
                const auto baseMajor=getBits(frame,113,5);
                const auto baseMinor=getBits(frame,118,5);
                out.ellipse[0].majorKm=refinedRadius(baseMajor,major);
                out.ellipse[0].minorKm=refinedRadius(baseMinor,minor);
            } else {
                out.refinementUnsupported=true;
                out.refinementCode=setting;
            }
        }
        if (out.provider==4) {
            out.ellipse[1]=readEllipse(163,17,17,7,45.0,180.0);
            out.evacuationDirection=getBits(frame,162,1)!=0;
        }
    }
    out.test=out.messageType==0 || out.hazard==13 || out.hazard==113 || out.instruction==126 ||
        (out.jAlert && out.instruction==136);
    out.cleared=out.messageType==3 || (out.jAlert &&
        (out.instruction==129 || out.instruction==130 || out.instruction==131 || out.instruction==135));
    return true;
}

inline uint64_t targetKey(const Message &message) {
    uint64_t hash=14695981039346656037ULL;
    auto add=[&](uint64_t value) {
        for (unsigned i=0;i<8;++i) hash=(hash^static_cast<uint8_t>(value>>(i*8)))*1099511628211ULL;
    };
    add(message.country); add(message.provider); add(message.hazard);
    add(message.townList); add(message.prefectures); add(message.municipality);
    for (unsigned i=0;i<message.townCount;++i) add(message.towns[i]);
    for (const auto &ellipse:message.ellipse) if (ellipse.present) {
        add(static_cast<uint64_t>(std::llround((ellipse.latitude+90.0)*1000000.0)));
        add(static_cast<uint64_t>(std::llround((ellipse.longitude+180.0)*1000000.0)));
        add(static_cast<uint64_t>(std::llround(ellipse.majorKm*1000.0)));
        add(static_cast<uint64_t>(std::llround(ellipse.minorKm*1000.0)));
    }
    return hash;
}

inline std::string statusName(const Message &message) {
    if (message.test) return "試験";
    if (message.jAlert && message.cleared && message.messageType!=3) return "避難解除";
    if (message.messageType==3) return message.jAlert?"誤報取消":"解除";
    if (message.messageType==2) return "更新";
    return "警報";
}

struct DcxAreaName { unsigned code; const char *name; };
static constexpr DcxAreaName kDcxAreaNames[] = {
    {1101, "北海道札幌市中央区"},
    {1102, "北海道札幌市北区"},
    {1103, "北海道札幌市東区"},
    {1104, "北海道札幌市白石区"},
    {1105, "北海道札幌市豊平区"},
    {1106, "北海道札幌市南区"},
    {1107, "北海道札幌市西区"},
    {1108, "北海道札幌市厚別区"},
    {1109, "北海道札幌市手稲区"},
    {1110, "北海道札幌市清田区"},
    {1696, "北海道泊村"},
    {1697, "北海道留夜別村"},
    {1698, "北海道留別村"},
    {1699, "北海道紗那村"},
    {1700, "北海道蘂取村"},
    {4101, "宮城県仙台市青葉区"},
    {4102, "宮城県仙台市宮城野区"},
    {4103, "宮城県仙台市若林区"},
    {4104, "宮城県仙台市太白区"},
    {4105, "宮城県仙台市泉区"},
    {11101, "埼玉県さいたま市西区"},
    {11102, "埼玉県さいたま市北区"},
    {11103, "埼玉県さいたま市大宮区"},
    {11104, "埼玉県さいたま市見沼区"},
    {11105, "埼玉県さいたま市中央区"},
    {11106, "埼玉県さいたま市桜区"},
    {11107, "埼玉県さいたま市浦和区"},
    {11108, "埼玉県さいたま市南区"},
    {11109, "埼玉県さいたま市緑区"},
    {11110, "埼玉県さいたま市岩槻区"},
    {12101, "千葉県千葉市中央区"},
    {12102, "千葉県千葉市花見川区"},
    {12103, "千葉県千葉市稲毛区"},
    {12104, "千葉県千葉市若葉区"},
    {12105, "千葉県千葉市緑区"},
    {12106, "千葉県千葉市美浜区"},
    {14101, "神奈川県横浜市鶴見区"},
    {14102, "神奈川県横浜市神奈川区"},
    {14103, "神奈川県横浜市西区"},
    {14104, "神奈川県横浜市中区"},
    {14105, "神奈川県横浜市南区"},
    {14106, "神奈川県横浜市保土ケ谷区"},
    {14107, "神奈川県横浜市磯子区"},
    {14108, "神奈川県横浜市金沢区"},
    {14109, "神奈川県横浜市港北区"},
    {14110, "神奈川県横浜市戸塚区"},
    {14111, "神奈川県横浜市港南区"},
    {14112, "神奈川県横浜市旭区"},
    {14113, "神奈川県横浜市緑区"},
    {14114, "神奈川県横浜市瀬谷区"},
    {14115, "神奈川県横浜市栄区"},
    {14116, "神奈川県横浜市泉区"},
    {14117, "神奈川県横浜市青葉区"},
    {14118, "神奈川県横浜市都筑区"},
    {14131, "神奈川県川崎市川崎区"},
    {14132, "神奈川県川崎市幸区"},
    {14133, "神奈川県川崎市中原区"},
    {14134, "神奈川県川崎市高津区"},
    {14135, "神奈川県川崎市多摩区"},
    {14136, "神奈川県川崎市宮前区"},
    {14137, "神奈川県川崎市麻生区"},
    {14151, "神奈川県相模原市緑区"},
    {14152, "神奈川県相模原市中央区"},
    {14153, "神奈川県相模原市南区"},
    {15101, "新潟県新潟市北区"},
    {15102, "新潟県新潟市東区"},
    {15103, "新潟県新潟市中央区"},
    {15104, "新潟県新潟市江南区"},
    {15105, "新潟県新潟市秋葉区"},
    {15106, "新潟県新潟市南区"},
    {15107, "新潟県新潟市西区"},
    {15108, "新潟県新潟市西蒲区"},
    {22101, "静岡県静岡市葵区"},
    {22102, "静岡県静岡市駿河区"},
    {22103, "静岡県静岡市清水区"},
    {22138, "静岡県浜松市中央区"},
    {22139, "静岡県浜松市浜名区"},
    {22140, "静岡県浜松市天竜区"},
    {23101, "愛知県名古屋市千種区"},
    {23102, "愛知県名古屋市東区"},
    {23103, "愛知県名古屋市北区"},
    {23104, "愛知県名古屋市西区"},
    {23105, "愛知県名古屋市中村区"},
    {23106, "愛知県名古屋市中区"},
    {23107, "愛知県名古屋市昭和区"},
    {23108, "愛知県名古屋市瑞穂区"},
    {23109, "愛知県名古屋市熱田区"},
    {23110, "愛知県名古屋市中川区"},
    {23111, "愛知県名古屋市港区"},
    {23112, "愛知県名古屋市南区"},
    {23113, "愛知県名古屋市守山区"},
    {23114, "愛知県名古屋市緑区"},
    {23115, "愛知県名古屋市名東区"},
    {23116, "愛知県名古屋市天白区"},
    {26101, "京都府京都市北区"},
    {26102, "京都府京都市上京区"},
    {26103, "京都府京都市左京区"},
    {26104, "京都府京都市中京区"},
    {26105, "京都府京都市東山区"},
    {26106, "京都府京都市下京区"},
    {26107, "京都府京都市南区"},
    {26108, "京都府京都市右京区"},
    {26109, "京都府京都市伏見区"},
    {26110, "京都府京都市山科区"},
    {26111, "京都府京都市西京区"},
    {27102, "大阪府大阪市都島区"},
    {27103, "大阪府大阪市福島区"},
    {27104, "大阪府大阪市此花区"},
    {27106, "大阪府大阪市西区"},
    {27107, "大阪府大阪市港区"},
    {27108, "大阪府大阪市大正区"},
    {27109, "大阪府大阪市天王寺区"},
    {27111, "大阪府大阪市浪速区"},
    {27113, "大阪府大阪市西淀川区"},
    {27114, "大阪府大阪市東淀川区"},
    {27115, "大阪府大阪市東成区"},
    {27116, "大阪府大阪市生野区"},
    {27117, "大阪府大阪市旭区"},
    {27118, "大阪府大阪市城東区"},
    {27119, "大阪府大阪市阿倍野区"},
    {27120, "大阪府大阪市住吉区"},
    {27121, "大阪府大阪市東住吉区"},
    {27122, "大阪府大阪市西成区"},
    {27123, "大阪府大阪市淀川区"},
    {27124, "大阪府大阪市鶴見区"},
    {27125, "大阪府大阪市住之江区"},
    {27126, "大阪府大阪市平野区"},
    {27127, "大阪府大阪市北区"},
    {27128, "大阪府大阪市中央区"},
    {27141, "大阪府堺市堺区"},
    {27142, "大阪府堺市中区"},
    {27143, "大阪府堺市東区"},
    {27144, "大阪府堺市西区"},
    {27145, "大阪府堺市南区"},
    {27146, "大阪府堺市北区"},
    {27147, "大阪府堺市美原区"},
    {28101, "兵庫県神戸市東灘区"},
    {28102, "兵庫県神戸市灘区"},
    {28105, "兵庫県神戸市兵庫区"},
    {28106, "兵庫県神戸市長田区"},
    {28107, "兵庫県神戸市須磨区"},
    {28108, "兵庫県神戸市垂水区"},
    {28109, "兵庫県神戸市北区"},
    {28110, "兵庫県神戸市中央区"},
    {28111, "兵庫県神戸市西区"},
    {33101, "岡山県岡山市北区"},
    {33102, "岡山県岡山市中区"},
    {33103, "岡山県岡山市東区"},
    {33104, "岡山県岡山市南区"},
    {34101, "広島県広島市中区"},
    {34102, "広島県広島市東区"},
    {34103, "広島県広島市南区"},
    {34104, "広島県広島市西区"},
    {34105, "広島県広島市安佐南区"},
    {34106, "広島県広島市安佐北区"},
    {34107, "広島県広島市安芸区"},
    {34108, "広島県広島市佐伯区"},
    {40101, "福岡県北九州市門司区"},
    {40103, "福岡県北九州市若松区"},
    {40105, "福岡県北九州市戸畑区"},
    {40106, "福岡県北九州市小倉北区"},
    {40107, "福岡県北九州市小倉南区"},
    {40108, "福岡県北九州市八幡東区"},
    {40109, "福岡県北九州市八幡西区"},
    {40131, "福岡県福岡市東区"},
    {40132, "福岡県福岡市博多区"},
    {40133, "福岡県福岡市中央区"},
    {40134, "福岡県福岡市南区"},
    {40135, "福岡県福岡市西区"},
    {40136, "福岡県福岡市城南区"},
    {40137, "福岡県福岡市早良区"},
    {43101, "熊本県熊本市中央区"},
    {43102, "熊本県熊本市東区"},
    {43103, "熊本県熊本市西区"},
    {43104, "熊本県熊本市南区"},
    {43105, "熊本県熊本市北区"},
};

inline const char *regionName(uint64_t dcxCode) {
    if (const char *name=QzssDcrCodeTables::lookup(QzssDcrCodeTables::Id::LocalGovernment,dcxCode*100ULL,nullptr,0))
        return name;
    const auto *first=kDcxAreaNames;
    const auto *last=kDcxAreaNames+sizeof kDcxAreaNames/sizeof kDcxAreaNames[0];
    const auto *entry=std::lower_bound(first,last,static_cast<unsigned>(dcxCode),
        [](const DcxAreaName &item,unsigned code){return item.code<code;});
    return entry!=last && entry->code==dcxCode?entry->name:nullptr;
}

inline bool format(const Message &message,std::string &output,time_t received,
                   std::vector<std::string> *instructions,std::vector<std::string> *targets) {
    output.clear();
    if (instructions) instructions->clear();
    if (targets) targets->clear();
    char stamp[40]="受信時刻不明";
    if (received) std::strftime(stamp,sizeof stamp,"受信 %m/%d %H:%M:%S",std::localtime(&received));
    output=stamp;
    output+='\n';
    output+="DCX / ";
    if (const char *name=hazardName(message.hazard)) output+=name;
    else output+="災害コード "+std::to_string(message.hazard);
    output+="（"+statusName(message)+"）\n";
    output+="配信元 ";
    if (const char *provider=providerName(message.provider)) output+=provider;
    else output+="コード "+std::to_string(message.provider);
    if (!message.targetLayoutSupported) output+="  国コード "+std::to_string(message.country);
    output+="\n";
    if (message.country==111 && message.libraryVersion==0 &&
        message.instruction!=0 && message.instruction!=126 && message.instruction!=136) {
        const char *text=message.library==1?instructionText(message.instruction):fullInstructionText(message.instruction);
        if (text) {
            output+=std::string(text)+"\n";
            if (instructions) instructions->push_back(text);
        }
    }
    if (message.ellipse[1].present) output+=message.evacuationDirection?"追加範囲へ移動。\n":"追加範囲から離れる。\n";
    if (message.refinementUnsupported)
        output+="楕円補正コード "+std::to_string(message.refinementCode)+" は未対応（中心座標は基本値）。\n";
    auto addTarget=[&](uint64_t code) {
        const char *name=regionName(code);
        std::string line=name?name:"地域コード "+std::to_string(code);
        output+=line+"\n";
        if (targets) targets->push_back(std::move(line));
    };
    if (!message.targetLayoutSupported) {
        output+="対象範囲は未対応（国コード "+std::to_string(message.country)+"／配信元 "+
                std::to_string(message.provider)+"）。元電文を確認。\n";
    } else if (message.jAlert && message.townList) {
        for (unsigned i=0;i<message.townCount;++i) addTarget(message.towns[i]);
    } else if (message.jAlert) {
        if (__builtin_popcountll(message.prefectures)==47) {
            output+="全国\n";
            if (targets) targets->push_back("全国");
        } else for (unsigned p=1;p<=47;++p) if (message.prefectures&(uint64_t{1}<<(p-1))) {
            const char *name=QzssDcrCodeTables::lookup(QzssDcrCodeTables::Id::Prefecture,p,nullptr,0);
            std::string line=name?name:"都道府県コード "+std::to_string(p);
            output+=line+"\n";
            if (targets) targets->push_back(std::move(line));
        }
    } else if (message.municipality) addTarget(message.municipality);
    if (!message.test && !message.cleared && !message.jAlert)
        if (const char *severity=severityName(message.severity)) output+="重大度 "+std::string(severity)+"\n";
    if (received && message.onsetMinute && message.onsetMinute<=10080) {
        tm utc{};
        gmtime_r(&received,&utc);
        utc.tm_mday-=(utc.tm_wday+6)%7;
        utc.tm_mday+=message.onsetWeek*7;
        utc.tm_hour=0;
        utc.tm_min=static_cast<int>(message.onsetMinute)-1;
        utc.tm_sec=0;
        const time_t onset=QzssDcr::utcEpoch(&utc);
        char onsetText[40];
        if (onset && std::strftime(onsetText,sizeof onsetText,"発生見込み %m/%d %H:%M",std::localtime(&onset)))
            output+=std::string(onsetText)+"\n";
    }
    if (message.duration) {
        const char *duration=message.duration==1?"〜6時間":message.duration==2?"6時間〜12時間":"12時間〜24時間";
        output+="継続見込み "+std::string(duration)+"\n";
    }
    for (unsigned i=0;i<2;++i) if (message.ellipse[i].present) {
        const auto &e=message.ellipse[i];
        char line[160];
        std::snprintf(line,sizeof line,"%s中心 %.6f, %.6f\n",i?"追加範囲":"主範囲",e.latitude,e.longitude);
        output+=line;
        std::snprintf(line,sizeof line,"長半径 %.3fkm／短半径 %.3fkm／方位 %.3f°（東基準）\n",e.majorKm,e.minorKm,e.angle);
        output+=line;
    }
    return true;
}
} // namespace QzssDcx

