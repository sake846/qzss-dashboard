#include <M5Unified.h>
#include <Preferences.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>
#include <vector>
#include "LiveReports.h"
#include "JapanMapData.h"

uint32_t QzssDcr::receiverMillis() { return millis(); }

namespace {
Receiver rx;
LiveReports live;
ReportList visible;
bool browsing=false;
uint32_t lastTurn=0, lastExpiry=0;
constexpr unsigned intervals[]={0,5,10,15,30,60};
unsigned intervalIndex=3;
const ReportList &view() { return browsing?static_cast<const ReportList &>(rx):visible; }
HardwareSerial gps(1);
M5Canvas canvas(&M5.Display);
lgfx::LovyanGFX *surface=&M5.Display;
lgfx::LovyanGFX &lcd() { return *surface; }
unsigned selected = 0, page = 0;
bool dirty = true, seen = false, synced = false, settingsMode = false, gpsFix = false;
double gpsLatitude = 0, gpsLongitude = 0;
uint32_t lastByte, lastConfig, lastDraw;
struct TextLine { std::string text; bool title; };
std::vector<TextLine> lines;
std::string issue;
constexpr uint32_t buttonBg=0x204159, rule=0x29475c;
constexpr int rows = 10;
constexpr uint32_t bg = 0x091622, panel = 0x112739, ink = 0xf2f6fc;
constexpr uint32_t muted = 0x9ab6c9, green = 0x49e3bb, amber = 0xffbf61;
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

bool parseNmeaCoordinate(const char *value, const char *hemisphere, bool latitude, double &coordinate) {
    if (!value || !hemisphere || (latitude ? strlen(value)<4 : strlen(value)<5)) return false;
    char *end = nullptr;
    const double raw = strtod(value,&end);
    if (!end || *end || raw<0) return false;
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

void selectReport(unsigned index) {
    lastTurn=millis();
    selected=index;
    page=0;
    lines.clear();
    issue.clear();
    dirty=true;
    if (!view().count) return;
    lcd().setFont(&fonts::lgfxJapanGothic_32);
    const unsigned members=view().groupSize(index);
    for (unsigned member=0;member<members;++member) {
        std::string_view body=view().groupMember(index,member).text;
        const auto split=body.find('\n');
        if (split!=body.npos) {
            if (!member) issue=body.substr(0,split);
            else if (!browsing) lines.push_back({std::string(body.substr(0,split)),true});
            body.remove_prefix(split+1);
        }
        bool title=true;
        std::string line;
        auto flush=[&]() {
            if (!line.empty()) lines.push_back({line,title});
            line.clear();
        };
        while (!body.empty()) {
            size_t n=1;
            while (n<body.size() && (body[n]&0xc0)==0x80) ++n;
            auto glyph=body.substr(0,n);
            body.remove_prefix(n);
            if (glyph=="\n") { flush(); title=false; continue; }
            if (n>3 || (line.empty() && glyph==" ")) continue;
            line.append(glyph);
            if (lcd().textWidth(line.c_str())>658) {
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
    uint64_t key=visible.count && !browsing?visible.groupKey(selected):0;
    const unsigned oldPage=page;
    const uint32_t oldTurn=lastTurn;
    visible=live;
    visible.setDisplayMask(displayMask);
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

void topHeader() {
    lcd().fillRoundRect(28,16,46,46,12,green);
    for (int i=0;i<4;++i) lcd().fillRoundRect(37+i*8,43-i*6,5,9+i*6,2,bg);
    label(90,23,"みちびき  災危通報",ink,32);
    char mode[64];
    if (browsing) strcpy(mode,"受信履歴  /  過去の情報");
    else if (intervals[intervalIndex]) snprintf(mode,sizeof mode,"現在  /  %u秒ごとに自動切替",intervals[intervalIndex]);
    else strcpy(mode,"現在  /  手動切替");
    label(404,29,mode,browsing?amber:green,20);
    lcd().fillRoundRect(1150,14,102,52,12,buttonBg);
    centered(1150,28,102,"設定",ink);
}

void statusBar(uint32_t now) {
    const bool live=seen && now-lastByte<3500;
    const bool qsm=live && rx.qsm && now-rx.lastQsm<5000;
    const bool l1s=qsm && rx.valid && now-rx.lastValid<5000;
    char s[64];
    time_t t=time(nullptr);
    if (synced) strftime(s,sizeof s,"%H:%M:%S JST",localtime(&t));
    centered(886,23,250,synced?s:"時刻同期待ち",ink,32);
    topHeader();
    lcd().fillRoundRect(28,79,1224,48,12,panel);
    auto metric=[](int x,const char *text,uint32_t color) {
        lcd().fillCircle(x,103,5,color);
        label(x+15,93,text,color,20);
    };
    metric(52,live?"UART  接続中":"UART  待機",live?green:muted);
    snprintf(s,sizeof s,"QZQSM   %u",rx.qsm);
    metric(266,s,qsm?green:muted);
    if (l1s) snprintf(s,sizeof s,"L1S   J%02u   MT%u",rx.sv,rx.mt);
    metric(526,l1s?s:"L1S  待機",l1s?green:muted);
    snprintf(s,sizeof s,"MT43   %u",rx.mt43);
    metric(810,s,rx.mt43?ink:muted);
    snprintf(s,sizeof s,"破棄   %u",rx.badNmea+rx.badFrame);
    metric(1046,s,rx.badNmea+rx.badFrame?amber:muted);
}

void mapPoint(double latitude, double longitude, int &x, int &y) {
    constexpr double lonMin=122.0, lonMax=146.4, latMin=23.5, latMax=46.2;
    constexpr double xStretch=1.12;
    constexpr double plotX=50, plotY=201, plotWidth=436, plotHeight=311;
    double scaleX=plotWidth/((lonMax-lonMin)*xStretch);
    double scaleY=plotHeight/(latMax-latMin);
    double scale=scaleX<scaleY?scaleX:scaleY;
    double mapWidth=(lonMax-lonMin)*xStretch*scale;
    double mapHeight=(latMax-latMin)*scale;
    double left=plotX+(plotWidth-mapWidth)/2;
    double top=plotY+(plotHeight-mapHeight)/2;
    x=static_cast<int>(std::lround(left+(longitude-lonMin)*xStretch*scale));
    y=static_cast<int>(std::lround(top+(latMax-latitude)*scale));
}

bool insideJapanMap(double latitude, double longitude) {
    return longitude>=122.0 && longitude<=146.4 && latitude>=23.5 && latitude<=46.2;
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

void drawJapanMap() {
    const bool training=view().count && view().groupMember(selected,0).training;
    const uint32_t areaColor=training?muted:amber;
    const uint32_t pointColor=training?0xb0bcd6:0xff7186;
    lcd().fillRoundRect(28,142,480,466,18,panel);
    label(50,164,"日本地図",ink);
    const MapOverlay combined=view().groupCount()?view().groupMap(selected):MapOverlay{};
    const MapOverlay *overlay=view().groupCount()?&combined:nullptr;
    unsigned prefectureCount=0;
    if (overlay) for (unsigned p=0;p<47;++p) prefectureCount+=(overlay->prefectures>>p)&1;
    char regionSummary[72];
    if (overlay && overlay->regionsOutsideJapan)
        snprintf(regionSummary,sizeof regionSummary,"対象 %u / 地図外 %u",overlay->regionCount,overlay->regionsOutsideJapan);
    else snprintf(regionSummary,sizeof regionSummary,"対象 %u地域 / %u県",overlay?overlay->regionCount:0,prefectureCount);
    label(250,166,regionSummary,overlay && overlay->regionCount?areaColor:muted,20);
    lcd().drawFastHLine(50,205,436,rule);
    for (int x=68;x<480;x+=40) lcd().drawFastVLine(x,212,302,0x173447);
    for (int y=232;y<514;y+=40) lcd().drawFastHLine(50,y,436,0x173447);
    lcd().fillTriangle(76,223,68,248,76,243,ink);
    lcd().fillTriangle(76,223,84,248,76,243,muted);
    label(69,253,"N",muted,20);
    lcd().drawFastHLine(50,521,436,rule);
    for (const auto &ring : JapanMapData::rings) {
        if (ring.count<2) continue;
        for (unsigned i=1; i<ring.count; ++i) {
            const auto &a=JapanMapData::points[ring.start+i-1];
            const auto &b=JapanMapData::points[ring.start+i];
            int x1,y1,x2,y2;
            mapPoint(a.lat,a.lon,x1,y1);
            mapPoint(b.lat,b.lon,x2,y2);
            const bool selectedRegion=overlay && (overlay->prefectures&(uint64_t{1}<<(ring.prefecture-1)));
            lcd().drawLine(x1,y1,x2,y2,selectedRegion?areaColor:0x6199ae);
        }
    }
    if (gpsFix && insideJapanMap(gpsLatitude,gpsLongitude)) drawMarker(gpsLatitude,gpsLongitude,green,true);
    const unsigned coordinateCount=view().groupCount()?view().groupCoordinateCount(selected):0;
    const bool hasCoordinate=coordinateCount!=0;
    for (unsigned i=0;i<view().groupSize(selected);++i) {
        const auto &entry=view().groupMember(selected,i).map;
        if (entry.hasCoordinate && insideJapanMap(entry.latitude,entry.longitude))
            drawMarker(entry.latitude,entry.longitude,pointColor,false);
    }

    lcd().fillCircle(60,541,5,green);
    label(72,531,gpsFix?(insideJapanMap(gpsLatitude,gpsLongitude)?"GPS 現在地":"GPS 範囲外"):"GPS 測位待ち",gpsFix?green:muted,20);
    lcd().drawFastHLine(215,541,22,areaColor);
    label(245,531,"対象地域",overlay && overlay->regionCount?areaColor:muted,20);
    if (hasCoordinate) {
        lcd().fillCircle(390,541,5,pointColor);
        label(402,531,coordinateCount>1?"座標":overlay->coordinateHazard==12?"台風":"震源",pointColor,20);
    }
    char coordinates[90];
    if (gpsFix) {
        snprintf(coordinates,sizeof coordinates,"GPS %+.4f, %+.4f",gpsLatitude,gpsLongitude);
        label(50,554,coordinates,muted,20);
    }
    if (hasCoordinate) {
        if (coordinateCount>1)
            snprintf(coordinates,sizeof coordinates,"座標 %+.4f, %+.4f ほか%u件",overlay->latitude,overlay->longitude,coordinateCount-1);
        else
            snprintf(coordinates,sizeof coordinates,"%s %+.4f, %+.4f",overlay->coordinateHazard==12?"台風中心":"震源",overlay->latitude,overlay->longitude);
        label(50,578,coordinates,pointColor,20);
    }
}

void button(int x,const char *title,bool enabled,bool primary=false) {
    lcd().fillRoundRect(x,626,230,70,14,enabled?(primary?green:buttonBg):panel);
    centered(x,648,230,title,enabled?(primary?bg:ink):0x688398);
}

void drawReport() {
    drawJapanMap();
    lcd().fillRoundRect(528,142,724,466,18,panel);
    const unsigned groups=view().groupCount();
    if (!groups) {
        const bool off=!browsing && !displayMask;
        for (int radius=24;radius<=72;radius+=24) lcd().drawCircle(890,296,radius,0x285365);
        lcd().drawLine(890,296,940,246,green);
        lcd().fillCircle(920,266,6,green);
        lcd().fillCircle(890,296,6,green);
        centered(528,396,724,browsing?"受信履歴はありません":off?"全種別が非表示です":"現在表示する通報はありません",ink,32);
        const char *hint=browsing?"現在の表示に戻るには右下をタップ":off?"表示設定で通報種別を選択してください":
            !seen?"GPSユニットの接続を確認してください":
            !rx.valid?"空の開けた場所で衛星信号を待ってください":
            rx.mt43?"表示設定で選択した通報を待っています":"L1S 受信済み  /  MT43 待機中";
        centered(528,454,724,hint,muted);
    } else {
        const auto &r=view().groupMember(selected,0);
        const uint32_t accent=r.training?muted:
            issue.starts_with("【最優先】")?0xff8290:issue.starts_with("【優先】")?amber:green;
        char s[112];
        lcd().fillRoundRect(548,160,5,32,2,accent);
        label(563,166,issue.c_str(),accent,20);
        snprintf(s,sizeof s,"%u電文",view().groupSize(selected));
        centered(1110,166,120,s,muted,20);
        lcd().drawFastHLine(552,205,676,rule);
        for (unsigned i=0;i<rows && page*rows+i<lines.size();++i) {
            const auto &line=lines[page*rows+i];
            const int y=218+i*34;
            label(line.title?552:566,y,line.text.c_str(),line.title?accent:ink,32);
        }
        lcd().drawFastHLine(552,566,676,rule);
        char stamp[24]="未同期";
        if (r.received) strftime(stamp,sizeof stamp,"%H:%M:%S",localtime(&r.received));
        if (browsing)
            snprintf(s,sizeof s,"履歴 %u/%u    J%02u  受信 %s    計%u回",
                     selected+1,groups,r.sv,stamp,rx.groupRepeats(selected));
        else
            snprintf(s,sizeof s,"種別 %u/%u    J%02u  受信 %s",selected+1,groups,r.sv,stamp);
        label(552,577,s,muted,20);
        snprintf(s,sizeof s,"%u / %u 頁",page+1,unsigned((lines.size()+rows-1)/rows));
        centered(1096,577,144,s,ink,20);
    }
    button(28,browsing?"＜ 新しい通報":"＜ 前の種別",browsing?selected>0:groups>1);
    button(278,browsing?"古い通報 ＞":"次の種別 ＞",browsing?selected+1<groups:groups>1);
    button(528,"＜ 前ページ",page>0 && groups);
    button(778,"次ページ ＞",groups && (page+1)*rows<lines.size(),true);
    button(1028,browsing?"現在に戻る":"受信履歴",true,true);
}

void drawSettings() {
    label(42,30,"表示する通報",ink,32);
    label(286,38,"変更は自動保存されます",muted,20);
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
    label(300,650,"非表示の通報も受信履歴に残ります",muted,20);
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
    displayMask=preferences.getUShort("display",allHazards);
    intervalIndex=preferences.getUChar("rotation",3);
    if (intervalIndex>=std::size(intervals)) intervalIndex=3;
    configure();
}

void loop() {
    M5.update();
    auto touch=M5.Touch.getDetail();
    if (touch.wasPressed()) {
        if (settingsMode) {
            if (touch.y>=626 && touch.y<696 && touch.x>=1028) {
                settingsMode=false;
                refreshLive(true);
                if (browsing) selectReport(0);
            } else if (touch.y>=626 && touch.y<696 && touch.x>=42 && touch.x<272) {
                intervalIndex=(intervalIndex+1)%std::size(intervals);
                preferences.putUChar("rotation",intervalIndex);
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
        } else if (touch.y>=14 && touch.y<66 && touch.x>=1150) {
            settingsMode=true;
            dirty=true;
        } else if (touch.y>=626 && touch.y<696) {
            int x=touch.x-28;
            if (x>=0 && x%250<230) {
                lastTurn=millis();
                const unsigned groups=view().groupCount();
                switch (x/250) {
                    case 0: if (selected) selectReport(selected-1); else if (!browsing && groups) selectReport(groups-1); break;
                    case 1: if (selected+1<groups) selectReport(selected+1); else if (!browsing) selectReport(0); break;
                    case 2: if (page) --page; break;
                    case 3: if ((page+1)*rows<lines.size()) ++page; break;
                    case 4:
                        browsing=!browsing;
                        selectReport(0);
                        break;
                }
                dirty=true;
            }
        }
    }
    unsigned mt43Before = rx.mt43;
    uint64_t previous=browsing && rx.count?rx.groupKey(selected):0;
    while (gps.available()) {
        int b=gps.read();
        if (b<0) break;
        seen=true;
        lastByte=millis();
        clockByte(b);
        if (rx.feed(b,lastByte)) {
            const auto &incoming=rx.at(0);
            Serial.println(incoming.text.c_str());
            if (live.add(incoming,lastByte,rx))
                refreshLive(!incoming.training && (displayMask & (1u<<incoming.hazard)));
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
    if (now-lastExpiry>=1000) {
        lastExpiry=now;
        if (live.expire(now)) refreshLive(false);
    }
    const unsigned seconds=intervals[intervalIndex];
    if (!settingsMode && !browsing && visible.count && seconds && now-lastTurn>=seconds*1000u) {
        if ((page+1)*rows<lines.size()) { ++page; dirty=true; }
        else {
            const unsigned groups=visible.groupCount();
            unsigned next=(selected+1)%groups;
            if (!visible.at(0).training && visible.groupMember(next,0).training) next=0;
            if (next!=selected || page) selectReport(next);
        }
        lastTurn=now;
    }
    if (!settingsMode && rx.mt43!=mt43Before) dirty=true;
    if ((!rx.qsm || now-rx.lastQsm>15000) && now-lastConfig>15000) configure();
    if (dirty || (!settingsMode && now-lastDraw>=1000)) {
        lcd().fillScreen(bg);
        if (settingsMode) drawSettings();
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
