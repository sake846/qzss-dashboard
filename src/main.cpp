#include <M5Unified.h>
#include <Preferences.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>
#include <vector>
#include "LiveReports.h"
#include "DemoReports.h"
#include "RegionalDisplay.h"
#include "JapanMapData.h"
#include "SurroundingMapData.h"

uint32_t QzssDcr::receiverMillis() { return millis(); }

namespace {
Receiver rx;
LiveReports live;
ReportList visible;
DemoReports demoReports;
bool demo=false;
bool mapPicker=false;
bool browsing=false;
uint32_t lastTurn=0, lastExpiry=0;
constexpr unsigned intervals[]={0,5,10,15,30,60};
unsigned intervalIndex=3;
const ReportList &view() {
    if (demo) return demoReports;
    if (browsing) return rx;
    return visible;
}
HardwareSerial gps(1);
M5Canvas canvas(&M5.Display);
lgfx::LovyanGFX *surface=&M5.Display;
lgfx::LovyanGFX &lcd() { return *surface; }
unsigned selected = 0, page = 0;
bool dirty = true, seen = false, synced = false, settingsMode = false, gpsFix = false;
double gpsLatitude = 0, gpsLongitude = 0;
uint32_t lastByte, lastConfig, lastDraw;
struct TextLine {
    std::string text;
    bool title;
    uint32_t color=0;
    std::string stamp{};
    RegionalDisplay::Category category{};
    std::string right{};
};
std::vector<RegionalDisplay::Warning> warnings;
std::vector<TextLine> lines;
std::string issue;
constexpr uint32_t buttonBg=0x204159, rule=0x29475c;
constexpr int rows = 16;
constexpr uint32_t bg = 0x091622, panel = 0x112739, ink = 0xf2f6fc;
constexpr uint32_t muted = 0x9ab6c9, green = 0x49e3bb, amber = 0xffbf61;
constexpr uint32_t infoBlue=0x65d4ff;
constexpr uint32_t warningRed=0xff8c1a, advisoryGold=0xffe033, clearGreen=0x82c7a5;

uint32_t categoryColor(RegionalDisplay::Category c) {
    if (c.cleared || c.cancelled) return clearGreen;
    const auto code=c.code;
    if (c.hazard==10) {
        if (code>=1 && code<=7) return warningRed;
        if (code==21 || code==22 || code==23) return advisoryGold;
        return infoBlue;
    }
    // All named MT43 marine warnings, including wind and fog, are warnings.
    if ((code>=10 && code<=12) || (code>=20 && code<=23)) return warningRed;
    return infoBlue;
}

uint32_t strongerColor(uint32_t a,uint32_t b) {
    for (auto color:{warningRed,advisoryGold,infoBlue,clearGreen,muted})
        if (a==color || b==color) return color;
    return 0;
}

uint32_t floodColor(unsigned level) {
    if (level==1) return clearGreen;
    if (level==2) return advisoryGold;
    if (level==3 || level==4) return warningRed;
    return infoBlue;
}

// Preview operational colors in the demo without changing the training flag.
bool useTrainingColors(const Report &r) {
    return r.training && !demo;
}

uint32_t reportColor(const Report &r,unsigned prefecture=0) {
    using QzssDcr::getBits;
    if (useTrainingColors(r)) return muted;
    const auto *f=r.frame;
    if (getBits(f,41,2)==2) return clearGreen;
    switch (r.hazard) {
    case 1: return warningRed;
    case 4: {
        const auto code=getBits(f,53,4);
        if (code==4) return warningRed;
        if (code==5) return advisoryGold;
        if (code==6) return clearGreen;
        break;
    }
    case 5: {
        const auto code=getBits(f,80,4);
        if (code==1 || code==2) return clearGreen;
        if ((code>=3 && code<=5) || code==15) return warningRed;
        for (unsigned i=0;i<3;++i)
            if (getBits(f,53+i*9,9)==123) return advisoryGold;
        break;
    }
    case 6: {
        const auto code=getBits(f,53,3);
        if (code>=1 && code<=3) return warningRed;
        if (code==4) return advisoryGold;
        break;
    }
    case 8: {
        const auto code=getBits(f,69,7);
        if (code==14 || code==15 || code==24 || code==25 || code==52 || code==62) return warningRed;
        if (code==12 || code==13 || code==22 || code==23 || code==36) return advisoryGold;
        break;
    }
    case 9: return advisoryGold;
    case 11: {
        uint32_t color=0;
        for (unsigned i=0;i<3;++i) {
            const auto river=QzssDcr::getBits64(f,57+44*i,40);
            if (!river || (prefecture && river/10000000000ULL!=prefecture)) continue;
            color=strongerColor(color,floodColor(getBits(f,53+44*i,4)));
        }
        if (color) return color;
        break;
    }
    }
    return infoBlue;
}
constexpr uint16_t allHazards = (1u<<1)|(1u<<2)|(1u<<3)|(1u<<4)|(1u<<5)|(1u<<6)|
                                (1u<<8)|(1u<<9)|(1u<<10)|(1u<<11)|(1u<<12)|(1u<<14);
struct FilterOption { uint8_t hazard; const char *label; };
constexpr FilterOption filterOptions[] = {
    {1,"緊急地震速報"}, {2,"地震情報（震源）"}, {3,"地震情報（震度）"},
    {4,"南海トラフ地震臨時情報"}, {5,"津波情報"}, {6,"北西太平洋津波情報"},
    {8,"火山情報"}, {9,"降灰予報"}, {10,"気象情報"},
    {11,"洪水情報"}, {12,"台風情報"}, {14,"海洋情報"}
};
Preferences preferences;
uint16_t displayMask = allHazards;
constexpr uint8_t alarmVolumes[]={0,64,120,190};
constexpr const char *alarmLabels[]={"警報音  オフ","警報音  小","警報音  中","警報音  大"};
unsigned alarmLevel=2;
enum class UpdateSound : uint8_t { Off, Local, Visible };
UpdateSound updateSound=UpdateSound::Visible;
constexpr const char *updateLabels[]={"更新音  オフ","更新音  現在地のみ","更新音  表示対象すべて"};
unsigned tonesLeft=0;
uint32_t lastTone=0;
uint32_t lastFix=0;
constexpr uint32_t fixTimeout=10000;

template<class Visit>
void visitArea(const JmaAreas::Area &area,Visit visit);

// Even-odd crossings preserve holes in multipart polygons.
bool crossesRay(double lat1,double lon1,double lat2,double lon2) {
    return (lat1>gpsLatitude)!=(lat2>gpsLatitude) &&
        gpsLongitude<lon1+(gpsLatitude-lat1)*(lon2-lon1)/(lat2-lat1);
}

bool localTarget(const Report &r,unsigned code=0) {
    // Tsunami GIS paths are coastlines, not closed warning polygons.
    const double kmPerLon=111.32*std::cos(gpsLatitude*0.0174532925199433);
    for (auto area:r.map.details) {
        if (code && area->key%10000000u!=code) continue;
        bool match=false;
        double prevLat=0,prevLon=0;
        visitArea(*area,[&](double lat,double lon,bool first) {
            if (r.hazard==5) {
                const double x=(lon-gpsLongitude)*kmPerLon,y=(lat-gpsLatitude)*111.2;
                const double dx=first?0:(prevLon-lon)*kmPerLon;
                const double dy=first?0:(prevLat-lat)*111.2;
                const double len2=dx*dx+dy*dy;
                const double t=len2?std::clamp(-(x*dx+y*dy)/len2,0.0,1.0):0;
                const double distance2=(x+t*dx)*(x+t*dx)+(y+t*dy)*(y+t*dy);
                constexpr double tsunamiRadiusKm=10.0;
                if (distance2<=tsunamiRadiusKm*tsunamiRadiusKm) match=true;
            } else if (!first) {
                match^=crossesRay(prevLat,prevLon,lat,lon);
            }
            prevLat=lat;
            prevLon=lon;
        });
        if (match) return true;
    }
    return false;
}

bool urgent(const Report &r) {
    using QzssDcr::getBits;
    const auto *f=r.frame;
    const unsigned priority=getBits(f,14,3);
    if (r.training || priority<1 || priority>3 || getBits(f,41,2)>=2) return false;
    switch (r.hazard) {
    case 1: return localTarget(r);
    case 3: return false; // Observed seismic intensity is display-only.
    case 5: {
        const auto code=getBits(f,80,4);
        return code>=3 && code<=5 && localTarget(r);
    }
    case 8: {
        const auto code=getBits(f,69,7);
        return (code==14 || code==15 || code==24 || code==25 || code==52 || code==62) && localTarget(r);
    }
    case 10:
        if (getBits(f,53,3)!=1) return false;
        for (unsigned i=0;i<6;++i) {
            const auto code=getBits(f,56+24*i,5);
            const auto region=getBits(f,61+24*i,19);
            if (code>=1 && code<=6 && region && localTarget(r,region)) return true;
        }
        break;
    case 11: return false; // No river warning polygons in the offline map.
    case 14:
        for (unsigned i=0;i<8;++i) {
            const auto region=getBits(f,58+19*i,14);
            if (getBits(f,53+19*i,5)==23 && region && localTarget(r,region)) return true;
        }
        break;
    }
    return false;
}

void startAlarm() {
    if (!alarmLevel) return;
    M5.Speaker.setVolume(alarmVolumes[alarmLevel]);
    tonesLeft=6;
    lastTone=millis()-250u;
}

void playUpdateSound() {
    if (tonesLeft || M5.Speaker.isPlaying(0)) return;
    M5.Speaker.setVolume(alarmVolumes[1]);
    if (!M5.Speaker.tone(660,125,0,true)) Serial.println("Update sound playback failed");
}

void soundNewReport(const Report &r) {
    if (r.training || r.hazard==3 || !(displayMask & (1u<<r.hazard))) return;
    const bool fixed=gpsFix && millis()-lastFix<fixTimeout;
    // An urgent split message must still sound after a non-urgent part.
    static uint32_t alarmIssue[16]{},updateIssue[16]{};
    const auto issue=QzssDcr::getBits(r.frame,21,20);
    const auto key=QzssDcr::getBits(r.frame,21,22);
    if (fixed && alarmLevel && urgent(r)) {
        if (!issue || alarmIssue[r.hazard]!=issue) startAlarm();
        alarmIssue[r.hazard]=issue;
        updateIssue[r.hazard]=key;
        return;
    }
    if (updateSound==UpdateSound::Off || (key && updateIssue[r.hazard]==key)) return;
    if (updateSound==UpdateSound::Local && (!fixed || !localTarget(r))) return;
    updateIssue[r.hazard]=key;
    playUpdateSound();
}

void updateAlarm(uint32_t now) {
    if (!tonesLeft || now-lastTone<250) return;
    lastTone=now;
    if (!M5.Speaker.tone(tonesLeft%2?880:1320,175,0,true)) {
        Serial.println("Speaker playback failed");
        tonesLeft=0;
        return;
    }
    --tonesLeft;
}

bool parseNmeaCoordinate(const char *value, const char *hemisphere, bool latitude, double &coordinate) {
    if (!value || !hemisphere || (latitude ? strlen(value)<4 : strlen(value)<5)) return false;
    char *end = nullptr;
    const double raw = strtod(value,&end);
    if (!end || *end || !std::isfinite(raw) || raw<0 || raw>18000) return false;
    const double degrees = static_cast<unsigned>(raw / 100.0);
    const double minutes = raw - degrees * 100.0;
    if (minutes>=60 || degrees>(latitude?90:180) || (degrees==(latitude?90:180) && minutes>0)) return false;
    coordinate = degrees + minutes/60.0;
    if (latitude && !strcmp(hemisphere,"S")) coordinate=-coordinate;
    else if (!latitude && !strcmp(hemisphere,"W")) coordinate=-coordinate;
    else if ((latitude && strcmp(hemisphere,"N")) || (!latitude && strcmp(hemisphere,"E"))) return false;
    return true;
}

void configure() {
    gps.print("$PCAS04,FF*29\r\n");
    delay(100);
    // CAS CFG-MSG 06/01, QZQSM 4E/19 every navigation cycle.
    const uint8_t packet[] = {0xba,0xce,4,0,6,1,0x4e,0x19,1,0,0x52,0x19,7,1};
    gps.write(packet, sizeof packet);
    lastConfig = millis();
}

// Only accept checksum-verified, active RMC fixes as the reference year for MT43.
void clockByte(char c) {
    static char line[100];
    static unsigned n = 0;
    if (c == '$') n = 0;
    if (n >= sizeof(line)-1) return;
    if (c != '\r' && c != '\n') { line[n++] = c; return; }
    line[n] = 0;
    unsigned len = n;
    n = 0;
    if (len < 20 || line[0] != '$' || memcmp(line+3,"RMC,",4) || line[len-3] != '*') return;
    uint8_t sum = 0;
    for (unsigned i=1; i<len-3; ++i) sum ^= line[i];
    char check[3];
    snprintf(check,sizeof check,"%02X",sum);
    if (strcmp(check,line+len-2)) return;
    char *rest = line+7;
    char *utc = strsep(&rest,",");
    char *status = strsep(&rest,",");
    char *latitude = strsep(&rest,",");
    char *northSouth = strsep(&rest,",");
    char *longitude = strsep(&rest,",");
    char *eastWest = strsep(&rest,",");
    strsep(&rest,","); // speed
    strsep(&rest,","); // course
    char *date = strsep(&rest,",");
    gpsFix=false;
    if (!utc || !status || strcmp(status,"A") || strlen(utc)<6 || !date || strlen(date)!=6 ||
        strspn(date,"0123456789")!=6 || strspn(utc,"0123456789")!=6) return;
    double newLatitude=0, newLongitude=0;
    if (!parseNmeaCoordinate(latitude,northSouth,true,newLatitude) ||
        !parseNmeaCoordinate(longitude,eastWest,false,newLongitude)) return;
    auto pair = [](char *p) { return (p[0]-'0')*10+p[1]-'0'; };
    tm t{};
    t.tm_year=100+pair(date+4); t.tm_mon=pair(date+2)-1; t.tm_mday=pair(date);
    t.tm_hour=pair(utc); t.tm_min=pair(utc+2); t.tm_sec=pair(utc+4);
    if (t.tm_year<120 || t.tm_mon<0 || t.tm_mon>11 || t.tm_mday<1 || t.tm_mday>31 ||
        t.tm_hour>23 || t.tm_min>59 || t.tm_sec>59) return;
    timeval tv{QzssDcr::utcEpoch(&t),0};
    if (!synced || llabs(tv.tv_sec-time(nullptr))>2) synced = settimeofday(&tv,nullptr)==0;
    gpsLatitude=newLatitude;
    gpsLongitude=newLongitude;
    gpsFix=true;
    lastFix=millis();
    if (!settingsMode) dirty=true;
}

void label(int x, int y, const char *s, uint32_t color=ink, int size=24) {
    lcd().setFont(size==32 ? &fonts::lgfxJapanGothic_32 : size==20 ? &fonts::lgfxJapanGothicP_20 : &fonts::lgfxJapanGothic_24);
    lcd().setTextColor(color);
    lcd().drawString(s,x,y);
}

void centered(int x,int y,int w,const char *text,uint32_t color,int size=24) {
    lcd().setFont(size==32 ? &fonts::lgfxJapanGothic_32 : size==20 ? &fonts::lgfxJapanGothicP_20 : &fonts::lgfxJapanGothic_24);
    label(x+(w-lcd().textWidth(text))/2,y,text,color,size);
}

RegionalDisplay::Category currentCategory() {
    const auto first=page*rows;
    return first<lines.size()?lines[first].category:RegionalDisplay::Category{};
}

void finishPage() {
    while (lines.size()%rows) lines.push_back({"",false});
}

constexpr int marineColumnWidth=228;

// RegionalDisplay::order keeps repeated reports for each region together.
unsigned regionCount(RegionalDisplay::Category category) {
    unsigned count=0,previous=0;
    for (const auto &w:warnings) if (w.category==category && w.region!=previous) {
        previous=w.region;
        ++count;
    }
    return count;
}

void appendRegionalLines(bool subdued,unsigned hazard) {
    using Table=QzssDcrCodeTables::Id;
    RegionalDisplay::order(warnings);
    const bool mixedTimes=std::any_of(warnings.begin(),warnings.end(),
        [](const auto &w){return w.header!=issue;});
    RegionalDisplay::Category prev{};
    const bool weather=hazard==10;
    bool twoColumns=false,canPair=false;
    lcd().setFont(&fonts::lgfxJapanGothicP_20);
    for (const auto &w:warnings) {
        if (w.category.hazard!=hazard) continue;
        const uint32_t color=subdued?muted:categoryColor(w.category);
        std::string text=RegionalDisplay::name(weather?Table::WeatherForecastRegion:Table::MarineForecastRegion,w.region);
        if (w.status==1) text+="（訂正）";
        if (w.status==2) text+="（取消）";
        if (prev!=w.category)
            twoColumns=!weather && !mixedTimes && regionCount(w.category)>rows-1;
        const bool compact=twoColumns && lcd().textWidth(text.c_str())<=marineColumnWidth;
        // Fill the last row's second column before starting a new page.
        if (compact && canPair && prev==w.category) {
            lines.back().right=std::move(text);
            canPair=false;
            continue;
        }
        canPair=compact;
        if (prev!=w.category || lines.size()%rows==0) {
            finishPage();
            auto heading=RegionalDisplay::name(weather?Table::WeatherRelatedDisasterSubCategory:Table::MarineWarningCode,w.category.code);
            if (w.category.cancelled) heading+="（取消）";
            else if (weather && w.category.cleared) heading+="（解除）";
            if (prev==w.category) heading+="（続き）";
            lines.push_back({heading,true,color,w.header,w.category});
            prev=w.category;
        }
        std::string stamp;
        if (mixedTimes) {
            const auto end=w.header.find("】 ");
            stamp=end==std::string::npos?w.header:w.header.substr(end+std::strlen("】 "));
            if (stamp.ends_with(" 発表")) stamp.resize(stamp.size()-std::strlen(" 発表"));
        }
        lines.push_back({text,false,color,stamp});
    }
    lcd().setFont(&fonts::lgfxJapanGothic_24);
}

void selectReport(unsigned index) {
    lastTurn=millis();
    selected=index;
    page=0;
    lines.clear();
    warnings.clear();
    issue.clear();
    dirty=true;
    if (!view().count) return;
    lcd().setFont(&fonts::lgfxJapanGothic_24);
    const unsigned members=view().groupSize(index);
    for (unsigned i=0;i<members;++i) {
        const auto &r=view().groupMember(index,i);
        if (r.hazard==14 || r.hazard==10) RegionalDisplay::collect(warnings,r);
    }
    uint16_t shown=0;
    for (unsigned member=0;member<members;++member) {
        const auto &report=view().groupMember(index,member);
        std::string_view body=report.text;
        if ((report.hazard==14 || report.hazard==10) &&
            std::any_of(warnings.begin(),warnings.end(),[&](const auto &w){return w.category.hazard==report.hazard;})) {
            if (!member) issue=body.substr(0,body.find('\n'));
            if (!(shown & (1u<<report.hazard))) {
                appendRegionalLines(useTrainingColors(report),report.hazard);
                finishPage();
            }
            shown|=1u<<report.hazard;
            continue;
        }
        const auto split=body.find('\n');
        if (split!=body.npos) {
            if (!member) issue=body.substr(0,split);
            else if (!browsing) lines.push_back({std::string(body.substr(0,split)),true,reportColor(report)});
            body.remove_prefix(split+1);
        }
        bool title=true;
        bool advisory=false;
        const auto headingColor=reportColor(report);
        std::string line;
        auto flush=[&]() {
            if (line.find("＜津波注意報＞")!=std::string::npos) advisory=true;
            auto color=advisory && !useTrainingColors(report)?advisoryGold:title?headingColor:0u;
            if (report.hazard==11 && !useTrainingColors(report) && headingColor!=clearGreen) {
                if (line.find("氾濫危険情報")!=line.npos || line.find("氾濫発生情報")!=line.npos) color=warningRed;
                else if (line.find("氾濫警戒情報")!=line.npos) color=advisoryGold;
                else if (line.find("警報解除")!=line.npos) color=clearGreen;
            }
            if (!line.empty()) lines.push_back({line,title,color});
            line.clear();
        };
        while (!body.empty()) {
            size_t n=1;
            while (n<body.size() && (body[n]&0xc0)==0x80) ++n;
            auto glyph=body.substr(0,n);
            body.remove_prefix(n);
            if (glyph=="\n") { flush(); title=false; advisory=false; continue; }
            if (n>3 || (line.empty() && glyph==" ")) continue;
            line.append(glyph);
            if (lcd().textWidth(line.c_str())>488) {
                line.resize(line.size()-n);
                flush();
                line.append(glyph);
            }
        }
        flush();
    }
    dirty=true;
}

void refreshLive(bool focusNew) {
    uint64_t key=visible.count && !browsing && !demo?visible.groupKey(selected):0;
    const unsigned oldPage=page;
    const uint32_t oldTurn=lastTurn;
    visible=live;
    visible.setDisplayMask(displayMask);
    if (demo) {
        if (!focusNew) return;
        demo=false;
        settingsMode=mapPicker=false;
    }
    if (browsing || settingsMode) return;
    unsigned next=0;
    if (!focusNew && key)
        for (unsigned i=0;i<visible.groupCount();++i)
            if (visible.groupKey(i)==key) next=i;
    selectReport(next);
    if (!focusNew && visible.count && visible.groupKey(next)==key) {
        if (oldPage*rows<lines.size()) page=oldPage;
        lastTurn=oldTurn;
    }
}

void statusBar(uint32_t now) {
    if (demo) {
        lcd().fillRoundRect(16,8,1028,48,10,amber);
        label(34,20,"デモ  |  みちびき試験配信  2026/12/24",bg,24);
        label(696,22,"実際の災害情報ではありません",bg,20);
        lcd().fillRoundRect(1058,8,98,48,10,buttonBg);
        centered(1058,22,98,"デモ終了",ink,20);
        lcd().fillRoundRect(1168,8,96,48,10,buttonBg);
        centered(1168,22,96,"設定",ink,20);
        return;
    }
    const bool live=seen && now-lastByte<3500;
    const bool qsm=live && rx.qsm && now-rx.lastQsm<5000;
    const bool l1s=qsm && rx.valid && now-rx.lastValid<5000;
    char s[64];
    lcd().fillRoundRect(16,14,34,34,8,green);
    for (int i=0;i<4;++i) lcd().fillRoundRect(22+i*6,34-i*4,4,7+i*4,1,bg);
    label(60,20,"みちびき 災危通報",ink,24);

    lcd().fillRoundRect(278,12,624,40,10,panel);
    auto metric=[](int x,const char *text,uint32_t color) {
        lcd().fillCircle(x,32,4,color);
        label(x+11,22,text,color,20);
    };
    metric(292,live?"UART":"UART待",live?green:muted);
    snprintf(s,sizeof s,"QSM %u",rx.qsm);
    metric(386,s,qsm?green:muted);
    if (l1s) snprintf(s,sizeof s,"L1S J%02u MT%u",rx.sv,rx.mt);
    metric(506,l1s?s:"L1S 待機",l1s?green:muted);
    snprintf(s,sizeof s,"MT43 %u",rx.mt43);
    metric(694,s,rx.mt43?ink:muted);
    snprintf(s,sizeof s,"破棄 %u",rx.badNmea+rx.badFrame);
    metric(802,s,rx.badNmea+rx.badFrame?amber:muted);

    time_t t=time(nullptr);
    if (synced) strftime(s,sizeof s,"%H:%M:%S",localtime(&t));
    centered(912,20,136,synced?s:"時刻待機",ink,24);

    lcd().fillRoundRect(1058,8,98,48,10,browsing?amber:buttonBg);
    centered(1058,22,98,browsing?"現在へ":"受信履歴",browsing?bg:green,20);
    lcd().fillRoundRect(1168,8,96,48,10,buttonBg);
    centered(1168,22,96,"設定",ink,20);
}

struct MapRange { const char *name; double lat,lon,height; };
constexpr MapRange ranges[]={
    {"全国",34.85,134.2,22.7}, {"現在地周辺",0,0,2.0},
    {"北海道",43.4,143.2,6.6}, {"東北",38.9,140.7,5.9},
    {"関東",36.0,139.7,3.7}, {"北陸・甲信越",37.0,138.3,4.6},
    {"東海",35.2,137.3,4.0}, {"近畿",34.75,135.5,3.8},
    {"中国",34.8,132.8,4.2}, {"四国",33.65,133.5,3.2},
    {"九州",32.3,130.5,6.1}, {"沖縄・奄美",26.55,127.2,8.3}
};
constexpr MapRange wideAreaRange={"日本周辺",35.2,134.5,27.5};
unsigned rangeIndex=0;
constexpr unsigned targetRange=std::size(ranges);
constexpr unsigned wideRange=std::size(ranges)+1;
MapRange viewport=ranges[0];
constexpr double mapAspect=1.12;

// Keep Pacific targets near Japan across the date line.
double mapLongitude(double lon) {
    return lon< -45.0 ? lon+360.0 : lon;
}

template<class Visit>
void visitAreaPoints(const JmaAreas::Area &area,Visit visit) {
    for (auto i=area.start;i<area.end;) {
        const int count=JmaAreas::paths[i++];
        for (int j=0;j<count;++j,i+=2)
            visit(JmaAreas::paths[i],JmaAreas::paths[i+1],j==0);
    }
}

template<class Visit>
void visitArea(const JmaAreas::Area &area,Visit visit) {
    visitAreaPoints(area,[&](int x,int y,bool first) {
        visit(35.0+y*0.001,136.0+x*0.001,first);
    });
}

void fitReportTargets(bool focus,const MapOverlay *regionalMap) {
    constexpr double padding=18.0;
    const double unit=viewport.height/622.0;
    const double halfLat=(311-padding)*unit;
    const double halfLon=(342-padding)*unit/mapAspect;
    viewport.lon=mapLongitude(viewport.lon);
    double south=viewport.lat-halfLat, north=viewport.lat+halfLat;
    double west=viewport.lon-halfLon, east=viewport.lon+halfLon;
    bool changed=false;
    auto include=[&](double lat,double lon) {
        lon=mapLongitude(lon);
        if (focus && !changed) {
            south=north=lat;
            west=east=lon;
            changed=true;
        }
        if (lat<south) { south=lat; changed=true; }
        if (lat>north) { north=lat; changed=true; }
        if (lon<west) { west=lon; changed=true; }
        if (lon>east) { east=lon; changed=true; }
    };
    uint64_t areas=0;
    if (regionalMap && focus) {
        for (auto area:regionalMap->details)
            visitArea(*area,[&](double lat,double lon,bool){include(lat,lon);});
    }
    const unsigned members=regionalMap?0:view().groupSize(selected);
    for (unsigned i=0;i<members;++i) {
        const auto &r=view().groupMember(selected,i);
        if ((r.hazard==14 || r.hazard==10) && !warnings.empty()) continue;
        if (r.map.hasCoordinate) include(r.map.latitude,r.map.longitude);
        if (focus || r.hazard==1 || r.hazard==3 || r.hazard==5 || r.hazard==6) {
            areas|=r.map.prefectures;
            for (auto area:r.map.details)
                visitArea(*area,[&](double lat,double lon,bool){include(lat,lon);});
        }
    }
    if (areas) for (const auto &ring:JapanMapData::rings) {
        if (!(areas & (uint64_t{1}<<(ring.prefecture-1)))) continue;
        for (unsigned i=0;i<ring.count;++i) {
            const auto &p=JapanMapData::points[ring.start+i];
            include(p.lat,p.lon);
        }
    }
    if (!changed) return;
    // Only include GPS once the report has triggered automatic fitting.
    // Keep the crosshair clear of the north arrow and the coordinate label.
    if (gpsFix) include(gpsLatitude,gpsLongitude);
    const double margin=gpsFix?50.0:padding;
    const double height=622.0*std::fmax((north-south)/(622-2*margin),
                                      (east-west)*mapAspect/(684-2*margin));
    viewport={focus?"対象拡大":"自動調整",(south+north)/2,(west+east)/2,std::fmax(height,0.25)};
}

void mapPoint(double latitude, double longitude, int &x, int &y) {
    const double scale=622.0/viewport.height;
    x=366+int(std::lround((mapLongitude(longitude)-mapLongitude(viewport.lon))*scale*mapAspect));
    y=385-int(std::lround((latitude-viewport.lat)*scale));
}

bool insideJapanMap(double latitude, double longitude) {
    int x,y;
    mapPoint(latitude,longitude,x,y);
    return x>=24 && x<708 && y>=74 && y<696;
}

void drawMunicipalBoundaries() {
    // Use the final zoom, including changes made to fit the report targets.
    if (viewport.height>4.0) return;
    // Reject off-screen segments in the JMA data's native millidegrees.
    const int cx=std::lround((mapLongitude(viewport.lon)-136.0)*1000);
    const int cy=std::lround((viewport.lat-35.0)*1000);
    const int halfWidth=std::ceil(343*viewport.height*1000/(622*mapAspect))+1;
    const int halfHeight=std::ceil(312*viewport.height*1000/622)+1;
    for (const auto &area:JmaAreas::areas) {
        // Hazard 8 contains the municipal polygons used for volcanic reports.
        if (area.key/10000000!=8) continue;
        int prevX=0,prevY=0;
        visitAreaPoints(area,[&](int x,int y,bool first) {
            if (!first && std::max(x,prevX)>=cx-halfWidth && std::min(x,prevX)<=cx+halfWidth &&
                          std::max(y,prevY)>=cy-halfHeight && std::min(y,prevY)<=cy+halfHeight) {
                int x1,y1,x2,y2;
                mapPoint(35.0+prevY*0.001,136.0+prevX*0.001,x1,y1);
                mapPoint(35.0+y*0.001,136.0+x*0.001,x2,y2);
                if (x1!=x2 || y1!=y2) lcd().drawLine(x1,y1,x2,y2,0x2d4b5e);
            }
            prevX=x;
            prevY=y;
        });
    }
}

void drawMarker(double latitude, double longitude, uint32_t color, bool cross) {
    int x,y;
    mapPoint(latitude,longitude,x,y);
    lcd().fillCircle(x,y,7,color);
    lcd().drawCircle(x,y,12,color);
    if (cross) {
        lcd().drawFastHLine(x-17,y,35,color);
        lcd().drawFastVLine(x,y-17,35,color);
    }
}

MapOverlay pageMap(RegionalDisplay::Category category) {
    if (!category) return view().groupMap(selected,!warnings.empty());
    MapOverlay result;
    unsigned previous=0;
    for (const auto &w:warnings) {
        if (w.category!=category || w.region==previous) continue;
        if (category.hazard==10)
            MapOverlayBuilder::addRegionCode(result,MapOverlayBuilder::Code::WeatherForecastRegion,w.region);
        else MapOverlayBuilder::addMarineRegion(result,w.region);
        previous=w.region;
    }
    return result;
}

uint32_t displayColor(RegionalDisplay::Category category) {
    if (!view().count) return muted;
    if (useTrainingColors(view().groupMember(selected,0))) return muted;
    if (category) return categoryColor(category);
    uint32_t color=0;
    const auto members=view().groupSize(selected);
    for (unsigned i=0;i<members;++i) {
        const auto &r=view().groupMember(selected,i);
        if (!warnings.empty() && (r.hazard==10 || r.hazard==14)) continue;
        color=strongerColor(color,reportColor(r));
    }
    return color?color:infoBlue;
}

void drawJapanMap() {
    const bool subdued=view().count && useTrainingColors(view().groupMember(selected,0));
    const auto category=currentCategory();
    const bool sea=category.hazard==14;
    const uint32_t areaColor=displayColor(category);
    const MapOverlay combined=view().count?pageMap(category):MapOverlay{};
    uint32_t pointColor=0;
    uint32_t prefectureColors[47]{};
    if (!category && view().count) {
        const unsigned members=view().groupSize(selected);
        for (unsigned i=0;i<members;++i) {
            const auto &r=view().groupMember(selected,i);
            if (!warnings.empty() && (r.hazard==10 || r.hazard==14)) continue;
            if (r.map.hasCoordinate && !pointColor) pointColor=reportColor(r);
            for (unsigned p=0;p<47;++p)
                if (r.map.prefectures & (uint64_t{1}<<p))
                    prefectureColors[p]=strongerColor(prefectureColors[p],reportColor(r,p+1));
        }
    }
    lcd().fillRoundRect(16,66,700,638,16,panel);
    const bool focus=rangeIndex==targetRange;
    viewport=rangeIndex==wideRange?wideAreaRange:ranges[focus?0:rangeIndex];
    if (rangeIndex==1) {
        if (gpsFix) { viewport.lat=gpsLatitude; viewport.lon=gpsLongitude; }
        else viewport=ranges[0];
    }
    if ((!mapPicker || focus) && view().count) fitReportTargets(focus,category?&combined:nullptr);
    const MapOverlay *overlay=view().groupCount()?&combined:nullptr;
    lcd().setClipRect(24,74,684,622);
    for (const auto &ring : SurroundingMapData::rings) {
        if (ring.count<2) continue;
        for (unsigned i=1; i<ring.count; ++i) {
            const auto &a=SurroundingMapData::points[ring.start+i-1];
            const auto &b=SurroundingMapData::points[ring.start+i];
            int x1,y1,x2,y2;
            mapPoint(a.lat,a.lon,x1,y1);
            mapPoint(b.lat,b.lon,x2,y2);
            lcd().drawLine(x1,y1,x2,y2,0x3d6375);
        }
    }
    drawMunicipalBoundaries();
    for (const auto &ring : JapanMapData::rings) {
        if (ring.count<2) continue;
        for (unsigned i=1; i<ring.count; ++i) {
            const auto &a=JapanMapData::points[ring.start+i-1];
            const auto &b=JapanMapData::points[ring.start+i];
            int x1,y1,x2,y2;
            mapPoint(a.lat,a.lon,x1,y1);
            mapPoint(b.lat,b.lon,x2,y2);
            const bool selectedRegion=overlay && (overlay->prefectures&(uint64_t{1}<<(ring.prefecture-1)));
            lcd().drawLine(x1,y1,x2,y2,selectedRegion?(category?areaColor:prefectureColors[ring.prefecture-1]):0x6199ae);
        }
    }
    for (auto area:combined.details) {
        uint32_t stroke=areaColor;
        if (!category && !subdued) {
            stroke=0;
            const auto size=view().groupSize(selected);
            for (unsigned i=0;i<size;++i) {
                const auto &r=view().groupMember(selected,i);
                const auto &details=r.map.details;
                if (std::find(details.begin(),details.end(),area)==details.end()) continue;
                stroke=strongerColor(stroke,reportColor(r));
                if (stroke==warningRed) break;
            }
        }
        int px=0,py=0;
        visitArea(*area,[&](double lat,double lon,bool first) {
            int x,y;
            mapPoint(lat,lon,x,y);
            if (first) lcd().fillCircle(x,y,1,stroke);
            else if (x!=px || y!=py) {
                lcd().drawLine(px,py,x,y,stroke);
                if (sea && std::abs(y-py)>std::abs(x-px)) lcd().drawLine(px+1,py,x+1,y,stroke);
                else if (sea || area->key/10000000==5) lcd().drawLine(px,py+1,x,y+1,stroke);
            }
            px=x; py=y;
        });
    }
    if (gpsFix && insideJapanMap(gpsLatitude,gpsLongitude)) drawMarker(gpsLatitude,gpsLongitude,green,true);
    const unsigned coordinateCount=!category && view().count?view().groupCoordinateCount(selected):0;
    const bool hasCoordinate=coordinateCount!=0;
    for (unsigned i=0;hasCoordinate && i<view().groupSize(selected);++i) {
        const auto &entry=view().groupMember(selected,i).map;
        if (entry.hasCoordinate && insideJapanMap(entry.latitude,entry.longitude))
            drawMarker(entry.latitude,entry.longitude,reportColor(view().groupMember(selected,i)),false);
    }

    lcd().clearClipRect();
    lcd().fillTriangle(44,86,36,111,44,106,ink);
    lcd().fillTriangle(44,86,52,111,44,106,muted);
    label(37,116,"N",muted,20);
    if (hasCoordinate) {
        char coordinates[90];
        if (coordinateCount>1)
            snprintf(coordinates,sizeof coordinates,"座標 %+.4f, %+.4f ほか%u件",overlay->latitude,overlay->longitude,coordinateCount-1);
        else
            snprintf(coordinates,sizeof coordinates,"%s %+.4f, %+.4f",overlay->coordinateHazard==12?"台風中心":"震源",overlay->latitude,overlay->longitude);
        label(32,672,coordinates,pointColor,20);
    }
}

void button(int x,const char *title,bool enabled,bool primary=false) {
    lcd().fillRoundRect(x,626,230,70,14,enabled?(primary?green:buttonBg):panel);
    centered(x,648,230,title,enabled?(primary?bg:ink):0x688398);
}

void navButton(int x,int w,const char *title,bool enabled,bool primary=false) {
    lcd().fillRoundRect(x,642,w,62,12,enabled?(primary?green:buttonBg):panel);
    centered(x,661,w,title,enabled?(primary?bg:ink):0x688398,20);
}

enum class Move { previousGroup, nextGroup, previousPage, nextPage };

bool availableMove(Move move) {
    const unsigned groups=view().groupCount();
    if (!groups) return false;
    switch (move) {
        case Move::previousGroup: return browsing?selected>0:groups>1;
        case Move::nextGroup: return browsing?selected+1<groups:groups>1;
        case Move::previousPage: return page>0;
        case Move::nextPage: return (page+1)*rows<lines.size();
    }
    return false;
}

void navigate(Move move) {
    if (!availableMove(move)) return;
    lastTurn=millis();
    const unsigned groups=view().groupCount();
    switch (move) {
        case Move::previousGroup: selectReport(selected?selected-1:groups-1); break;
        case Move::nextGroup: selectReport((selected+1)%groups); break;
        case Move::previousPage: --page; break;
        case Move::nextPage: ++page; break;
    }
    dirty=true;
}

void advanceReport() {
    if (availableMove(Move::nextPage)) navigate(Move::nextPage);
    else if (!browsing && view().groupCount()==1 && page) selectReport(0);
    else navigate(Move::nextGroup);
}

void drawReport() {
    drawJapanMap();
    lcd().fillRoundRect(730,66,534,638,16,panel);
    const unsigned groups=view().groupCount();
    if (!groups) {
        const bool off=!browsing && !displayMask;
        for (int radius=24;radius<=72;radius+=24) lcd().drawCircle(997,276,radius,0x285365);
        lcd().drawLine(997,276,1047,226,green);
        lcd().fillCircle(1027,246,6,green);
        lcd().fillCircle(997,276,6,green);
        centered(730,382,534,demo?"試験電文の検証に失敗しました":browsing?"受信履歴はありません":off?"全種別が非表示です":"表示する通報はありません",ink,24);
        const char *hint=demo?"右上の「デモ終了」で戻ります":browsing?"右上の「現在へ」で戻ります":off?"設定で通報種別を選択してください":
            !seen?"GPSユニットの接続を確認してください":
            !rx.valid?"空の開けた場所で信号を待ってください":
            rx.mt43?"選択した種別の通報を待っています":"L1S 受信済み / MT43 待機中";
        centered(730,428,534,hint,muted,20);
    } else {
        const auto &r=view().groupMember(selected,0);
        const auto category=currentCategory();
        const uint32_t accent=displayColor(category);
        char s[112];
        lcd().fillRoundRect(746,80,5,28,2,accent);
        label(760,84,category?lines[page*rows].stamp.c_str():issue.c_str(),accent,20);
        if (category) {
            snprintf(s,sizeof s,category.hazard==14?"%u海域":"%u地域",regionCount(category));
        } else snprintf(s,sizeof s,"%u電文",view().groupSize(selected));
        centered(1148,84,102,s,muted,20);
        if (category) {
            const auto &heading=lines[page*rows].text;
            lcd().fillRoundRect(746,118,502,54,10,accent);
            lcd().setFont(&fonts::lgfxJapanGothic_32);
            int size=32;
            if (lcd().textWidth(heading.c_str())>486) {
                lcd().setFont(&fonts::lgfxJapanGothic_24);
                size=lcd().textWidth(heading.c_str())<=486?24:20;
            }
            centered(746,145-size/2,502,heading.c_str(),bg,size);
        } else lcd().drawFastHLine(746,118,502,rule);
        for (unsigned i=category?1:0;i<rows && page*rows+i<lines.size();++i) {
            const auto &line=lines[page*rows+i];
            const int y=category?180+(i-1)*30:128+i*32;
            if (!line.right.empty()) {
                auto drawArea=[&](int x,const std::string &name) {
                    lcd().fillCircle(x+8,y+15,4,line.color);
                    lcd().setFont(&fonts::lgfxJapanGothic_24);
                    const int size=lcd().textWidth(name.c_str())<=marineColumnWidth?24:20;
                    label(x+20,y+(30-size)/2,name.c_str(),ink,size);
                };
                drawArea(746,line.text);
                drawArea(1000,line.right);
                continue;
            }
            if (line.color && !line.title) lcd().fillCircle(754,y+14,4,line.color);
            const int x=line.title?746:line.color?766:760;
            const uint32_t color=line.title?(line.color?line.color:accent):line.color && line.stamp.empty() && !category?line.color:ink;
            if (!line.title && !line.stamp.empty()) {
                lcd().setFont(&fonts::lgfxJapanGothic_24);
                const int size=lcd().textWidth(line.text.c_str())>332?20:24;
                if (size==20) lcd().setFont(&fonts::lgfxJapanGothicP_20);
                const int width=lcd().textWidth(line.text.c_str());
                if (width>332) lcd().setTextSize(332.0f/width,1.0f);
                label(x,y+4+(24-size)/2,line.text.c_str(),color,size);
                if (width>332) lcd().setTextSize(1.0f);
                centered(1098,y+4,152,line.stamp.c_str(),muted,20);
            } else label(x,y+4,line.text.c_str(),color,24);
        }
        lcd().drawFastHLine(746,656,502,rule);
        char stamp[24]="未同期";
        if (r.received) strftime(stamp,sizeof stamp,"%H:%M:%S",localtime(&r.received));
        if (demo)
            snprintf(s,sizeof s,"デモ %u/%u   MT43 %u/%u  CRC OK",selected+1,groups,
                     demoReports.validFrames,unsigned(std::size(demoSentences)));
        else if (browsing)
            snprintf(s,sizeof s,"履歴 %u/%u  J%02u  %s (%u回)",
                     selected+1,groups,r.sv,stamp,rx.groupRepeats(selected));
        else
            snprintf(s,sizeof s,"種別 %u/%u  J%02u  受信 %s",selected+1,groups,r.sv,stamp);
        label(746,668,s,muted,20);
        snprintf(s,sizeof s,"%u/%u ページ",page+1,unsigned((lines.size()+rows-1)/rows));
        centered(1120,668,130,s,infoBlue,20);
    }
}

void drawMapPicker() {
    label(24,20,"地図の表示範囲",ink,24);
    label(216,22,rangeIndex==1 && !gpsFix?"GPS測位までは全国を表示します":"選択した範囲を自動保存します",muted,20);
    drawJapanMap();
    if (demo) label(576,22,"デモ中",amber,20);
    lcd().fillRoundRect(730,66,261,64,12,rangeIndex==targetRange?green:buttonBg);
    centered(730,86,261,"対象拡大",rangeIndex==targetRange?bg:ink);
    lcd().fillRoundRect(1003,66,261,64,12,rangeIndex==wideRange?green:buttonBg);
    centered(1003,86,261,wideAreaRange.name,rangeIndex==wideRange?bg:ink);
    for (unsigned i=0;i<std::size(ranges);++i) {
        const int x=730+(i%2)*273, y=138+(i/2)*72;
        const bool chosen=i==rangeIndex;
        lcd().fillRoundRect(x,y,261,64,12,chosen?green:buttonBg);
        centered(x,y+20,261,ranges[i].name,chosen?bg:ink);
    }
    label(736,586,"「対象拡大」は対象と現在地を一緒に表示します",muted,20);
    navButton(1003,261,"完了",true,true);
}

void drawSettings() {
    lcd().fillRoundRect(554,12,170,58,12,demo?amber:buttonBg);
    centered(554,29,170,demo?"デモ終了":"デモ開始",demo?bg:amber);
    const bool enabledUpdate=updateSound!=UpdateSound::Off;
    lcd().fillRoundRect(912,12,340,58,12,buttonBg);
    centered(912,29,340,updateLabels[static_cast<unsigned>(updateSound)],enabledUpdate?green:muted);
    lcd().fillRoundRect(740,12,158,58,12,enabledUpdate?buttonBg:panel);
    centered(740,29,158,"更新音試聴",enabledUpdate?ink:muted);
    lcd().fillRoundRect(386,82,255,58,12,buttonBg);
    centered(386,99,255,alarmLabels[alarmLevel],alarmLevel?green:muted);
    lcd().fillRoundRect(653,82,150,58,12,alarmLevel?buttonBg:panel);
    centered(653,99,150,"試聴",alarmLevel?ink:muted);
    button(764,"地図の範囲",true);
    label(42,30,"表示する通報",ink,32);
    label(286,38,demo?"デモ中・設定は実受信用":"変更は自動保存されます",muted,20);
    char summary[48];
    snprintf(summary,sizeof summary,"%u / 12 種を表示",unsigned(__builtin_popcount(displayMask & allHazards)));
    label(42,101,summary,green);
    lcd().fillRoundRect(912,82,150,58,12,buttonBg);
    centered(912,99,150,"すべて",ink);
    lcd().fillRoundRect(1074,82,178,58,12,buttonBg);
    centered(1074,99,178,"すべて解除",ink);
    for (unsigned i=0;i<12;++i) {
        const auto &option=filterOptions[i];
        const int x=42+(i/6)*610, y=160+(i%6)*70;
        const bool enabled=displayMask & (1u<<option.hazard);
        lcd().fillRoundRect(x,y,580,56,12,enabled?0x153443:panel);
        label(x+22,y+16,option.label,enabled?ink:muted);
        lcd().fillRoundRect(x+494,y+12,62,32,16,enabled?green:0x395267);
        lcd().fillCircle(x+(enabled?540:510),y+28,12,enabled?bg:ink);
    }
    char timer[52]="自動切替   オフ";
    if (intervals[intervalIndex]) snprintf(timer,sizeof timer,"自動切替   %u秒",intervals[intervalIndex]);
    button(42,timer,true);
    label(292,650,gpsFix?"警報音は現在地の対象通報のみ":"GPS測位待ち・警報音は停止中",gpsFix?muted:amber,20);
    button(1028,"完了",true,true);
}

void saveFilter() {
    preferences.putUShort("display",displayMask);
    dirty=true;
}
} // namespace

void setup() {
    auto cfg = M5.config();
    cfg.external_display_value=0;
    cfg.output_power=true;
    M5.begin(cfg);
    Serial.begin(115200);
    setenv("TZ","JST-9",1);
    tzset();
    if (lcd().width()<lcd().height()) lcd().setRotation(1);
    canvas.setPsram(true);
    canvas.setColorDepth(16);
    if (canvas.createSprite(1280,720)) surface=&canvas;
    lcd().setTextWrap(false);
    gps.setRxBufferSize(8192);
    gps.begin(115200,SERIAL_8N1,54,53);
    preferences.begin("qzss-dcr",false);
    const auto savedSound=preferences.getUChar("updateSound",static_cast<uint8_t>(updateSound));
    if (savedSound<std::size(updateLabels)) updateSound=static_cast<UpdateSound>(savedSound);
    alarmLevel=preferences.getUChar("alarm",2);
    if (alarmLevel>=std::size(alarmVolumes)) alarmLevel=2;
    rangeIndex=preferences.getUChar("mapRange",0);
    if (rangeIndex>wideRange) rangeIndex=0;
    displayMask=preferences.getUShort("display",allHazards);
    intervalIndex=preferences.getUChar("rotation",3);
    if (intervalIndex>=std::size(intervals)) intervalIndex=3;
    configure();
}

void loop() {
    if (gpsFix && millis()-lastFix>=fixTimeout) { gpsFix=false; dirty=true; }
    M5.update();
    auto touch=M5.Touch.getDetail();
    const int dx=touch.distanceX(),dy=touch.distanceY();
    const bool dashboard=!mapPicker && !settingsMode;
    if (dashboard && touch.isPressed()) lastTurn=millis();
    if (dashboard && touch.wasReleased() && touch.base_y>=62 &&
        (abs(dx)>=64 || abs(dy)>=64)) {
        if (abs(dx)*2>=abs(dy)*3) navigate(dx<0?Move::nextGroup:Move::previousGroup);
        else if (abs(dy)*2>=abs(dx)*3) navigate(dy<0?Move::nextPage:Move::previousPage);
    } else if (touch.wasReleased() && abs(dx)<=20 && abs(dy)<=20) {
        touch.x=touch.base_x;
        touch.y=touch.base_y;
        if (mapPicker) {
            if (touch.y>=628 && touch.x>=996) {
                mapPicker=false;
                lastTurn=millis();
            } else if (touch.x>=724 && touch.y>=56 && touch.y<134) {
                rangeIndex=touch.x<997?targetRange:wideRange;
                preferences.putUChar("mapRange",rangeIndex);
            } else if (touch.x>=724 && touch.y>=134 && touch.y<570) {
                const unsigned col=touch.x>=997?1:0;
                const unsigned row=(touch.y-134)/72;
                const unsigned i=row*2+col;
                if (i<std::size(ranges) && i!=rangeIndex) {
                    rangeIndex=i;
                    preferences.putUChar("mapRange",rangeIndex);
                }
            }
            dirty=true;
        } else if (settingsMode) {
            if (touch.y>=12 && touch.y<70 && touch.x>=554 && touch.x<724) {
                if (!demo) demoReports.load();
                refreshLive(false);
                demo=!demo;
                browsing=settingsMode=false;
                selectReport(0);
            } else if (touch.y>=12 && touch.y<70 && touch.x>=912 && touch.x<1252) {
                const auto mode=(static_cast<unsigned>(updateSound)+1)%std::size(updateLabels);
                updateSound=static_cast<UpdateSound>(mode);
                preferences.putUChar("updateSound",mode);
            } else if (touch.y>=12 && touch.y<70 && touch.x>=740 && touch.x<898) {
                if (updateSound!=UpdateSound::Off) playUpdateSound();
            } else if (touch.y>=626 && touch.y<696 && touch.x>=1028) {
                settingsMode=false;
                refreshLive(!demo);
                if (browsing) selectReport(0);
            } else if (touch.y>=626 && touch.y<696 && touch.x>=764 && touch.x<994) {
                mapPicker=true;
            } else if (touch.y>=626 && touch.y<696 && touch.x>=42 && touch.x<272) {
                intervalIndex=(intervalIndex+1)%std::size(intervals);
                preferences.putUChar("rotation",intervalIndex);
            } else if (touch.y>=82 && touch.y<140 && touch.x>=386 && touch.x<641) {
                alarmLevel=(alarmLevel+1)%std::size(alarmVolumes);
                preferences.putUChar("alarm",alarmLevel);
                tonesLeft=0;
                M5.Speaker.stop(0);
            } else if (touch.y>=82 && touch.y<140 && touch.x>=653 && touch.x<803) {
                startAlarm();
            } else if (touch.y>=82 && touch.y<140 && touch.x>=912 && touch.x<1062) {
                displayMask=allHazards;
                saveFilter();
            } else if (touch.y>=82 && touch.y<140 && touch.x>=1074 && touch.x<1252) {
                displayMask=0;
                saveFilter();
            } else if (touch.y>=160 && touch.y<580) {
                const int col=touch.x>=652?1:0;
                const int row=(touch.y-160)/70;
                const unsigned index=col*6+row;
                if (touch.x>=42+col*610 && touch.x<42+col*610+580 && row>=0 && row<6 && index<sizeof(filterOptions)/sizeof(filterOptions[0])) {
                    displayMask ^= 1u<<filterOptions[index].hazard;
                    saveFilter();
                }
            }
            dirty=true;
        } else if (touch.x<722 && touch.y>=62) {
            mapPicker=true;
            dirty=true;
        } else if (touch.y<62 && touch.x>=1050 && touch.x<1162) {
            lastTurn=millis();
            if (demo) demo=false;
            else browsing=!browsing;
            selectReport(0);
            dirty=true;
        } else if (touch.y<62 && touch.x>=1162) {
            settingsMode=true;
            dirty=true;
        } else if (touch.x>=730 && touch.x<1264 && touch.y>=66 && touch.y<704) {
            advanceReport();
        }
    }
    unsigned mt43Before = rx.mt43;
    uint64_t previous=browsing && rx.count?rx.groupKey(selected):0;
    while (gps.available()) {
        int b=gps.read();
        if (b<0) break;
        seen=true;
        lastByte=millis();
        const bool hadFix=gpsFix;
        clockByte(b);
        if (gpsFix!=hadFix) dirty=true;
        if (rx.feed(b,lastByte)) {
            const auto &incoming=rx.at(0);
            Serial.println(incoming.text.c_str());
            if (live.add(incoming,lastByte,rx)) {
                if (!incoming.training) soundNewReport(live.at(0));
                refreshLive(!incoming.training && (displayMask & (1u<<incoming.hazard)));
            }
            if (browsing) {
                unsigned pos=0;
                while (pos<rx.groupCount() && rx.groupKey(pos)!=previous) ++pos;
                unsigned oldPage=page;
                selectReport(pos<rx.groupCount()?pos:0);
                previous=rx.groupKey(selected);
                if (pos<rx.groupCount() && oldPage*rows<lines.size()) page=oldPage;
            }
        }
    }
    uint32_t now=millis();
    updateAlarm(now);
    if (now-lastExpiry>=1000) {
        lastExpiry=now;
        if (live.expire(now)) refreshLive(false);
    }
    const unsigned seconds=intervals[intervalIndex];
    if (!mapPicker && !settingsMode && !browsing && view().count && seconds && now-lastTurn>=seconds*1000u) {
        if ((page+1)*rows<lines.size()) { ++page; dirty=true; }
        else {
            const unsigned groups=view().groupCount();
            unsigned next=(selected+1)%groups;
            if (!view().at(0).training && view().groupMember(next,0).training) next=0;
            if (next!=selected || page) selectReport(next);
        }
        lastTurn=now;
    }
    if (!settingsMode && rx.mt43!=mt43Before) dirty=true;
    if ((!rx.qsm || now-rx.lastQsm>15000) && now-lastConfig>15000) configure();
    if (dirty || ((!settingsMode || mapPicker) && now-lastDraw>=1000)) {
        lcd().fillScreen(bg);
        if (mapPicker) drawMapPicker();
        else if (settingsMode) drawSettings();
        else {
            statusBar(now);
            drawReport();
        }
        if (surface==&canvas) canvas.pushSprite(0,0);
        dirty=false;
        lastDraw=now;
    }
    delay(4);
}
