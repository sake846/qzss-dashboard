#include <M5Unified.h>
#include <Preferences.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>
#include <vector>
#include "Receiver.h"
#include "JapanMapData.h"

uint32_t QzssDcr::receiverMillis() { return millis(); }

namespace {
Receiver rx;
HardwareSerial gps(1);
auto &lcd = M5.Display;
unsigned selected = 0, page = 0;
bool dirty = true, seen = false, synced = false, settingsMode = false, gpsFix = false;
double gpsLatitude = 0, gpsLongitude = 0;
uint32_t lastByte, lastConfig, lastDraw;
std::vector<std::string> lines;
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
    lcd.setFont(size==32 ? &fonts::lgfxJapanGothic_32 : size==20 ? &fonts::lgfxJapanGothicP_20 : &fonts::lgfxJapanGothic_24);
    lcd.setTextColor(color);
    lcd.drawString(s,x,y);
}

void selectReport(unsigned index) {
    selected=index;
    page=0;
    lines.clear();
    lcd.setFont(&fonts::lgfxJapanGothic_32);
    std::string line;
    bool skipIcon=false;
    for (unsigned char c : rx.at(index).text) {
        // The built-in Japanese font has no supplementary-plane emoji.
        if ((c & 0xc0)!=0x80) skipIcon=c>=0xf0;
        if (skipIcon) continue;
        if (c=='\n') { lines.push_back(line); line.clear(); continue; }
        if ((c & 0xc0)!=0x80 && !line.empty() && lcd.textWidth(line.c_str())>660) {
            lines.push_back(line);
            line.clear();
        }
        line += c;
    }
    if (!line.empty()) lines.push_back(line);
    dirty=true;
}

void topHeader() {
    label(34,22,"みちびき　災害・危機管理通報",ink,32);
    label(560,28,"QZSS  /  L1S  /  DCR",green);
    lcd.fillRoundRect(1150,14,102,52,12,0x20516a);
    label(1170,26,"設定",ink);
}

void statusBar(uint32_t now) {
    bool live = seen && now-lastByte<3500;
    bool qsm = live && rx.qsm && now-rx.lastQsm<5000;
    bool l1s = qsm && rx.valid && now-rx.lastValid<5000;
    char s[100];
    lcd.fillRect(915,16,225,48,bg);
    time_t t = time(nullptr);
    if (synced) strftime(s,sizeof s,"%H:%M:%S JST",localtime(&t));
    label(922,22,synced?s:"時刻同期待ち",muted,32);
    topHeader();
    lcd.fillRoundRect(28,84,1224,88,16,panel);
    label(52,114,live?"UART  通信中":"UART  待機",live?green:amber);
    snprintf(s,sizeof s,"QZQSM  %u",rx.qsm);
    label(272,114,s,qsm?green:muted);
    if (l1s) snprintf(s,sizeof s,"L1S  J%02u  MT%u",rx.sv,rx.mt);
    else strcpy(s,"L1S  待機");
    label(532,114,s,l1s?green:muted);
    snprintf(s,sizeof s,"MT43  %u",rx.mt43);
    label(830,114,s,ink);
    snprintf(s,sizeof s,"破棄  %u",rx.badNmea+rx.badFrame);
    label(1050,114,s,rx.badNmea+rx.badFrame?amber:muted);
}

void mapPoint(double latitude, double longitude, int &x, int &y) {
    constexpr double lonMin=122.0, lonMax=146.4, latMin=23.5, latMax=46.2;
    constexpr double xStretch=1.12;
    constexpr double plotX=50, plotY=248, plotWidth=436, plotHeight=270;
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
    lcd.fillCircle(x,y,7,color);
    lcd.drawCircle(x,y,12,color);
    if (cross) {
        lcd.drawFastHLine(x-17,y,35,color);
        lcd.drawFastVLine(x,y-17,35,color);
    }
}

void drawJapanMap() {
    lcd.fillRoundRect(28,190,480,416,16,panel);
    label(50,208,"日本地図",ink);
    const MapOverlay *overlay=rx.count?&rx.at(selected).map:nullptr;
    unsigned prefectureCount=0;
    if (overlay) for (unsigned p=0;p<47;++p) prefectureCount+=(overlay->prefectures>>p)&1;
    char regionSummary[72];
    if (overlay && overlay->regionsOutsideJapan)
        snprintf(regionSummary,sizeof regionSummary,"対象 %u / 地図外 %u",overlay->regionCount,overlay->regionsOutsideJapan);
    else snprintf(regionSummary,sizeof regionSummary,"対象 %u地域 / %u県",overlay?overlay->regionCount:0,prefectureCount);
    label(276,212,regionSummary,overlay && overlay->regionCount?amber:muted,20);
    lcd.setFont(&fonts::lgfxJapanGothic_24);
    for (const auto &ring : JapanMapData::rings) {
        if (ring.count<2) continue;
        for (unsigned i=1; i<ring.count; ++i) {
            const auto &a=JapanMapData::points[ring.start+i-1];
            const auto &b=JapanMapData::points[ring.start+i];
            int x1,y1,x2,y2;
            mapPoint(a.lat,a.lon,x1,y1);
            mapPoint(b.lat,b.lon,x2,y2);
            const bool selectedRegion=overlay && (overlay->prefectures&(uint64_t{1}<<(ring.prefecture-1)));
            lcd.drawLine(x1,y1,x2,y2,selectedRegion?amber:0x4b8490);
        }
    }
    if (gpsFix && insideJapanMap(gpsLatitude,gpsLongitude)) drawMarker(gpsLatitude,gpsLongitude,green,true);
    const bool hasCoordinate=overlay && overlay->hasCoordinate;
    if (hasCoordinate && insideJapanMap(overlay->latitude,overlay->longitude))
        drawMarker(overlay->latitude,overlay->longitude,0xff7186,false);

    lcd.fillCircle(60,541,5,green);
    label(72,531,gpsFix?(insideJapanMap(gpsLatitude,gpsLongitude)?"GPS 現在地":"GPS 範囲外"):"GPS 測位待ち",gpsFix?green:muted,20);
    lcd.drawFastHLine(215,541,22,amber);
    label(245,531,"対象地域",overlay && overlay->regionCount?amber:muted,20);
    if (hasCoordinate) {
        lcd.fillCircle(390,541,5,0xff7186);
        label(402,531,rx.at(selected).hazard==12?"台風":"座標",0xff7186,20);
    }
    char coordinates[90];
    if (gpsFix) {
        snprintf(coordinates,sizeof coordinates,"GPS %+.4f, %+.4f",gpsLatitude,gpsLongitude);
        label(50,554,coordinates,muted,20);
    }
    if (hasCoordinate) {
        snprintf(coordinates,sizeof coordinates,"%s %+.4f, %+.4f",rx.at(selected).hazard==12?"台風中心":"震源",overlay->latitude,overlay->longitude);
        label(50,578,coordinates,0xff7186,20);
    }
}

void button(int x, const char *title, bool enabled) {
    lcd.fillRoundRect(x,626,230,70,14,enabled?0x20516a:panel);
    label(x+18,648,title,enabled?ink:muted);
}

void drawReport() {
    drawJapanMap();
    lcd.fillRoundRect(528,190,724,416,16,panel);
    if (!rx.count) {
        label(552,210,rx.mt43?"表示対象の通報はありません":"災危通報を待っています",ink,32);
        label(552,277,rx.mt43?"表示設定で通報種別を選択してください":"受信すると本文と震源位置を表示します",muted);
        button(28,"＜ 新しい通報",false);
        button(278,"古い通報 ＞",false);
        button(528,"＜ 前ページ",false);
        button(778,"次ページ ＞",false);
        button(1028,"表示設定",true);
        return;
    }
    char s[140];
    const auto &r = rx.at(selected);
    char stamp[32]="時刻未同期";
    if (r.received) strftime(stamp,sizeof stamp,"%m/%d %H:%M:%S JST",localtime(&r.received));
    snprintf(s,sizeof s,"%s %u/%u  J%02u  %s  ×%u",
             selected?"履歴":"最新",selected+1,rx.count,r.sv,stamp,r.repeats);
    label(550,208,s,r.training?amber:green);
    snprintf(s,sizeof s,"%u / %u 頁",page+1,unsigned((lines.size()+rows-1)/rows));
    label(1158,208,s,muted);
    lcd.drawFastHLine(550,245,680,0x29475c);
    for (unsigned i=0; i<rows && page*rows+i<lines.size(); ++i)
        label(552,254+i*35,lines[page*rows+i].c_str(),i==0 && r.training?amber:ink,32);
    button(28,"＜ 新しい通報",selected>0);
    button(278,"古い通報 ＞",selected+1<rx.count);
    button(528,"＜ 前ページ",page>0);
    button(778,"次ページ ＞",(page+1)*rows<lines.size());
    button(1028,"表示設定",true);
}

void drawSettings() {
    lcd.fillScreen(bg);
    topHeader();
    label(42,88,"表示する通報種別を選択",ink,32);
    unsigned enabledCount = 0;
    for (const auto &option : filterOptions)
        if (displayMask & (1u << option.hazard)) ++enabledCount;
    char summary[48];
    snprintf(summary,sizeof summary,"%u / %u 種を表示",enabledCount,unsigned(sizeof(filterOptions)/sizeof(filterOptions[0])));
    label(720,100,summary,muted);
    lcd.fillRoundRect(912,82,150,58,12,0x20516a);
    label(940,98,"すべて",ink);
    lcd.fillRoundRect(1074,82,178,58,12,0x20516a);
    label(1090,98,"すべて解除",ink);
    for (unsigned i=0; i<sizeof(filterOptions)/sizeof(filterOptions[0]); ++i) {
        const auto &option=filterOptions[i];
        const int col=i/6, row=i%6;
        const int x=42+col*610, y=160+row*70;
        const bool enabled=displayMask & (1u<<option.hazard);
        lcd.fillRoundRect(x,y,580,56,12,enabled?0x173d4a:panel);
        lcd.drawRoundRect(x,y,580,56,12,enabled?green:0x29475c);
        lcd.fillRoundRect(x+14,y+12,34,32,7,enabled?green:0x29475c);
        if (enabled) label(x+20,y+13,"✓",bg);
        label(x+64,y+15,option.label,enabled?ink:muted);
    }
    label(42,626,"選択は自動保存されます",muted);
    lcd.fillRoundRect(1028,626,230,70,14,0x20516a);
    label(1100,648,"戻る",ink);
}

void saveFilter() {
    preferences.putUShort("display",displayMask);
    rx.setDisplayMask(displayMask);
    if (rx.count) selectReport(0);
    else dirty=true;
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
    if (lcd.width()<lcd.height()) lcd.setRotation(1);
    lcd.fillScreen(bg);
    lcd.setTextWrap(false);
    topHeader();
    label(36,648,"AT6668    PORT.A    115200 bps",muted);
    gps.setRxBufferSize(8192);
    gps.begin(115200,SERIAL_8N1,54,53);
    preferences.begin("qzss-dcr",false);
    displayMask=preferences.getUShort("display",allHazards);
    rx.setDisplayMask(displayMask);
    configure();
}

void loop() {
    M5.update();
    auto touch=M5.Touch.getDetail();
    if (touch.wasPressed()) {
        if (settingsMode) {
            if (touch.y>=626 && touch.y<696 && touch.x>=1028) {
                settingsMode=false;
                if (rx.count) selectReport(0);
                else dirty=true;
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
        } else if (rx.count && touch.y>=626 && touch.y<696) {
            int x=touch.x-28;
            if (x>=0 && x%250<230) {
                switch (x/250) {
                    case 0: if (selected) selectReport(selected-1); break;
                    case 1: if (selected+1<rx.count) selectReport(selected+1); break;
                    case 2: if (page) --page; break;
                    case 3: if ((page+1)*rows<lines.size()) ++page; break;
                    case 4: settingsMode=true; dirty=true; break;
                }
                dirty=true;
            }
        }
    }
    unsigned repeats = rx.count ? rx.at(selected).repeats : 0;
    unsigned mt43Before = rx.mt43;
    while (gps.available()) {
        int b=gps.read();
        if (b<0) break;
        seen=true;
        lastByte=millis();
        clockByte(b);
        if (rx.feed(b,lastByte)) {
            selectReport(0);
            Serial.println(rx.at(0).text.c_str());
        }
    }
    uint32_t now=millis();
    if (rx.mt43!=mt43Before) dirty=true;
    if (rx.count && rx.at(selected).repeats!=repeats) dirty=true;
    if ((!rx.qsm || now-rx.lastQsm>15000) && now-lastConfig>15000) configure();
    if (dirty || now-lastDraw>=1000) {
        if (settingsMode) drawSettings();
        else {
            statusBar(now);
            if (dirty) drawReport();
        }
        dirty=false;
        lastDraw=now;
    }
    delay(4);
}
