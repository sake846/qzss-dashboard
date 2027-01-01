#include <M5Unified.h>
#include <FS.h>
#include <Preferences.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>
#include <utility>
#include <vector>
#include <functional>
#include "LiveReports.h"
#include "DemoReports.h"
#include "RegionalDisplay.h"
#include "EewLayout.h"
#include "JapanMapData.h"
#include "SurroundingMapData.h"
#include "MapFit.h"
#include "MapShade.h"
#include "JmaPrefectureBoundaries.h"
#include "FloodRiverData.h"
#include "GnssDcrInput.h"
#include "GnssDecodeWorker.h"
#include "UsbVcpStream.h"
#include "AquariumDisplay.h"

uint32_t QzssDcr::receiverMillis() { return millis(); }

namespace {
Receiver rx;
GnssDecodeWorker gnssDecodeWorker;
LiveReports live;
ReportList visible;
DemoReports demoReports;
unsigned binaryDcrFrames=0;
uint32_t lastBinaryDcr=0;
uint32_t lastReceiverStatsSync=0;
bool demo=false;
bool includeRemoteIslands=false;
bool largeText=false;
uint32_t lastTurn=0, lastExpiry=0;
constexpr unsigned intervals[]={0,5,10,15,30,60};
constexpr int touchTapSlop=40,touchSwipeThreshold=48;
unsigned intervalIndex=3;
const ReportList &view() {
    if (demo) return demoReports;
    return visible;
}
HardwareSerial gps(1);
UsbVcpStream usbGps;
enum class GnssPort : uint8_t { Grove, Usb };
enum class GnssPortMode : uint8_t { Auto, GroveOnly, UsbOnly };
GnssPortMode gnssPortMode=GnssPortMode::Auto;
constexpr const char *gnssPortLabels[]={"自動","PORT.Aのみ","USB-Aのみ"};
GnssPort gnssPort=GnssPort::Grove;
GnssModule gnssModule=GnssModule::Generic;
GnssDcrInput::Parser fallbackDcrParser;
bool usbHostStarted=false;
bool usbVbusEnabled=false;
enum class UsbRecovery : uint8_t { Watching, PowerOff, Retried };
UsbRecovery usbRecovery=UsbRecovery::Watching;
constexpr uint32_t gnssSilenceMs=15000;
bool gpsProbeActive=true, gpsReady=false;
uint8_t gpsProbeRate=0;
uint32_t gpsProbeStarted=0;
char gpsProbeLine[128];
size_t gpsProbeLength=0;
char usbProbeLine[128];
size_t usbProbeLength=0;
M5Canvas canvas(&M5.Display);
M5Canvas mapBackground(&M5.Display);
bool mapBackgroundAvailable=false, mapBackgroundReady=false;
M5Canvas mapFrame(&M5.Display);
bool mapFrameAvailable=false, mapFrameReady=false, mapFrameDirty=true, mapFrameGpsValid=false;
M5Canvas municipalLayer(&M5.Display);
bool municipalLayerAvailable=false,municipalLayerReady=false;
double municipalLayerLatitude=0,municipalLayerLongitude=0,municipalLayerHeight=0;
double mapFrameGpsLatitude=0,mapFrameGpsLongitude=0;
double mapFitGpsLatitude=0,mapFitGpsLongitude=0;
bool viewportFollowsGps=true;
constexpr int mapPanelX=564,mapPanelY=66,mapPanelWidth=700,mapPanelHeight=638;
lgfx::LovyanGFX *surface=&M5.Display;
lgfx::LovyanGFX &lcd() { return *surface; }
Stream &gnssStream() { return gnssPort==GnssPort::Usb?static_cast<Stream&>(usbGps):static_cast<Stream&>(gps); }

void applyReceiverStats() {
    const auto snapshot=gnssDecodeWorker.stats();
    rx.qsm=snapshot.qsm;
    rx.valid=snapshot.valid;
    rx.mt43=snapshot.mt43;
    rx.mt44=snapshot.mt44;
    rx.badNmea=snapshot.badNmea;
    rx.badFrame=snapshot.badFrame;
    rx.failed=snapshot.failed;
    rx.sv=snapshot.sv;
    rx.mt=snapshot.mt;
    rx.lastValid=snapshot.lastValid;
    rx.lastQsm=snapshot.lastQsm;
    rx.lastMt43=snapshot.lastMt43;
    rx.lastMt44=snapshot.lastMt44;
    binaryDcrFrames=snapshot.binaryFrames;
    lastBinaryDcr=snapshot.lastBinary;
}

unsigned selected = 0, page = 0;
bool dirty = true, seen = false, synced = false, settingsMode = false, gpsFix = false;
bool filterSettingsMode=false;
bool aquariumOnly = false;
constexpr uint8_t renderStatus=1, renderBody=2, renderMap=4, renderDetails=8, renderMarker=16;
constexpr uint8_t renderAll=renderStatus|renderBody|renderMap|renderDetails|renderMarker;
uint8_t dirtyRegions=renderAll;
void markDirty(uint8_t regions=renderAll) { dirty=true; dirtyRegions|=regions; }
bool receiverDetails=false;
bool rawFrameOverlay=false;
uint8_t rawFrameSnapshot[32]{};
uint8_t rawFrameSatellite=0;
bool rawFrameDcx=false;
uint32_t rawPressStarted=0;
bool rawPressTracking=false;
std::string headingScrollText;
uint32_t headingScrollColor=0,headingScrollAt=0;
int headingScrollX=0,headingScrollWidth=0,headingScrollOffset=0;
bool headingScrollActive=false;
bool drawnReportFullWidth=false;
bool tapActionPendingRelease=false;
bool mapZoomed=false;
double mapZoomLatitude=0,mapZoomLongitude=0,mapZoomHeight=2.0;
double gpsLatitude = 0, gpsLongitude = 0;
uint32_t lastByte, lastConfig, lastStatusUpdate, lastClockCheck;
struct TextLine {
    std::string text;
    bool title;
    uint32_t color=0;
    std::string stamp{};
    RegionalDisplay::Category category{};
    std::string right{};
    bool instruction=false;
    std::string third{};
    bool eewColumns=false;
    bool continuation=false;
    bool region=false;
    bool paragraphStart=false;
    bool sectionLabel=false;
    std::array<std::optional<uint32_t>,3> receivedAt{};
};
struct ReportSection {
    size_t start;
    std::string title,stamp;
    uint32_t color;
};
struct ReportLayout {
    std::vector<TextLine> lines;
    std::vector<ReportSection> sections;
    std::vector<RegionalDisplay::Warning> warnings;
    std::string issue;
};
ReportLayout selectedLayout;
auto &lines=selectedLayout.lines;
auto &sections=selectedLayout.sections;
auto &warnings=selectedLayout.warnings;
auto &issue=selectedLayout.issue;
std::vector<unsigned> reportPageOffsets;
const ReportList *pageCountSource=nullptr;
bool pageCountsDirty=true;
struct CachedPageCount { uint64_t key,signature; unsigned pages; };
std::vector<CachedPageCount> pageCounts;
#if defined(QZSS_ENABLE_DASHBOARD_PROFILE)
enum class ProfileStage : uint8_t { Layout, Map };
struct ProfileWindow { uint32_t since=0,maxUs=0,count=0; uint64_t totalUs=0; };
void recordProfile(ProfileStage stage,uint32_t elapsedUs) {
    static ProfileWindow windows[2];
    auto &window=windows[static_cast<unsigned>(stage)];
    const uint32_t now=millis();
    if (!window.since) window.since=now;
    window.totalUs+=elapsedUs;
    window.maxUs=std::max(window.maxUs,elapsedUs);
    ++window.count;
    if (now-window.since<5000) return;
    Serial.printf("[perf] %s n=%lu avg=%.2fms max=%.2fms\n",
        stage==ProfileStage::Layout?"layout":"map",
        static_cast<unsigned long>(window.count),
        window.totalUs/(1000.0*window.count),window.maxUs/1000.0);
    window={};
}
#endif
constexpr uint32_t buttonBg=0x204159, rule=0x29475c;
constexpr int rows = 14;
constexpr uint32_t bg = 0x091622, panel = 0x112739, ink = 0xf2f6fc;
constexpr uint32_t muted = 0x9ab6c9, green = 0x49e3bb, amber = 0xffbf61;
constexpr uint32_t infoBlue=0x65d4ff;
constexpr uint32_t recentReportInk=0xfff4cb;
constexpr uint32_t recentReportDuration=5*60*1000;
uint32_t reportDrawnAt=0, reportTintRemaining=0;
constexpr uint32_t warningRed=0xff6262, advisoryGold=0xffc233, clearGreen=0x82c7a5;
// M5GFX treats signed integer literals as RGB565. Use uint32_t for RGB888 colors.
constexpr uint32_t mapSea=0x12364a, mapLand=0x294047;
constexpr uint32_t mapMunicipal=0x688899, mapPrefecture=0x89c4d8;
constexpr uint32_t mapCoastline=0x56c6df;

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

constexpr uint32_t seismicBlue=0x477dff, seismicYellow=0xffd34d, seismicOrange=0xff8a3d;

uint32_t strongerColor(uint32_t a,uint32_t b) {
    for (auto color:{warningRed,seismicOrange,advisoryGold,seismicYellow,infoBlue,seismicBlue,clearGreen,muted})
        if (a==color || b==color) return color;
    return 0;
}

uint32_t floodColor(unsigned level) {
    if (level==1) return clearGreen;
    if (level==2) return advisoryGold;
    if (level==3 || level==4) return warningRed;
    return infoBlue;
}

uint32_t seismicMapColor(unsigned code) {
    if (code==1) return seismicBlue; // DCR groups intensities below 4 together.
    if (code==2) return seismicYellow; // 4
    if (code==3 || code==4) return seismicOrange; // 5 weak / strong
    if (code>=5 && code<=7) return warningRed; // 6 weak or higher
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
    if (r.dcx) {
        if (r.dcxCleared) return clearGreen;
        const unsigned severity=getBits(f,47,2);
        const unsigned instruction=getBits(f,70,10);
        if ((r.dcxProvider==2 || r.dcxProvider==3) &&
            (instruction==1 || instruction==127 || (instruction>=128 && instruction<=134))) return warningRed;
        if (severity>=2) return warningRed;
        if (severity==1) return advisoryGold;
        return infoBlue;
    }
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
            if (!river) continue;
            const char *name=QzssDcrCodeTables::lookup(QzssDcrCodeTables::Id::FloodForecastRegion,river,nullptr,0);
            const uint64_t riverPrefectures=name?MapOverlayBuilder::prefecturesForName(name):0;
            if (prefecture && !(riverPrefectures&(uint64_t{1}<<(prefecture-1)))) continue;
            color=strongerColor(color,floodColor(getBits(f,53+44*i,4)));
        }
        if (color) return color;
        break;
    }
    }
    return infoBlue;
}
uint32_t reportHeadingColor(const Report &report) {
    const auto color=reportColor(report);
    if (report.dcx || report.hazard!=3 || color!=infoBlue) return color;
    const auto &intensities=report.map.seismicIntensityByPrefecture;
    const auto highest=*std::max_element(std::begin(intensities),std::end(intensities));
    if (highest>=5) return warningRed;
    if (highest>=3) return advisoryGold;
    return infoBlue;
}

constexpr uint32_t allDcrHazards=(1u<<1)|(1u<<2)|(1u<<3)|(1u<<4)|(1u<<5)|(1u<<6)|
                                 (1u<<8)|(1u<<9)|(1u<<10)|(1u<<11)|(1u<<12)|(1u<<14);
constexpr uint32_t allHazards=allDcrHazards|ReportList::dcxAllMask;
struct FilterOption { uint8_t bit; const char *label; };
constexpr FilterOption filterOptions[] = {
    {1,"緊急地震速報"}, {2,"地震情報（震源）"}, {3,"地震情報（震度）"},
    {4,"南海トラフ地震臨時情報"}, {5,"津波情報"}, {6,"北西太平洋津波情報"},
    {8,"火山情報"}, {9,"降灰予報"}, {10,"気象情報"},
    {11,"洪水情報"}, {12,"台風情報"}, {14,"海洋情報"},
    {ReportList::dcxLAlertBit,"Lアラート"},
    {ReportList::dcxJAlertFireBit,"Jアラート（消防庁）"},
    {ReportList::dcxJAlertAgencyBit,"Jアラート（関係省庁）"},
    {ReportList::dcxMunicipalBit,"自治体"},
    {ReportList::dcxOtherBit,"その他"}
};
Preferences preferences;
uint32_t displayMask=allHazards;
constexpr uint8_t soundVolumes[]={0,64,120,190};
constexpr const char *alarmLabels[]={"音量 オフ","音量 小","音量 中","音量 大"};
constexpr const char *updateVolumeLabels[]={"音量 小","音量 中","音量 大"};
unsigned updateLevel=1;
unsigned alarmLevel=2;
enum class UpdateSound : uint8_t { Off, Local, Visible };
UpdateSound updateSound=UpdateSound::Visible;
constexpr const char *updateLabels[]={"更新音  オフ","更新音  現在地のみ","更新音  表示対象すべて"};
unsigned manualBrightness=80,activeBrightness=0;
enum class Dimming : uint8_t { Manual, Clock };
Dimming dimming=Dimming::Manual;
enum class PowerSaveMode : uint8_t { Off, Dim, Blank };
enum class IdleDisplay : uint8_t { Active, Dimmed, Blank };
PowerSaveMode powerSave=PowerSaveMode::Dim;
IdleDisplay idleDisplay=IdleDisplay::Active;
constexpr const char *powerSaveLabels[]={"省電力 オフ","省電力 減光","省電力 消灯"};
constexpr uint32_t dimAfterMs=30000, blankAfterMs=120000;
uint32_t lastScreenActivity=0;
bool batteryDischarging=false,restoreBacklightAfterDraw=false;

bool screenBlank() { return idleDisplay==IdleDisplay::Blank; }
bool aquariumModeActive() { return aquariumOnly && !batteryDischarging; }

void applyBrightness() {
    unsigned percent=manualBrightness;
    if (dimming==Dimming::Clock && synced) {
        const time_t now=time(nullptr);
        tm local{};
        localtime_r(&now,&local);
        const int hour=local.tm_hour;
        percent=hour<7 || hour>=22?20:hour<18?80:40;
    }
    if (restoreBacklightAfterDraw) return;
    if (screenBlank()) percent=0;
    else if (idleDisplay==IdleDisplay::Dimmed) percent=std::min(percent,20u);
    if (activeBrightness==percent) return;
    activeBrightness=percent;
    M5.Display.setBrightness((percent*255+50)/100);
    if (settingsMode) markDirty(renderBody);
}

void wakeDisplay(uint32_t now) {
    lastScreenActivity=now;
    if (idleDisplay==IdleDisplay::Active) return;
    const bool wasBlank=screenBlank();
    idleDisplay=IdleDisplay::Active;
    if (wasBlank) {
        restoreBacklightAfterDraw=true;
        lastTurn=now;
        markDirty();
    } else {
        applyBrightness();
    }
}

void serviceDisplayPower(uint32_t now) {
    static uint32_t lastBatteryPoll=0;
    if (now-lastBatteryPoll>=1000) {
        lastBatteryPoll=now;
        const auto state=M5.Power.getChargeState();
        const bool discharging=state==decltype(state)::discharging;
        if (discharging!=batteryDischarging) {
            batteryDischarging=discharging;
            wakeDisplay(now);
        }
    }
    if (!batteryDischarging || powerSave==PowerSaveMode::Off || settingsMode || demo) {
        if (idleDisplay!=IdleDisplay::Active) wakeDisplay(now);
        return;
    }
    const auto idle=now-lastScreenActivity;
    const IdleDisplay target=powerSave==PowerSaveMode::Blank && idle>=blankAfterMs?IdleDisplay::Blank:
                             idle>=dimAfterMs?IdleDisplay::Dimmed:IdleDisplay::Active;
    if (idleDisplay!=target) {
        idleDisplay=target;
        applyBrightness();
    }
}

void setDimming(Dimming mode) {
    dimming=mode;
    preferences.putUChar("dimming",static_cast<uint8_t>(mode));
    applyBrightness();
}
struct SoundStep {
    uint16_t frequency, duration, gap;
    uint8_t gain;
};
constexpr uint8_t chimeWave[]={
    128,162,191,212,224,226,220,210,199,188,178,171,165,158,149,139,
    128,117,107,98,91,85,78,68,57,46,36,30,32,44,65,94
};
constexpr uint8_t alarmWave[]={
    128,167,199,218,222,213,198,184,175,174,180,190,196,194,181,158,
    128,98,75,62,60,66,76,82,81,72,58,43,34,38,57,89
};
constexpr SoundStep receiveChime[]={{1320,90,45,255}};
constexpr SoundStep alarmChime[]={
    {830,135,28,225},{1350,180,140,255},
    {830,135,28,225},{1350,180,140,255},
    {830,135,28,225},{1350,240,0,255}
};
enum class PlayingSound { None, Update, Alarm };
PlayingSound playingSound=PlayingSound::None;
size_t soundStep=0;
uint32_t lastSoundStep=0,soundStepDelay=0;
uint16_t updateSoundsPending=0;
bool tapSoundPending=false;

uint32_t lastFix=0;
constexpr uint32_t fixTimeout=10000;

template<class Visit>
void visitArea(const JmaAreas::Area &area,Visit visit);

// Even-odd crossings preserve holes in multipart polygons.
bool crossesRayAt(double lat1,double lon1,double lat2,double lon2,double latitude,double longitude) {
    return (lat1>latitude)!=(lat2>latitude) &&
        longitude<lon1+(latitude-lat1)*(lon2-lon1)/(lat2-lat1);
}

bool crossesRay(double lat1,double lon1,double lat2,double lon2) {
    return crossesRayAt(lat1,lon1,lat2,lon2,gpsLatitude,gpsLongitude);
}

bool localTarget(const Report &r,unsigned code=0) {
    // Tsunami GIS paths are coastlines, not closed warning polygons.
    const double kmPerLon=111.32*std::cos(gpsLatitude*0.0174532925199433);
    for (auto area:r.map.details) {
        if (code && area->key%10000000u!=code) continue;
        bool match=false;
        double prevLat=0,prevLon=0;
        visitArea(*area,[&](double lat,double lon,bool first) {
            if (!r.dcx && r.hazard==5) {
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
    if (r.dcx) for (const auto &ellipse:r.map.ellipses) {
        const double east=(gpsLongitude-ellipse.longitude)*kmPerLon;
        const double north=(gpsLatitude-ellipse.latitude)*111.2;
        const double angle=ellipse.angle*0.0174532925199433;
        const double major=east*std::cos(angle)+north*std::sin(angle);
        const double minor=-east*std::sin(angle)+north*std::cos(angle);
        if (ellipse.majorKm>0 && ellipse.minorKm>0 &&
            major*major/(ellipse.majorKm*ellipse.majorKm)+minor*minor/(ellipse.minorKm*ellipse.minorKm)<=1.0) return true;
    }
    if (r.dcx && r.map.prefectures) {
        for (const auto &ring:JapanMapData::rings) {
            if (ring.count<3 || !(r.map.prefectures&(uint64_t{1}<<(ring.prefecture-1)))) continue;
            bool inside=false;
            const auto &last=JapanMapData::points[ring.start+ring.count-1];
            double previousLat=last.lat,previousLon=last.lon;
            for (unsigned i=0;i<ring.count;++i) {
                const auto &point=JapanMapData::points[ring.start+i];
                if (crossesRay(previousLat,previousLon,point.lat,point.lon)) inside=!inside;
                previousLat=point.lat;
                previousLon=point.lon;
            }
            if (inside) return true;
        }
    }
    return false;
}

bool urgent(const Report &r) {
    using QzssDcr::getBits;
    const auto *f=r.frame;
    if (r.dcx) {
        const unsigned instruction=getBits(f,70,10);
        const bool jAlert=r.dcxProvider==2 || r.dcxProvider==3;
        const bool urgentDcx=getBits(f,47,2)>=2 ||
            (jAlert && (instruction==1 || instruction==127 || (instruction>=128 && instruction<=134)));
        return !r.dcxCleared && urgentDcx && localTarget(r);
    }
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
    case 11: return false; // River centerlines do not define the affected flood area.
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
    if (M5.Speaker.isPlaying(0)) M5.Speaker.stop(0);
    playingSound=PlayingSound::Alarm;
    soundStep=0;
    soundStepDelay=0;
}

void playUpdateSound() {
    if (updateSound!=UpdateSound::Off && updateSoundsPending<255) ++updateSoundsPending;
}

void soundNewReport(const Report &r) {
    if (!ReportList::enabled(displayMask,r)) return;
    const uint32_t now=millis();
    const bool fixed=gpsFix && now-lastFix<fixTimeout;
    const bool urgentHere=fixed && urgent(r);
    if (urgentHere) wakeDisplay(now);
    if (r.dcx) {
        if (alarmLevel && urgentHere) startAlarm();
        else if (updateSound!=UpdateSound::Off &&
                 (updateSound!=UpdateSound::Local || (fixed && localTarget(r)))) playUpdateSound();
        return;
    }
    // An urgent split message must still sound after a non-urgent part.
    constexpr uint32_t splitSoundWindow=5000;
    static uint32_t alarmIssue[16]{},alarmLastAt[16]{};
    const auto issue=QzssDcr::getBits(r.frame,21,20);
    if (alarmLevel && urgentHere) {
        if (!issue || alarmIssue[r.hazard]!=issue || now-alarmLastAt[r.hazard]>=splitSoundWindow) startAlarm();
        alarmIssue[r.hazard]=issue;
        alarmLastAt[r.hazard]=now;
        return;
    }
    if (updateSound==UpdateSound::Off) return;
    if (updateSound==UpdateSound::Local && (!fixed || !localTarget(r))) return;
    playUpdateSound();
}

void serviceSounds(uint32_t now) {
    const bool tap=tapSoundPending;
    tapSoundPending=false;
    if (updateSound==UpdateSound::Off) updateSoundsPending=0;
    if (now-lastSoundStep<soundStepDelay || M5.Speaker.isPlaying(0)) return;

    const bool alarm=playingSound==PlayingSound::Alarm;
    if (soundStep>=(alarm?std::size(alarmChime):std::size(receiveChime)))
        playingSound=PlayingSound::None;
    if (playingSound==PlayingSound::None && updateSoundsPending) {
        --updateSoundsPending;
        playingSound=PlayingSound::Update;
        soundStep=0;
    }
    if (playingSound==PlayingSound::None) {
        if (tap) {
            M5.Speaker.setVolume(soundVolumes[updateLevel]);
            M5.Speaker.tone(1480,24,0,true);
        }
        return;
    }

    const bool alarmStep=playingSound==PlayingSound::Alarm;
    const auto &step=alarmStep?alarmChime[soundStep]:receiveChime[soundStep];
    const auto volume=soundVolumes[alarmStep?alarmLevel:updateLevel];
    M5.Speaker.setVolume(volume*step.gain/255);
    const auto &wave=alarmStep?alarmWave:chimeWave;
    if (!M5.Speaker.tone(step.frequency,step.duration,0,true,wave,std::size(wave))) {
#if defined(QZSS_ENABLE_VERBOSE_SERIAL_LOGS)
        Serial.println("Speaker playback failed");
#endif
        playingSound=PlayingSound::None;
        soundStep=0;
        soundStepDelay=0;
        return;
    }
    lastSoundStep=now;
    soundStepDelay=step.duration+step.gap;
    ++soundStep;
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

bool validNmeaSentence(const char *line, size_t length) {
    if (length<7 || line[0]!='$' || line[length-3]!='*') return false;
    auto hex=[](char c) -> int {
        if (c>='0' && c<='9') return c-'0';
        if (c>='A' && c<='F') return c-'A'+10;
        if (c>='a' && c<='f') return c-'a'+10;
        return -1;
    };
    const int high=hex(line[length-2]),low=hex(line[length-1]);
    if (high<0 || low<0) return false;
    uint8_t sum=0;
    for (size_t i=1;i<length-3;i++) sum^=static_cast<uint8_t>(line[i]);
    return sum==static_cast<uint8_t>((high<<4)|low);
}

constexpr uint32_t gpsProbeRates[]={38400,115200,9600,4800,57600};

bool probeGrove() { return gnssPortMode!=GnssPortMode::UsbOnly; }
bool probeUsb() { return gnssPortMode!=GnssPortMode::GroveOnly && usbHostStarted; }

void beginGpsProbe() {
    gnssDecodeWorker.resetInput();
    gps.end();
    gpsProbeActive=true;
    gpsReady=false;
    gnssModule=GnssModule::Generic;
    fallbackDcrParser.reset();
    gnssPort=probeGrove()?GnssPort::Grove:GnssPort::Usb;
    gpsProbeRate=0;
    gpsProbeLength=0;
    usbProbeLength=0;
    gpsProbeStarted=millis();
    if (probeGrove()) gps.begin(gpsProbeRates[gpsProbeRate],SERIAL_8N1,54,53);
    if (probeUsb()) usbGps.begin(gpsProbeRates[gpsProbeRate]);
}

bool consumeProbeNmea(Stream &stream, char *line, size_t &length) {
    while (stream.available()) {
        const int value=stream.read();
        if (value<0) break;
        const char c=static_cast<char>(value);
        if (c=='$') {
            length=0;
            line[length++]='$';
        } else if (c=='\r' || c=='\n') {
            if (length && validNmeaSentence(line,length)) {
                length=0;
                return true;
            }
            length=0;
        } else if (length && length<127) {
            line[length++]=c;
        } else if (length) {
            length=0;
        }
    }
    return false;
}

bool waitForTextIdentity(const char *command, const char *identity, uint32_t timeout,const char *secondary=nullptr) {
    gnssStream().print(command);
    char line[160];
    size_t length=0;
    const uint32_t started=millis();
    while (millis()-started<timeout) {
        Stream &stream=gnssStream();
        while (stream.available()) {
            const int value=stream.read();
            if (value<0) break;
            const char c=static_cast<char>(value);
            if (c=='$') {
                length=0;
                line[length++]=c;
            } else if (c=='\r' || c=='\n') {
                line[length]=0;
                if (strstr(line,identity) || (secondary && strstr(line,secondary))) return true;
                length=0;
            } else if (length && length<sizeof(line)-1) {
                line[length++]=c;
            } else if (length) {
                length=0;
            }
        }
        delay(1);
    }
    return false;
}

bool waitForAt6668Identity(const char *command, uint32_t timeout) {
    return waitForTextIdentity(command,"IC=AT6668",timeout,"URANUS6,V6.3.8.0");
}

bool detectAt6668() {
    // PCAS06 queries are read-only. Do not send CAS configuration to generic
    // NMEA receivers unless their chip identity or known firmware is returned.
    if (waitForAt6668Identity("$PCAS06,6*1D\r\n",800)) return true;
    return waitForAt6668Identity("$PCAS06,0*1B\r\n",800);
}

bool waitForUbxMessage(uint8_t wantedClass,uint8_t wantedId,uint8_t *payload,uint16_t &payloadLength,
                       size_t payloadCapacity,uint32_t timeout) {
    enum class State : uint8_t { Sync1,Sync2,Class,Id,LengthLow,LengthHigh,Payload,ChecksumA,ChecksumB };
    State state=State::Sync1;
    uint8_t messageClass=0,messageId=0,sumA=0,sumB=0,receivedA=0;
    uint16_t length=0,position=0;
    uint8_t data[512];
    bool tooLarge=false;
    const uint32_t started=millis();
    while (millis()-started<timeout) {
        Stream &stream=gnssStream();
        while (stream.available()) {
            const int next=stream.read();
            if (next<0) break;
            const uint8_t value=static_cast<uint8_t>(next);
            switch (state) {
            case State::Sync1:
                if (value==0xb5) state=State::Sync2;
                break;
            case State::Sync2:
                if (value==0x62) state=State::Class;
                else state=value==0xb5?State::Sync2:State::Sync1;
                break;
            case State::Class:
                messageClass=value; sumA=value; sumB=sumA; state=State::Id; break;
            case State::Id:
                messageId=value; sumA=static_cast<uint8_t>(sumA+value); sumB=static_cast<uint8_t>(sumB+sumA);
                state=State::LengthLow; break;
            case State::LengthLow:
                length=value; sumA=static_cast<uint8_t>(sumA+value); sumB=static_cast<uint8_t>(sumB+sumA);
                state=State::LengthHigh; break;
            case State::LengthHigh:
                length|=static_cast<uint16_t>(value)<<8; sumA=static_cast<uint8_t>(sumA+value);
                sumB=static_cast<uint8_t>(sumB+sumA); position=0; tooLarge=length>sizeof(data);
                state=length?State::Payload:State::ChecksumA; break;
            case State::Payload:
                sumA=static_cast<uint8_t>(sumA+value); sumB=static_cast<uint8_t>(sumB+sumA);
                if (!tooLarge) data[position]=value;
                if (++position==length) state=State::ChecksumA;
                break;
            case State::ChecksumA:
                receivedA=value; state=State::ChecksumB; break;
            case State::ChecksumB: {
                const bool valid=!tooLarge && value==sumB && receivedA==sumA;
                const bool match=valid && messageClass==wantedClass && messageId==wantedId && length<=payloadCapacity;
                if (match) {
                    if (length) memcpy(payload,data,length);
                    payloadLength=length;
                    return true;
                }
                state=State::Sync1;
                length=position=0;
                sumA=sumB=receivedA=0;
                tooLarge=false;
                break;
            }
            }
        }
        delay(1);
    }
    return false;
}

size_t makeUbxPacket(uint8_t messageClass,uint8_t messageId,const uint8_t *payload,uint16_t length,uint8_t *packet) {
    if (length>240) return 0;
    packet[0]=0xb5; packet[1]=0x62; packet[2]=messageClass; packet[3]=messageId;
    packet[4]=static_cast<uint8_t>(length); packet[5]=static_cast<uint8_t>(length>>8);
    if (length) memcpy(packet+6,payload,length);
    uint8_t sumA=0,sumB=0;
    for (size_t i=2;i<6+length;++i) { sumA=static_cast<uint8_t>(sumA+packet[i]); sumB=static_cast<uint8_t>(sumB+sumA); }
    packet[6+length]=sumA; packet[7+length]=sumB;
    return static_cast<size_t>(length)+8;
}

bool detectUbloxM10() {
    uint8_t request[8];
    const size_t size=makeUbxPacket(0x0a,0x04,nullptr,0,request);
    gnssStream().write(request,size);
    uint8_t payload[512]; uint16_t length=0;
    if (!waitForUbxMessage(0x0a,0x04,payload,length,sizeof(payload),1200) || length<40) return false;
    return memcmp(payload+30,"000A0000",8)==0;
}

bool configureAg3335() {
    return waitForTextIdentity("$PAIR420,1*21\r\n","$PAIR001,420,0*",700);
}

bool configureUbloxM10() {
    static const uint8_t setting[]={0x00,0x03,0x00,0x00,0x01,0x00,0xd0,0x20,0x00,0x14,0x00,0x31,
                                    0x10,0x01,0x32,0x02,0x91,0x20,0x01,0x16,0x00,0x91,0x20,0x01};
    uint8_t packet[sizeof(setting)+8];
    const size_t size=makeUbxPacket(0x06,0x8a,setting,sizeof(setting),packet);
    gnssStream().write(packet,size);
    uint8_t payload[8]; uint16_t length=0;
    return waitForUbxMessage(0x05,0x01,payload,length,sizeof(payload),1000) && length==2 &&
           payload[0]==0x06 && payload[1]==0x8a;
}

void configure() {
    Stream &stream=gnssStream();
    stream.print("$PCAS04,FF*29\r\n");
    delay(100);
    // CAS CFG-MSG 06/01, QZQSM 4E/19 every navigation cycle.
    const uint8_t packet[] = {0xba,0xce,4,0,6,1,0x4e,0x19,1,0,0x52,0x19,7,1};
    stream.write(packet, sizeof packet);
    lastConfig = millis();
}

void finishGpsProbe() {
    gpsProbeActive=false;
    gpsReady=true;
    // The probe consumed a checksum-verified NMEA sentence. Start the
    // silence timer here even if no bytes arrive after configuration.
    seen=true;
    lastByte=millis();
    if (gnssPort==GnssPort::Usb) usbRecovery=UsbRecovery::Watching;
    if (detectAt6668()) {
        gnssModule=GnssModule::At6668;
        configure();
    } else if (waitForTextIdentity("$PAIR021*39\r\n","$PAIR021,AG3335",800)) {
        gnssModule=GnssModule::Ag3335;
        configureAg3335();
        lastConfig=millis();
    } else if (detectUbloxM10()) {
        gnssModule=GnssModule::UbloxM10;
        configureUbloxM10();
        lastConfig=millis();
    } else {
        gnssModule=GnssModule::Generic;
        lastConfig=millis();
    }
    markDirty(renderStatus);
}

void serviceGpsProbe() {
    if (probeGrove() && consumeProbeNmea(gps,gpsProbeLine,gpsProbeLength)) {
        gnssPort=GnssPort::Grove;
        finishGpsProbe();
        return;
    }
    if (probeUsb() && usbVbusEnabled && usbGps.connected() &&
        consumeProbeNmea(usbGps,usbProbeLine,usbProbeLength)) {
        gnssPort=GnssPort::Usb;
        finishGpsProbe();
        return;
    }
    if (millis()-gpsProbeStarted<1400) return;
    gpsProbeRate=(gpsProbeRate+1)%std::size(gpsProbeRates);
    if (probeGrove()) {
        gps.end();
        gps.begin(gpsProbeRates[gpsProbeRate],SERIAL_8N1,54,53);
    }
    if (probeUsb()) usbGps.begin(gpsProbeRates[gpsProbeRate]);
    gpsProbeLength=0;
    usbProbeLength=0;
    gpsProbeStarted=millis();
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
}

const lgfx::IFont *primaryLabelFont(int size) {
    if (size==32) return &fonts::lgfxJapanGothic_32;
    if (size==20) return &fonts::lgfxJapanGothicP_20;
    return &fonts::lgfxJapanGothic_24;
}

bool hasUnsupportedGlyph(const char *s,const lgfx::IFont &font) {
    if (!s) return false;
    lgfx::FontMetrics metrics{};
    font.getDefaultMetric(&metrics);
    const auto *cursor=reinterpret_cast<const uint8_t *>(s);
    while (*cursor) {
        uint32_t codepoint=*cursor++;
        if (codepoint>=0xC0 && codepoint<0xE0 && cursor[0]) {
            codepoint=((codepoint&0x1F)<<6)|(*cursor++&0x3F);
        } else if (codepoint>=0xE0 && codepoint<0xF0 && cursor[0] && cursor[1]) {
            codepoint=((codepoint&0x0F)<<12)|((*cursor&0x3F)<<6)|(cursor[1]&0x3F);
            cursor+=2;
        } else if (codepoint>=0xF0 && codepoint<0xF8 && cursor[0] && cursor[1] && cursor[2]) {
            codepoint=((codepoint&0x07)<<18)|((*cursor&0x3F)<<12)|((cursor[1]&0x3F)<<6)|(cursor[2]&0x3F);
            cursor+=3;
        }
        if (codepoint>=0x20 && codepoint<=0xFFFF &&
            !font.updateFontMetric(&metrics,static_cast<uint16_t>(codepoint))) return true;
    }
    return false;
}

void setLabelFont(const char *s,int size) {
    const auto *primary=primaryLabelFont(size);
    // The bundled IPA fonts use a compact character map. If any character is
    // missing, use M5GFX's wider Japanese font for the complete label.
    if (hasUnsupportedGlyph(s,*primary)) {
        lcd().setFont(&fonts::efontJA_24);
        lcd().setTextSize(size/24.0f);
    } else {
        lcd().setTextSize(1.0f);
        lcd().setFont(primary);
    }
}

void label(int x, int y, const char *s, uint32_t color=ink, int size=24) {
    setLabelFont(s,size);
    lcd().setTextColor(color);
    lcd().drawString(s,x,y);
    if (color==bg) lcd().drawString(s,x+1,y);
    lcd().setTextSize(1.0f);
}

void centered(int x,int y,int w,const char *text,uint32_t color,int size=24) {
    setLabelFont(text,size);
    const int textWidth=lcd().textWidth(text);
    lcd().setTextSize(1.0f);
    label(x+(w-textWidth)/2,y,text,color,size);
}

bool isNankaiGroup(unsigned index);
unsigned pageRows() { return isNankaiGroup(selected)?13:largeText?12:rows; }
int reportTextSize(bool fullWidth,bool instruction=false) {
    return largeText || fullWidth || instruction?32:24;
}

std::vector<EewRegionRow> headerLines(const std::string &title,int width,int size=24) {
    lcd().setFont(size==32?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
    return layoutRegionNames(std::vector<std::string>{title},[](const std::string &value) {
        return lcd().textWidth(value.c_str());
    },width,width,1);
}

RegionalDisplay::Category currentCategory() {
    const auto first=page*pageRows();
    return first<lines.size()?lines[first].category:RegionalDisplay::Category{};
}

void finishPage(std::vector<TextLine> &lines,unsigned rowsPerPage) {
    while (lines.size()%rowsPerPage) lines.push_back({"",false});
}

constexpr int marineColumnWidth=228;

using RegionalGroupKey=std::pair<unsigned,unsigned>;

RegionalGroupKey regionalGroupKey(RegionalDisplay::Category category,
                          const std::vector<RegionalDisplay::Warning> &items) {
    const bool marineClear=category.hazard==14 && category.code==0;
    const bool allWeatherClear=category.hazard==10 && category.code==7 &&
        (category.cleared || category.cancelled);
    if (marineClear || allWeatherClear) {
        // An untyped release joins the first active warning from the same issue.
        const auto active=std::find_if(items.begin(),items.end(),[&](const auto &item) {
            const auto c=item.category;
            return c.hazard==category.hazard && c.issueSlot==category.issueSlot &&
                !c.cleared && !c.cancelled &&
                (marineClear || (c.code>=1 && c.code<=7));
        });
        if (active!=items.end()) category=active->category;
    }
    if (category.hazard==10 && category.code==21) category.code=2;
    return {category.hazard*64+category.code,category.issueSlot};
}

// RegionalDisplay::order keeps repeated reports for each region together.
unsigned regionCount(RegionalDisplay::Category category) {
    std::vector<unsigned> regions;
    const auto group=regionalGroupKey(category,warnings);
    for (const auto &w:warnings)
        if (regionalGroupKey(w.category,warnings)==group &&
            std::find(regions.begin(),regions.end(),w.region)==regions.end())
            regions.push_back(w.region);
    return regions.size();
}

void appendRegionalLines(ReportLayout &layout,unsigned rowsPerPage,bool subdued,unsigned hazard) {
    auto &lines=layout.lines;
    auto &warnings=layout.warnings;
    using Table=QzssDcrCodeTables::Id;
    RegionalDisplay::order(warnings);
    const bool weather=hazard==10;
    lcd().setFont(largeText?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
    std::vector<RegionalGroupKey> groups;
    for (const auto &w:warnings) {
        if (w.category.hazard!=hazard) continue;
        const auto group=regionalGroupKey(w.category,warnings);
        if (std::find(groups.begin(),groups.end(),group)==groups.end()) groups.push_back(group);
    }
    for (const auto &group:groups) {
        if (lines.size()%rowsPerPage) finishPage(lines,rowsPerPage);
        RegionalDisplay::Category prev{};
        bool canPair=false;
        for (const auto &w:warnings) {
            if (w.category.hazard!=hazard || regionalGroupKey(w.category,warnings)!=group) continue;
            const uint32_t color=subdued?muted:categoryColor(w.category);
            std::string text=RegionalDisplay::name(weather?Table::WeatherForecastRegion:Table::MarineForecastRegion,w.region);
            if (w.status==1) text+="（訂正）";
            if (w.status==2) text+="（取消）";
            if (prev!=w.category) canPair=false;
            const bool compact=lcd().textWidth(text.c_str())<=marineColumnWidth;
            if (compact && canPair && prev==w.category) {
                lines.back().right=std::move(text);
                lines.back().receivedAt[1]=w.receivedAt;
                canPair=false;
                continue;
            }
            canPair=compact;
            auto addHeading=[&]() {
                auto heading=RegionalDisplay::name(weather?Table::WeatherRelatedDisasterSubCategory:Table::MarineWarningCode,w.category.code);
                if (w.category.cancelled) heading+="（取消）";
                else if (weather && w.category.cleared) heading+="（解除）";
                if (prev==w.category) heading+="（続き）";
                lines.push_back({heading,true,color,w.header,w.category});
                prev=w.category;
            };
            if (prev!=w.category && lines.size()%rowsPerPage && rowsPerPage-lines.size()%rowsPerPage<2)
                finishPage(lines,rowsPerPage);
            if (prev!=w.category || lines.size()%rowsPerPage==0) addHeading();
            constexpr int width=482;
            const std::vector<std::string> name={text};
            const auto fragments=layoutRegionNames(name,[](const std::string &value) {
                return lcd().textWidth(value.c_str());
            },width,width,1);
            for (unsigned i=0;i<fragments.size();++i) {
                if (lines.size()%rowsPerPage==0) addHeading();
                lines.push_back({fragments[i].cells[0],false,color});
                lines.back().receivedAt[0]=w.receivedAt;
                lines.back().continuation=i!=0;
                lines.back().region=true;
            }
        }
        if (lines.size()%rowsPerPage) finishPage(lines,rowsPerPage);
    }
    lcd().setFont(largeText?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
}

bool isNankaiGroup(unsigned index) {
    if (!view().count || index>=view().groupCount()) return false;
    const unsigned members=view().groupSize(index);
    for (unsigned i=0;i<members;++i) {
        const auto &report=view().groupMember(index,i);
        if (report.dcx || report.hazard!=4) return false;
    }
    return members>0;
}

unsigned layoutReport(const std::vector<const Report *> &members,ReportLayout &layout) {
#if defined(QZSS_ENABLE_DASHBOARD_PROFILE)
    const uint32_t profileStarted=micros();
#endif
    auto &lines=layout.lines;
    auto &sections=layout.sections;
    auto &warnings=layout.warnings;
    auto &issue=layout.issue;
    lines.clear();
    sections.clear();
    warnings.clear();
    issue.clear();
    if (members.empty()) {
#if defined(QZSS_ENABLE_DASHBOARD_PROFILE)
        recordProfile(ProfileStage::Layout,micros()-profileStarted);
#endif
        return 0;
    }
    const bool fullWidth=std::all_of(members.begin(),members.end(),[](const auto *r) {
        return !r->dcx && r->hazard==4;
    });
    const unsigned rowsPerPage=fullWidth?13:largeText?12:rows;
    lcd().setFont(largeText||fullWidth?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
    const int maxLineWidth=fullWidth?1202:488;
    for (const auto *item:members) {
        const auto &r=*item;
        if (!r.dcx && (r.hazard==14 || r.hazard==10)) RegionalDisplay::collect(warnings,r);
    }
    uint16_t shown=0;
    for (unsigned member=0;member<members.size();++member) {
        const auto &report=*members[member];
        std::string_view body=report.text;
        auto wasInPreviousBody=[&](std::string_view text) {
            std::string_view previous=report.previousBody;
            while (!previous.empty()) {
                const auto end=previous.find('\n');
                if (previous.substr(0,end)==text) return true;
                if (end==previous.npos) break;
                previous.remove_prefix(end+1);
            }
            return false;
        };
        auto setRegionTimes=[&](const EewRegionRow &row,const auto &names,auto unchanged) {
            for (size_t i=0;i<row.cells.size();++i) {
                if (!row.cells[i].empty() && !unchanged(names[row.source[i]]))
                    lines.back().receivedAt[i]=report.started;
            }
        };
        if (!report.dcx && (report.hazard==14 || report.hazard==10) &&
            std::any_of(warnings.begin(),warnings.end(),[&](const auto &w){return w.category.hazard==report.hazard;})) {
            if (!member) issue=body.substr(0,body.find('\n'));
            if (!(shown & (1u<<report.hazard))) {
                appendRegionalLines(layout,rowsPerPage,useTrainingColors(report),report.hazard);
                finishPage(lines,rowsPerPage);
            }
            shown|=1u<<report.hazard;
            continue;
        }
        const auto split=body.find('\n');
        if (split!=body.npos) {
            if (!member) issue=body.substr(0,split);
            const std::string stamp(body.substr(0,split));
            body.remove_prefix(split+1);
            if (report.dcx && body.starts_with("DCX / ")) body.remove_prefix(6);
            const auto titleEnd=body.find('\n');
            const std::string sectionTitle(body.substr(0,titleEnd));
            sections.push_back({lines.size(),sectionTitle,stamp,reportHeadingColor(report)});
            if (!member && headerLines(sectionTitle,maxLineWidth-19,largeText?32:24).size()<=2) {
                if (titleEnd==body.npos) body={};
                else body.remove_prefix(titleEnd+1);
            } else if (member) {
                lines.push_back({stamp,true,reportColor(report)});
            }
        }
        bool title=member!=0 || (!sections.empty() && headerLines(sections.back().title,maxLineWidth-19,largeText?32:24).size()>2);
        bool instruction=false,region=false,atLineStart=true;
        bool wrappedLine=false;
        bool paragraphStart=false;
        bool unchangedLine=false;
        const auto headingColor=reportHeadingColor(report);
        std::string line;
        int lineWidthUsed=0;
        auto flush=[&]() {
            auto color=title?headingColor:0u;
            if (!report.dcx && report.hazard==11 && !useTrainingColors(report) && headingColor!=clearGreen) {
                if (line.find("氾濫危険情報")!=line.npos || line.find("氾濫発生情報")!=line.npos) color=warningRed;
                else if (line.find("氾濫警戒情報")!=line.npos) color=advisoryGold;
                else if (line.find("警報解除")!=line.npos) color=clearGreen;
            }
            if (!line.empty()) {
                if (!fullWidth && (instruction || region)) {
                    const bool startsSection=lines.empty() ||
                        (instruction?!lines.back().instruction:!lines.back().region);
                    if (startsSection && lines.size()%rowsPerPage==rowsPerPage-1)
                        finishPage(lines,rowsPerPage);
                    if (startsSection || lines.size()%rowsPerPage==0) {
                        lines.push_back({instruction?"行動指示":"対象地域",true,headingColor});
                        lines.back().sectionLabel=true;
                        lines.back().paragraphStart=paragraphStart;
                        paragraphStart=false;
                    }
                }
                lines.push_back({line,title,color});
                if (!unchangedLine) lines.back().receivedAt[0]=report.started;
                lines.back().instruction=instruction;
                lines.back().region=region;
                lines.back().continuation=wrappedLine;
                lines.back().paragraphStart=paragraphStart;
                paragraphStart=false;
            }
            line.clear();
            lineWidthUsed=0;
        };
        while (!body.empty()) {
            if (atLineStart) {
                instruction=region=false;
                const auto group=std::find_if(report.regionGroups.begin(),report.regionGroups.end(),
                    [&](const QzssDcr::RegionGroup &g) {
                        return !g.regions.empty() && body.starts_with(g.original) &&
                            (body.size()==g.original.size() || body[g.original.size()]=='\n');
                    });
                if (group!=report.regionGroups.end()) {
                    const unsigned columns=!report.dcx && report.hazard==3?3:2;
                    lcd().setFont(largeText?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
                    auto regionRows=layoutRegionNames(group->regions,[](const std::string &value) {
                        return lcd().textWidth(value.c_str());
                    },columns==3?150:marineColumnWidth,482,columns);
                    std::string heading=group->heading;
                    if (!heading.empty() && static_cast<unsigned char>(heading[0])>=0xf0) {
                        heading.erase(0,4);
                        if (!heading.empty() && heading[0]==' ') heading.erase(0,1);
                    }
                    uint32_t groupColor=headingColor;
                    if (!report.dcx && report.hazard==11 && !useTrainingColors(report)) {
                        if (heading.find("氾濫危険情報")!=heading.npos || heading.find("氾濫発生情報")!=heading.npos)
                            groupColor=warningRed;
                        else if (heading.find("氾濫警戒情報")!=heading.npos) groupColor=advisoryGold;
                        else if (heading.find("警報解除")!=heading.npos) groupColor=clearGreen;
                    }
                    auto addHeading=[&](bool continued) {
                        if (heading.empty()) return;
                        const std::vector<std::string> name={heading+(continued?"（続き）":"")};
                        const auto headingRows=layoutRegionNames(name,[](const std::string &value) {
                            return lcd().textWidth(value.c_str());
                        },488,488,1);
                        if (lines.size()%rowsPerPage && lines.size()%rowsPerPage+headingRows.size()+1>rowsPerPage)
                            finishPage(lines,rowsPerPage);
                        for (const auto &row:headingRows) {
                            lines.push_back({row.cells[0],true,groupColor});
                            lines.back().continuation=row.continuation;
                            lines.back().paragraphStart=paragraphStart;
                            paragraphStart=false;
                        }
                    };
                    addHeading(false);
                    for (const auto &region:regionRows) {
                        if (lines.size()%rowsPerPage==0) addHeading(true);
                        lines.push_back({region.cells[0],false});
                        lines.back().right=region.cells[1];
                        lines.back().third=region.cells[2];
                        lines.back().eewColumns=columns==3 && !region.fullWidth;
                        lines.back().region=true;
                        lines.back().continuation=region.continuation;
                        lines.back().paragraphStart=paragraphStart;
                        setRegionTimes(region,group->regions,[&](const auto &name) {
                            return std::any_of(report.previousRegionGroups.begin(),report.previousRegionGroups.end(),
                                [&](const auto &old) {
                                    return old.heading==group->heading &&
                                        std::find(old.regions.begin(),old.regions.end(),name)!=old.regions.end();
                                });
                        });
                        paragraphStart=false;
                    }
                    body.remove_prefix(group->original.size());
                    if (!body.empty()) body.remove_prefix(1);
                    title=false;
                    atLineStart=true;
                    continue;
                }
                if (report.dcx && !report.targets.empty() &&
                    std::find(report.targets.begin(),report.targets.end(),body.substr(0,body.find('\n'))) !=
                        report.targets.end()) {
                    lcd().setFont(largeText?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
                    const bool prefectureTargets=report.map.prefectures && report.map.details.empty();
                    const unsigned columns=prefectureTargets?3:2;
                    const int columnWidth=prefectureTargets?150:marineColumnWidth;
                    const auto regionRows=layoutRegionNames(report.targets,[](const std::string &value) {
                        return lcd().textWidth(value.c_str());
                    },columnWidth,482,columns);
                    auto addHeading=[&](bool continued) {
                        if (lines.size()%rowsPerPage==rowsPerPage-1) finishPage(lines,rowsPerPage);
                        lines.push_back({continued?"対象地域（続き）":"対象地域",true,headingColor});
                        lines.back().sectionLabel=true;
                    };
                    addHeading(false);
                    for (const auto &region:regionRows) {
                        if (lines.size()%rowsPerPage==0) addHeading(true);
                        lines.push_back({region.cells[0],false});
                        lines.back().right=region.cells[1];
                        lines.back().third=region.cells[2];
                        lines.back().eewColumns=columns==3 && !region.fullWidth;
                        lines.back().region=true;
                        lines.back().continuation=region.continuation;
                        lines.back().paragraphStart=paragraphStart;
                        setRegionTimes(region,report.targets,wasInPreviousBody);
                        paragraphStart=false;
                    }
                    size_t consumed=0;
                    auto remaining=body;
                    while (!remaining.empty()) {
                        const auto end=remaining.find('\n');
                        const auto name=remaining.substr(0,end);
                        if (std::find(report.targets.begin(),report.targets.end(),name)==report.targets.end()) break;
                        if (end==remaining.npos) {
                            consumed+=remaining.size();
                            break;
                        }
                        consumed+=end+1;
                        remaining.remove_prefix(end+1);
                    }
                    body.remove_prefix(consumed);
                    title=false;
                    atLineStart=true;
                    continue;
                }
                const auto raw=body.substr(0,body.find('\n'));
                if (raw.empty()) paragraphStart=true;
                if (!report.dcx && report.hazard==1 &&
                    std::find(report.targets.begin(),report.targets.end(),raw)!=report.targets.end()) {
                    lcd().setFont(largeText?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
                    const auto names=splitEewRegions(raw);
                    std::vector<std::string> previousNames;
                    for (const auto &target:report.previousTargets) {
                        auto parts=splitEewRegions(target);
                        previousNames.insert(previousNames.end(),parts.begin(),parts.end());
                    }
                    const auto regionRows=layoutRegionNames(names,[](const std::string &value) {
                        return lcd().textWidth(value.c_str());
                    },150,482,3);
                    for (const auto &region:regionRows) {
                        lines.push_back({region.cells[0],false});
                        lines.back().right=region.cells[1];
                        lines.back().third=region.cells[2];
                        lines.back().eewColumns=!region.fullWidth;
                        lines.back().region=true;
                        lines.back().continuation=region.continuation;
                        lines.back().paragraphStart=paragraphStart;
                        setRegionTimes(region,names,[&](const auto &name) {
                            return std::find(previousNames.begin(),previousNames.end(),name)!=previousNames.end();
                        });
                        paragraphStart=false;
                    }
                    body.remove_prefix(raw.size());
                    if (!body.empty()) body.remove_prefix(1);
                    title=false;
                    atLineStart=true;
                    continue;
                }
                unchangedLine=wasInPreviousBody(raw);
                instruction=std::find(report.instructions.begin(),report.instructions.end(),raw)!=report.instructions.end();
                region=!instruction && !raw.empty() &&
                    std::find(report.targets.begin(),report.targets.end(),raw)!=report.targets.end();
                lcd().setFont(reportTextSize(fullWidth,instruction)==32?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
                atLineStart=false;
            }
            size_t n=1;
            while (n<body.size() && (body[n]&0xc0)==0x80) ++n;
            auto glyph=body.substr(0,n);
            body.remove_prefix(n);
            if (glyph=="\n") { flush(); title=false; atLineStart=true; wrappedLine=false; continue; }
            if (n>3 || (line.empty() && glyph==" ")) continue;
            char glyphText[4]{};
            std::memcpy(glyphText,glyph.data(),n);
            const int glyphWidth=lcd().textWidth(glyphText);
            line.append(glyph);
            lineWidthUsed+=glyphWidth;
            const int lineWidth=region && !fullWidth?482:maxLineWidth;
            if (lineWidthUsed>lineWidth) {
                line.resize(line.size()-n);
                lineWidthUsed-=glyphWidth;
                flush();
                wrappedLine=true;
                line.append(glyph);
                lineWidthUsed=glyphWidth;
            }
        }
        flush();
    }
    if (lines.empty()) lines.push_back({"",false});
    const unsigned pageCount=unsigned((lines.size()+rowsPerPage-1)/rowsPerPage);
#if defined(QZSS_ENABLE_DASHBOARD_PROFILE)
    recordProfile(ProfileStage::Layout,micros()-profileStarted);
#endif
    return pageCount;
}

void selectReport(unsigned index) {
    lastTurn=millis();
    selected=index;
    page=0;
    mapFrameDirty=true;
    const auto &reports=view();
    auto membersOf=[&](unsigned group,std::vector<const Report *> &members) {
        members.clear();
        const auto count=reports.groupSize(group);
        for (unsigned i=0;i<count;++i)
            members.push_back(&reports.groupMember(group,i));
    };
    static std::vector<const Report *> members;
    membersOf(selected,members);
    const unsigned selectedPages=layoutReport(members,selectedLayout);
    if (pageCountSource!=&reports || pageCountsDirty) {
        if (pageCountSource!=&reports) pageCounts.clear();
        static std::vector<CachedPageCount> previous;
        previous.clear();
        previous.swap(pageCounts);
        pageCounts.clear();
        reportPageOffsets.assign(1,0);
        static ReportLayout scratch;
        const auto groupCount=reports.groupCount();
        for (unsigned i=0;i<groupCount;++i) {
            membersOf(i,members);
            uint64_t signature=members.size();
            for (const auto *r:members) {
                const auto combine=[&](uint64_t value) {
                    signature^=value+0x9e3779b97f4a7c15ULL+(signature<<6)+(signature>>2);
                };
                combine(r->id);
                // A live report can be shortened by expiry without changing its ID.
                combine(std::hash<std::string>{}(r->text));
            }
            const auto key=reports.groupKey(i);
            const auto found=std::find_if(previous.begin(),previous.end(),[&](const auto &item) {
                return item.key==key && item.signature==signature;
            });
            const unsigned pages=i==selected?selectedPages:
                found!=previous.end()?found->pages:layoutReport(members,scratch);
            pageCounts.push_back({key,signature,pages});
            reportPageOffsets.push_back(reportPageOffsets.back()+pages);
        }
        pageCountSource=&reports;
        pageCountsDirty=false;
    } else if (selected<pageCounts.size() && selectedPages!=pageCounts[selected].pages) {
        const auto oldPages=pageCounts[selected].pages;
        pageCounts[selected].pages=selectedPages;
        for (unsigned i=selected+1;i<reportPageOffsets.size();++i)
            reportPageOffsets[i]=reportPageOffsets[i]-oldPages+selectedPages;
    }
    markDirty(drawnReportFullWidth==isNankaiGroup(selected) ? (renderBody|renderMap) : renderAll);
}

void refreshLive(bool focusNew) {
    uint64_t key=visible.count && !demo?visible.groupKey(selected):0;
    const unsigned oldPage=page;
    const uint32_t oldTurn=lastTurn;
    if (pageCountSource==&visible) pageCountsDirty=true;
    visible=live;
    visible.setDisplayMask(displayMask);
    if (demo) {
        if (!focusNew) return;
        demo=false;
        settingsMode=false;
        filterSettingsMode=false;
        markDirty();
    }
    if (settingsMode) return;
    unsigned next=0;
    if (!focusNew && key)
        for (unsigned i=0;i<visible.groupCount();++i)
            if (visible.groupKey(i)==key) next=i;
    selectReport(next);
    if (!focusNew && visible.count && visible.groupKey(next)==key) {
        if (oldPage*pageRows()<lines.size()) page=oldPage;
        lastTurn=oldTurn;
    }
}

void drawReceiverStatus(uint32_t now,bool force) {
    static int previousGps=-1,previousL1s=-1;
    const bool live=seen && now-lastByte<3500;
    const bool l1s=live && rx.valid && now-rx.lastValid<5000;
    auto metric=[](int clearX,int clearWidth,int dotX,const char *text,uint32_t color,int fontSize) {
        lcd().fillRect(clearX,12,clearWidth,40,panel);
        lcd().fillCircle(dotX,32,4,color);
        label(dotX+11,22,text,color,fontSize);
    };
    if (force || previousGps!=static_cast<int>(gpsFix)) {
        metric(334,145,343,gpsFix?"GPS測位中":"GPS探索中",gpsFix?green:amber,20);
        previousGps=static_cast<int>(gpsFix);
    }
    if (force || previousL1s!=static_cast<int>(l1s)) {
        metric(515,103,524,l1s?"L1S受信":"L1S待機",l1s?green:amber,20);
        previousL1s=static_cast<int>(l1s);
    }
}

int statusClockX() { return demo?800:654; }

bool drawStatusClock(bool force) {
    static char previous[16]{};
    char value[16]{};
    time_t t=time(nullptr);
    if (synced) strftime(value,sizeof value,"%H:%M:%S",localtime(&t));
    else strlcpy(value,"時刻待機",sizeof value);
    if (!force && !strcmp(value,previous)) return false;
    const int x=statusClockX();
    lcd().fillRect(x,12,96,40,demo?amber:panel);
    centered(x,22,96,value,demo?bg:ink,20);
    strlcpy(previous,value,sizeof previous);
    return true;
}

void drawBatteryStatus(bool force) {
    static bool previousShown=false,previousCharging=false;
    static int previousLevel=-1;
    const auto batteryPresence=M5.Power.getBatteryPresence();
    // M5Tab5 reports battery voltage but its M5Unified battery-presence API is
    // unsupported. Its 2-cell pack stays above 6 V during normal operation.
    const bool connected=batteryPresence==decltype(batteryPresence)::present ||
        (batteryPresence==decltype(batteryPresence)::unsupported && M5.Power.getBatteryVoltage()>5500);
    const int level=connected?static_cast<int>(std::clamp<std::int32_t>(M5.Power.getBatteryLevel(),0,100)):-1;
    const bool charging=connected && M5.Power.isCharging();
    if (!force && previousShown==connected && previousLevel==level && previousCharging==charging) return;
    constexpr int batteryX=798,batteryY=24;
    lcd().fillRect(790,12,104,40,panel);
    if (connected) {
        const uint32_t color=charging?green:(level<=20?amber:muted);
        lcd().drawRoundRect(batteryX,batteryY,21,16,3,color);
        lcd().fillRoundRect(batteryX+21,batteryY+5,3,6,2,color);
        const int fillWidth=level*15/100;
        if (fillWidth) lcd().fillRoundRect(batteryX+3,batteryY+3,fillWidth,10,2,color);
        char percentage[8];
        snprintf(percentage,sizeof percentage,"%d%%",level);
        label(batteryX+31,22,percentage,color,18);
        if (charging) {
            lcd().drawLine(batteryX+12,batteryY+3,batteryX+8,batteryY+9,amber);
            lcd().drawLine(batteryX+8,batteryY+9,batteryX+12,batteryY+9,amber);
            lcd().drawLine(batteryX+12,batteryY+9,batteryX+9,batteryY+13,amber);
        }
    }
    previousShown=connected;
    previousLevel=level;
    previousCharging=charging;
}

void statusBar(uint32_t now) {
    if (demo) {
        lcd().fillRoundRect(16,8,900,48,10,amber);
        label(34,20,"デモ  |  DCR・DCX 公式試験配信データ",bg,24);
        label(450,22,"実際の災害情報ではありません",bg,16);
        drawStatusClock(true);
        lcd().fillRoundRect(930,8,116,48,10,buttonBg);
        centered(930,22,116,"デモ終了",ink,20);
        lcd().fillRoundRect(1050,8,112,48,10,buttonBg);
        centered(1050,22,112,"種別設定",ink,20);
        lcd().fillRoundRect(1168,8,96,48,10,buttonBg);
        centered(1168,22,96,"設定",ink,20);
        return;
    }
    lcd().fillRoundRect(16,14,34,34,8,green);
    lcd().fillRoundRect(18,27,8,8,1,bg);
    lcd().fillRoundRect(27,26,10,10,2,bg);
    lcd().fillRoundRect(39,27,8,8,1,bg);
    lcd().drawFastVLine(21,28,6,green);
    lcd().drawFastVLine(23,28,6,green);
    lcd().drawFastVLine(41,28,6,green);
    lcd().drawFastVLine(43,28,6,green);
    lcd().drawFastHLine(25,30,3,bg);
    lcd().drawFastHLine(37,30,3,bg);
    lcd().drawLine(35,27,40,22,bg);
    lcd().drawCircle(42,20,3,bg);
    label(62,20,"みちびき",ink,24);
    label(170,20,"災危通報",ink,24);

    lcd().fillRoundRect(324,12,580,40,10,panel);
    drawReceiverStatus(now,true);
    lcd().fillRoundRect(930,8,116,48,10,buttonBg);
    centered(930,22,116,"受信詳細",ink,20);
    drawStatusClock(true);
    drawBatteryStatus(true);

    lcd().fillRoundRect(1058,8,98,48,10,buttonBg);
    centered(1058,22,98,"種別設定",ink,20);
    lcd().fillRoundRect(1168,8,96,48,10,buttonBg);
    centered(1168,22,96,"設定",ink,20);
}

void drawReceiverDetailsValues(uint32_t now,bool force=false) {
    const int rowStart=largeText?190:222;
    const int rowPitch=largeText?44:36;
    const int labelX=largeText?102:240;
    const int valueX=largeText?460:520;
    const int rightEdge=largeText?1232:1094;
    const bool live=seen && now-lastByte<3500;
    const bool binaryDcr=gnssModule==GnssModule::UbloxM10 || gnssModule==GnssModule::Ag3335;
    const bool qsm=live && (binaryDcr?(binaryDcrFrames && now-lastBinaryDcr<5000):
                            (rx.qsm && now-rx.lastQsm<5000));
    const bool l1s=live && rx.valid && now-rx.lastValid<5000;
    auto age=[](uint32_t time,uint32_t now) {
        return (now-time)/1000;
    };
    struct Row { char text[96]; uint32_t color; };
    static Row previous[10]{};
    static bool previousBinary=false;
    const bool labelsChanged=force || previousBinary!=binaryDcr;
    if (labelsChanged) {
        lcd().fillRect(labelX,rowStart+3*rowPitch-2,valueX-labelX-8,2*rowPitch,bg);
        label(labelX,rowStart+3*rowPitch,binaryDcr?"バイナリ電文":"QZQSM 電文",muted,largeText?32:24);
        label(labelX,rowStart+4*rowPitch,binaryDcr?"バイナリ状態":"QZQSM 状態",muted,largeText?32:24);
        previousBinary=binaryDcr;
    }
    bool changed=labelsChanged;
    auto valueRow=[&](int y,const char *value,uint32_t color) {
        auto &row=previous[(y-rowStart)/rowPitch];
        if (!force && row.color==color && !strcmp(row.text,value)) return;
        strlcpy(row.text,value,sizeof row.text);
        row.color=color;
        lcd().fillRect(valueX-4,y-2,rightEdge-valueX,rowPitch-4,bg);
        label(valueX,y,value,color,largeText?32:24);
        changed=true;
    };
    char value[96];
    snprintf(value,sizeof value,"%s   時刻 %s",gpsFix?"測位中":"測位待ち",
             synced?"同期済":"未同期");
    valueRow(rowStart,value,gpsFix?green:amber);
    const char *moduleName=gnssModule==GnssModule::At6668?"AT6668":
                           gnssModule==GnssModule::UbloxM10?"u-blox M10":
                           gnssModule==GnssModule::Ag3335?"AG3335":gpsReady?"GNSS":"探索中";
    if (gpsReady) {
        snprintf(value,sizeof value,"%s / %s",moduleName,gnssPort==GnssPort::Usb?"USB-A":"PORT.A");
    } else if (gnssPortMode==GnssPortMode::GroveOnly) {
        snprintf(value,sizeof value,"探索中 / PORT.A");
    } else if (usbRecovery==UsbRecovery::PowerOff) {
        snprintf(value,sizeof value,"探索中 / USB-A再起動中");
    } else if (!usbVbusEnabled) {
        snprintf(value,sizeof value,"探索中 / USB-A給電設定失敗");
    } else if (!usbHostStarted) {
        snprintf(value,sizeof value,"探索中 / USBホスト失敗");
    } else {
        const int deviceCount=usbGps.deviceCount();
        const uint16_t vid=usbGps.deviceVid(),pid=usbGps.devicePid();
        if (deviceCount<0) {
            snprintf(value,sizeof value,"探索中 / USB状態取得失敗");
        } else if (deviceCount==0) {
            snprintf(value,sizeof value,"探索中 / USB機器未検出");
        } else if (!usbGps.hasConfiguredDevice()) {
            snprintf(value,sizeof value,"探索中 / USB列挙%s",
                     usbRecovery==UsbRecovery::Retried?"未完了":"待ち");
        } else if (vid || pid) {
            snprintf(value,sizeof value,"探索中 / USB %04X:%04X %s %luB",vid,pid,
                     usbGps.connected()?"接続":"未接続",
                     static_cast<unsigned long>(usbGps.receivedBytes()));
        } else {
            snprintf(value,sizeof value,"探索中 / USBシリアル接続待ち");
        }
    }
    valueRow(rowStart+rowPitch,value,gpsReady?green:amber);
    if (seen) snprintf(value,sizeof value,"%u秒前に受信",age(lastByte,now));
    else snprintf(value,sizeof value,"受信なし");
    valueRow(rowStart+2*rowPitch,value,live?ink:muted);
    snprintf(value,sizeof value,"%u 件",binaryDcr?binaryDcrFrames:rx.qsm);
    valueRow(rowStart+3*rowPitch,value,qsm?green:muted);
    if (qsm) snprintf(value,sizeof value,"最終 %u秒前",age(binaryDcr?lastBinaryDcr:rx.lastQsm,now));
    else snprintf(value,sizeof value,"受信待ち");
    valueRow(rowStart+4*rowPitch,value,qsm?ink:amber);
    snprintf(value,sizeof value,"%u 件   衛星 J%02u / MT%u",
             rx.valid,rx.sv,rx.mt);
    valueRow(rowStart+5*rowPitch,value,l1s?green:muted);
    snprintf(value,sizeof value,"MT43 %u件 / MT44 %u件   最終 ",rx.mt43,rx.mt44);
    if (rx.mt43 || rx.mt44) {
        const uint32_t last=rx.mt44 && (!rx.mt43 || now-rx.lastMt44<now-rx.lastMt43)?rx.lastMt44:rx.lastMt43;
        const unsigned seconds=age(last,now);
        char suffix[32];
        if (seconds<60) snprintf(suffix,sizeof suffix,"%u秒前",seconds);
        else if (seconds<3600) snprintf(suffix,sizeof suffix,"%u分前",seconds/60);
        else snprintf(suffix,sizeof suffix,"%u時間前",seconds/3600);
        strlcat(value,suffix,sizeof value);
    } else strlcat(value,"未受信",sizeof value);
    valueRow(rowStart+6*rowPitch,value,(rx.mt43||rx.mt44)?ink:muted);
    snprintf(value,sizeof value,"%u 件   L1S CRC / 衛星異常",rx.badFrame);
    valueRow(rowStart+7*rowPitch,value,rx.badFrame?amber:muted);
    snprintf(value,sizeof value,"%u 件   QZQSM チェックサム / 形式異常",rx.badNmea);
    valueRow(rowStart+8*rowPitch,value,rx.badNmea?amber:muted);
    snprintf(value,sizeof value,"%u 件   時刻 %s",rx.failed,synced?"同期済":"未同期");
    valueRow(rowStart+9*rowPitch,value,rx.failed?amber:muted);
    if (!force && changed && surface==&canvas) {
        const int x=labelsChanged?labelX:valueX-4;
        const int y=labelsChanged?rowStart+3*rowPitch-2:rowStart-2;
        const int width=rightEdge-x;
        const int height=labelsChanged?2*rowPitch:10*rowPitch;
        M5.Display.setClipRect(x,y,width,height);
        canvas.pushSprite(&M5.Display,0,0);
        M5.Display.clearClipRect();
    }
}

void drawReceiverDetails(uint32_t now) {
    const int panelX=largeText?48:186;
    const int panelY=largeText?76:112;
    const int panelWidth=largeText?1184:908;
    const int panelHeight=largeText?592:496;
    const int rowStart=largeText?190:222;
    const int rowPitch=largeText?44:36;
    const int labelX=largeText?102:240;
    lcd().fillRoundRect(panelX,panelY,panelWidth,panelHeight,20,bg);
    lcd().drawRoundRect(panelX,panelY,panelWidth,panelHeight,20,rule);
    lcd().fillRoundRect(panelX+20,panelY+20,panelWidth-40,64,12,buttonBg);
    label(panelX+46,panelY+36,"受信状態の詳細",ink,largeText?32:24);
    label(panelX+panelWidth-260,panelY+44,"タップで閉じる",muted,largeText?24:20);
    const char *rowTitle[]={"GPS","機種 / 接続","最終GNSSデータ",nullptr,nullptr,
        "L1S 有効フレーム","MT43 / MT44","破棄フレーム","不正なQZQSM","本文の復号失敗"};
    for (unsigned i=0;i<std::size(rowTitle);++i)
        if (rowTitle[i]) label(labelX,rowStart+i*rowPitch,rowTitle[i],muted,largeText?32:24);
    drawReceiverDetailsValues(now,true);
}

void openRawFrameOverlay() {
    const auto &reports=view();
    if (!reports.groupCount() || selected>=reports.groupCount()) return;
    const auto &report=reports.groupMember(selected,0);
    std::memcpy(rawFrameSnapshot,report.frame,sizeof rawFrameSnapshot);
    rawFrameSatellite=static_cast<uint8_t>(report.sv);
    rawFrameDcx=report.dcx;
    rawFrameOverlay=true;
    markDirty(renderDetails);
}

void drawRawFrameOverlay() {
    lcd().fillRoundRect(186,112,908,496,20,bg);
    lcd().drawRoundRect(186,112,908,496,20,rule);
    lcd().fillRoundRect(206,132,868,64,12,buttonBg);
    label(232,148,"解析用の生データ",ink,32);
    label(832,156,"タップで閉じる",muted,20);

    char metadata[80];
    snprintf(metadata,sizeof metadata,"衛星 J%02u  /  MT%u  /  CRC OK",
             rawFrameSatellite,rawFrameDcx?44:43);
    label(232,222,metadata,green,24);
    label(232,270,"L1S 生電文（250 bit / 16進数）",muted,24);

    constexpr char hexDigits[]="0123456789ABCDEF";
    char raw[64]{};
    for (unsigned i=0;i<31;++i) {
        raw[i*2]=hexDigits[rawFrameSnapshot[i]>>4];
        raw[i*2+1]=hexDigits[rawFrameSnapshot[i]&0x0f];
    }
    raw[62]=hexDigits[rawFrameSnapshot[31]>>4];
    raw[63]='\0';
    char first[33],second[32];
    std::memcpy(first,raw,32); first[32]='\0';
    std::memcpy(second,raw+32,31); second[31]='\0';
    label(232,322,first,infoBlue,24);
    label(232,366,second,infoBlue,24);

    if (rawFrameDcx) {
        char fields[96];
        snprintf(fields,sizeof fields,"CAMF  A1=%u  A2=%u  A3=%u  A4=%u",
                 QzssDcr::getBits(rawFrameSnapshot,24,2),
                 QzssDcr::getBits(rawFrameSnapshot,26,9),
                 QzssDcr::getBits(rawFrameSnapshot,35,5),
                 QzssDcr::getBits(rawFrameSnapshot,40,7));
        label(232,430,fields,ink,24);
    }
    label(232,490,"本文を5秒長押しすると表示できます",muted,20);
}

struct MapRange { const char *name; double lat,lon,height; };
constexpr MapRange japanOverview={"自動",35.2,134.5,27.5};
MapRange viewport=japanOverview;
constexpr double mapAspect=1.12;
constexpr int mapShiftX=548;

// Keep Pacific targets near Japan across the date line.
double mapLongitude(double lon) {
    return lon< -45.0 ? lon+360.0 : lon;
}

void ellipsePoint(const QzssDcx::Ellipse &ellipse,unsigned step,double &latitude,double &longitude) {
    const double angle=step*(6.283185307179586/48.0);
    const double rotation=ellipse.angle*0.0174532925199433;
    const double major=ellipse.majorKm*std::cos(angle);
    const double minor=ellipse.minorKm*std::sin(angle);
    const double east=major*std::cos(rotation)-minor*std::sin(rotation);
    const double north=major*std::sin(rotation)+minor*std::cos(rotation);
    latitude=ellipse.latitude+north/111.2;
    longitude=ellipse.longitude+east/(111.32*std::max(0.05,std::cos(latitude*0.0174532925199433)));
}

template<class Visit>
void visitAreaPoints(const JmaAreas::Area &area,Visit visit) {
    MapOverlayBuilder::visitAreaPaths(area,[&](uint32_t,const int16_t *points,int count) {
        for (int i=0;i<count;++i)
            visit(points[i*2],points[i*2+1],i==0);
    });
}

template<class Visit>
void visitArea(const JmaAreas::Area &area,Visit visit) {
    visitAreaPoints(area,[&](int x,int y,bool first) {
        visit(35.0+y*0.001,136.0+x*0.001,first);
    });
}

bool pointInArea(const JmaAreas::Area &area,double latitude,double longitude) {
    const double x=(longitude-136.0)*1000.0;
    const double y=(latitude-35.0)*1000.0;
    if (x<area.minX || x>area.maxX || y<area.minY || y>area.maxY) return false;
    bool inside=false;
    double previousLatitude=0,previousLongitude=0;
    visitArea(area,[&](double lat,double lon,bool first) {
        if (!first && crossesRayAt(previousLatitude,previousLongitude,lat,lon,latitude,longitude))
            inside=!inside;
        previousLatitude=lat;
        previousLongitude=lon;
    });
    return inside;
}

bool pointInAreaNear(const JmaAreas::Area &area,double latitude,double longitude) {
    const double latitudes[]={latitude,latitude+0.003,latitude-0.003,latitude,latitude};
    const double longitudes[]={longitude,longitude,longitude,longitude+0.003,longitude-0.003};
    bool active[5]{},inside[5]{};
    bool anyActive=false;
    for (unsigned i=0;i<5;++i) {
        const double x=(longitudes[i]-136.0)*1000.0;
        const double y=(latitudes[i]-35.0)*1000.0;
        active[i]=x>=area.minX && x<=area.maxX && y>=area.minY && y<=area.maxY;
        anyActive|=active[i];
    }
    if (!anyActive) return false;
    double previousLatitude=0,previousLongitude=0;
    visitArea(area,[&](double lat,double lon,bool first) {
        if (first) {
            previousLatitude=lat;
            previousLongitude=lon;
            return;
        }
        for (unsigned i=0;i<5;++i)
            if (active[i] && crossesRayAt(previousLatitude,previousLongitude,lat,lon,latitudes[i],longitudes[i]))
                inside[i]=!inside[i];
        previousLatitude=lat;
        previousLongitude=lon;
    });
    for (bool found:inside) if (found) return true;
    return false;
}

void fitReportTargets(const MapOverlay *regionalMap) {
    constexpr double padding=18.0;
    double south=0,north=0,west=0,east=0;
    bool changed=false;
    auto include=[&](double lat,double lon) {
        lon=mapLongitude(lon);
        if (!changed) {
            south=north=lat;
            west=east=lon;
            changed=true;
        }
        if (lat<south) { south=lat; changed=true; }
        if (lat>north) { north=lat; changed=true; }
        if (lon<west) { west=lon; changed=true; }
        if (lon>east) { east=lon; changed=true; }
    };
    uint64_t areas=regionalMap?regionalMap->prefectures:0;
    static std::vector<const JmaAreas::Area *> details;
    details.clear();
    if (regionalMap) details=regionalMap->details;
    const unsigned members=regionalMap?0:view().groupSize(selected);
    for (unsigned i=0;i<members;++i) {
        const auto &r=view().groupMember(selected,i);
        if (!r.dcx && (r.hazard==14 || r.hazard==10) && !warnings.empty()) continue;
        if (r.map.hasCoordinate) include(r.map.latitude,r.map.longitude);
        for (const auto &ellipse:r.map.ellipses) for (unsigned step=0;step<=48;++step) {
            double latitude,longitude;
            ellipsePoint(ellipse,step,latitude,longitude);
            include(latitude,longitude);
        }
        areas|=r.map.prefectures;
        details.insert(details.end(),r.map.details.begin(),r.map.details.end());
    }
    visitAutoFitAreas(details,areas,includeRemoteIslands,include);
    if (!changed) return;
    const double gpsLon=mapLongitude(gpsLongitude);
    viewportFollowsGps=gpsFix && (gpsLatitude<south || gpsLatitude>north || gpsLon<west || gpsLon>east);
    if (gpsFix) include(gpsLatitude,gpsLongitude);
    const double margin=gpsFix?50.0:padding;
    const double height=622.0*std::fmax((north-south)/(622-2*margin),
                                      (east-west)*mapAspect/(684-2*margin));
    viewport={"自動",(south+north)/2,(west+east)/2,std::fmax(height,0.25)};
}

void mapPoint(double latitude, double longitude, int &x, int &y) {
    const double scale=622.0/viewport.height;
    x=366+mapShiftX+int(std::lround((mapLongitude(longitude)-mapLongitude(viewport.lon))*scale*mapAspect));
    y=385-int(std::lround((latitude-viewport.lat)*scale));
}

template<class Visit>
void visitAreaPixels(const JmaAreas::Area &area,Visit visit) {
    int previousX=0,previousY=0;
    bool havePoint=false;
    visitAreaPoints(area,[&](int localX,int localY,bool first) {
        int x,y;
        mapPoint(35.0+localY*0.001,136.0+localX*0.001,x,y);
        if (first || !havePoint || x!=previousX || y!=previousY) {
            visit(x,y,first);
            previousX=x;
            previousY=y;
            havePoint=true;
        }
    });
}

void toggleMapZoom(int x,int y) {
    if (mapZoomed) {
        mapZoomed=false;
    } else {
        const double scale=622.0/viewport.height;
        mapZoomLatitude=viewport.lat+(385.0-y)/scale;
        mapZoomLongitude=mapLongitude(viewport.lon)+(x-(366+mapShiftX))/(scale*mapAspect);
        if (mapZoomLongitude>180) mapZoomLongitude-=360;
        if (mapZoomLongitude< -180) mapZoomLongitude+=360;
        mapZoomHeight=std::min(viewport.height,2.0);
        mapZoomed=true;
    }
    mapFrameDirty=true;
    markDirty(renderMap);
}

void drawFloodRiverLines() {
    for (unsigned member=0;member<view().groupSize(selected);++member) {
        const auto &report=view().groupMember(selected,member);
        if (report.dcx || report.hazard!=11 || !report.frame) continue;
        for (unsigned i=0;i<3;++i) {
            const auto region=QzssDcr::getBits64(report.frame,57+44*i,40);
            if (!region) continue;
            const uint64_t riverCode=region/100;
            const auto color=useTrainingColors(report)?muted:floodColor(QzssDcr::getBits(report.frame,53+44*i,4));
            auto path=std::lower_bound(std::begin(FloodRiverData::paths),std::end(FloodRiverData::paths),riverCode,
                [](const FloodRiverData::Path &candidate,uint64_t code){return candidate.riverCode<code;});
            for (;path!=std::end(FloodRiverData::paths) && path->riverCode==riverCode;++path) {
                int32_t longitude=path->longitude,latitude=path->latitude;
                int previousX,previousY;
                mapPoint(latitude*0.0001,longitude*0.0001,previousX,previousY);
                for (unsigned point=1;point<path->count;++point) {
                    const auto &delta=FloodRiverData::deltas[path->start+point-1];
                    longitude+=delta.longitude;
                    latitude+=delta.latitude;
                    int x,y;
                    mapPoint(latitude*0.0001,longitude*0.0001,x,y);
                    if (x!=previousX || y!=previousY) {
                        lcd().drawLine(previousX,previousY,x,y,color);
                        lcd().drawLine(previousX+1,previousY,x+1,y,color);
                    }
                    previousX=x; previousY=y;
                }
            }
        }
    }
}

bool insideJapanMap(double latitude, double longitude) {
    int x,y;
    mapPoint(latitude,longitude,x,y);
    return x>=24+mapShiftX && x<708+mapShiftX && y>=74 && y<696;
}

struct LandPoint { int x,y; };

// Fill polygon interiors using even-odd crossings, clipping to the map panel.
template<class Ring,class Point>
void fillLandRings(const Ring &rings,const Point &points,int offsetX,int offsetY) {
    static std::vector<LandPoint> projected;
    static std::vector<int> crossings;
    for (const auto &ring:rings) {
        if (ring.count<3) continue;
        projected.clear();
        int minX=INT32_MAX,maxX=INT32_MIN,minY=INT32_MAX,maxY=INT32_MIN;
        bool crossesSeam=false;
        double previousLon=0;
        for (unsigned i=0;i<ring.count;++i) {
            const auto &p=points[ring.start+i];
            const double lon=mapLongitude(p.lon);
            if (i && std::abs(lon-previousLon)>180) crossesSeam=true;
            previousLon=lon;
            int x,y;
            mapPoint(p.lat,p.lon,x,y);
            projected.push_back({x,y});
            minX=std::min(minX,x); maxX=std::max(maxX,x);
            minY=std::min(minY,y); maxY=std::max(maxY,y);
        }
        const int left=24+mapShiftX;
        const int right=708+mapShiftX;
        if (crossesSeam || maxX<left || minX>=right || maxY<74 || minY>=696) continue;
        for (int y=std::max(minY,74);y<=std::min(maxY,695);++y) {
            crossings.clear();
            for (size_t i=0,j=projected.size()-1;i<projected.size();j=i++) {
                const auto &a=projected[j],&b=projected[i];
                if ((a.y<=y && b.y>y) || (b.y<=y && a.y>y)) {
                    const auto x=a.x+int((int64_t(y-a.y)*(b.x-a.x))/(b.y-a.y));
                    crossings.push_back(x);
                }
            }
            std::sort(crossings.begin(),crossings.end());
            for (size_t i=1;i<crossings.size();i+=2) {
                const int left=std::max(24+mapShiftX,crossings[i-1]);
                const int right=std::min(707+mapShiftX,crossings[i]);
                if (right>=left) lcd().drawFastHLine(left-offsetX,y-offsetY,right-left+1,mapLand);
            }
        }
    }
}

void drawLandBackground() {
    auto render=[](int xOffset,int yOffset) {
        lcd().fillRoundRect(16+mapShiftX-xOffset,66-yOffset,700,638,16,mapSea);
        fillLandRings(SurroundingMapData::rings,SurroundingMapData::points,xOffset,yOffset);
        fillLandRings(JapanMapData::rings,JapanMapData::points,xOffset,yOffset);
    };
    if (!mapBackgroundAvailable) { render(0,0); return; }
    static MapRange cached=japanOverview;
    const double scale=622.0/viewport.height;
    const bool changed=!mapBackgroundReady ||
        std::abs(viewport.lat-cached.lat)*scale>0.5 ||
        std::abs(mapLongitude(viewport.lon)-mapLongitude(cached.lon))*scale*mapAspect>0.5 ||
        std::abs(viewport.height-cached.height)>viewport.height*0.001;
    auto *destination=surface;
    if (changed) {
        surface=&mapBackground;
        lcd().fillScreen(bg);
        render(16+mapShiftX,66);
        surface=destination;
        cached=viewport;
        mapBackgroundReady=true;
    }
    mapBackground.pushSprite(destination,16+mapShiftX,66);
}

void drawMunicipalBoundaries() {
    constexpr uint32_t transparentMagenta=0xff00ff;
    // Use the final zoom, including changes made to fit the report targets.
    if (viewport.height>4.0) return;
    auto drawLines=[&](int offsetX,int offsetY) {
        // Reject off-screen segments in the JMA data's native millidegrees.
        const int cx=std::lround((mapLongitude(viewport.lon)-136.0)*1000);
        const int cy=std::lround((viewport.lat-35.0)*1000);
        const int halfWidth=std::ceil(343*viewport.height*1000/(622*mapAspect))+1;
        const int halfHeight=std::ceil(312*viewport.height*1000/622)+1;
        auto drawArea=[&](const JmaAreas::Area &area) {
            if (area.maxX<cx-halfWidth || area.minX>cx+halfWidth ||
                area.maxY<cy-halfHeight || area.minY>cy+halfHeight) return;
            int prevX=0,prevY=0;
            visitAreaPoints(area,[&](int x,int y,bool first) {
                if (!first && std::max(x,prevX)>=cx-halfWidth && std::min(x,prevX)<=cx+halfWidth &&
                              std::max(y,prevY)>=cy-halfHeight && std::min(y,prevY)<=cy+halfHeight) {
                    int x1,y1,x2,y2;
                    mapPoint(35.0+prevY*0.001,136.0+prevX*0.001,x1,y1);
                    mapPoint(35.0+y*0.001,136.0+x*0.001,x2,y2);
                    if (x1!=x2 || y1!=y2) lcd().drawLine(x1-offsetX,y1-offsetY,x2-offsetX,y2-offsetY,mapMunicipal);
                }
                prevX=x;
                prevY=y;
            });
        };
        for (const auto &area:JmaAreas::areas)
            if (area.key/10000000==8) drawArea(area);
        for (const auto &ward:AdministrativeWards::areas) drawArea(ward);
    };
    if (!municipalLayerAvailable) { drawLines(0,0); return; }
    const double scale=622.0/viewport.height;
    const bool changed=!municipalLayerReady ||
        std::abs(viewport.lat-municipalLayerLatitude)*scale>0.5 ||
        std::abs(mapLongitude(viewport.lon)-mapLongitude(municipalLayerLongitude))*scale*mapAspect>0.5 ||
        std::abs(viewport.height-municipalLayerHeight)>viewport.height*0.001;
    auto *destination=surface;
    if (changed) {
        surface=&municipalLayer;
        lcd().fillScreen(transparentMagenta);
        lcd().setClipRect(8,8,684,622);
        drawLines(mapPanelX,mapPanelY);
        lcd().clearClipRect();
        surface=destination;
        municipalLayerLatitude=viewport.lat;
        municipalLayerLongitude=viewport.lon;
        municipalLayerHeight=viewport.height;
        municipalLayerReady=true;
    }
    destination->setClipRect(mapPanelX,mapPanelY,mapPanelWidth,mapPanelHeight);
    municipalLayer.pushSprite(destination,mapPanelX,mapPanelY,transparentMagenta);
    destination->clearClipRect();
}

template<class Color>
void drawAdministrativeLines(bool showCoast,uint64_t outlinedPrefectures,Color colorFor) {
    const int cx=std::lround((mapLongitude(viewport.lon)-136.0)*1000);
    const int cy=std::lround((viewport.lat-35.0)*1000);
    const int halfWidth=std::ceil(343*viewport.height*1000/(622*mapAspect))+1;
    const int halfHeight=std::ceil(312*viewport.height*1000/622)+1;
    for (const auto &path:JmaPrefectureBoundaries::paths) {
        if (!path.second && !showCoast &&
            !(outlinedPrefectures&(uint64_t{1}<<(path.first-1)))) continue;
        if (path.maxX<cx-halfWidth || path.minX>cx+halfWidth ||
            path.maxY<cy-halfHeight || path.minY>cy+halfHeight) continue;
        if (!path.count) continue;
        auto previous=JmaPrefectureBoundaries::points[path.start];
        int previousX,previousY;
        mapPoint(35.0+previous.y*0.001,136.0+previous.x*0.001,previousX,previousY);
        for (unsigned i=1;i<path.count;++i) {
            const auto &point=JmaPrefectureBoundaries::points[path.start+i];
            int x,y;
            mapPoint(35.0+point.y*0.001,136.0+point.x*0.001,x,y);
            if ((x!=previousX || y!=previousY) &&
                std::max(x,previousX)>=24+mapShiftX && std::min(x,previousX)<708+mapShiftX &&
                std::max(y,previousY)>=74 && std::min(y,previousY)<696) {
                const auto color=colorFor(path.first,path.second,previousX,previousY,x,y,
                    35.0+(point.y+previous.y)*0.0005,136.0+(point.x+previous.x)*0.0005);

                if (color) lcd().drawLine(previousX,previousY,x,y,color);
            }
            previous=point;
            previousX=x;
            previousY=y;
        }
    }
}

void drawMarkerAt(int x,int y,uint32_t color,bool cross) {
    lcd().fillCircle(x,y,7,color);
    lcd().drawCircle(x,y,12,color);
    if (cross) {
        lcd().drawFastHLine(x-17,y,35,color);
        lcd().drawFastVLine(x,y-17,35,color);
    }
}

void drawMarker(double latitude, double longitude, uint32_t color, bool cross) {
    int x,y;
    mapPoint(latitude,longitude,x,y);
    drawMarkerAt(x,y,color,cross);
}

struct RegionalMapColors {
    uint32_t fill=0,stroke=0;
};

void includeRegionalColor(RegionalMapColors &colors,uint32_t color) {
    if (!colors.stroke) {
        colors.fill=colors.stroke=color;
    } else if ((colors.fill==warningRed && color==advisoryGold) ||
               (colors.fill==advisoryGold && color==warningRed)) {
        colors.fill=advisoryGold;
        colors.stroke=warningRed;
    } else {
        colors.fill=colors.stroke=strongerColor(colors.stroke,color);
    }
}

struct RegionalPageMap {
    MapOverlay overlay;
    RegionalMapColors prefectureColors[47]{};
    std::vector<std::pair<const JmaAreas::Area *,RegionalMapColors>> detailColors;
};

RegionalPageMap pageMap(RegionalDisplay::Category category) {
    RegionalPageMap result;
    if (!category) {
        result.overlay=view().groupMap(selected,!warnings.empty());
        return result;
    }
    const auto group=regionalGroupKey(category,warnings);
    for (const auto &w:warnings) {
        if (regionalGroupKey(w.category,warnings)!=group) continue;
        MapOverlay region;
        if (w.category.hazard==10)
            MapOverlayBuilder::addRegionCode(region,MapOverlayBuilder::Code::WeatherForecastRegion,w.region);
        else if (w.category.hazard==14)
            MapOverlayBuilder::addMarineRegion(region,w.region);
        result.overlay.prefectures|=region.prefectures;
        result.overlay.regionCount=static_cast<uint16_t>(result.overlay.regionCount+region.regionCount);
        result.overlay.regionsOutsideJapan=static_cast<uint16_t>(result.overlay.regionsOutsideJapan+region.regionsOutsideJapan);
        const auto color=categoryColor(w.category);
        for (unsigned p=0;p<47;++p) if (region.prefectures&(uint64_t{1}<<p))
            includeRegionalColor(result.prefectureColors[p],color);
        for (auto area:region.details) {
            if (std::find(result.overlay.details.begin(),result.overlay.details.end(),area)==result.overlay.details.end())
                result.overlay.details.push_back(area);
            auto found=std::find_if(result.detailColors.begin(),result.detailColors.end(),
                [&](const auto &item){return item.first==area;});
            if (found==result.detailColors.end()) {
                RegionalMapColors colors;
                includeRegionalColor(colors,color);
                result.detailColors.push_back({area,colors});
            } else includeRegionalColor(found->second,color);
        }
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
        if (!r.dcx && !warnings.empty() && (r.hazard==10 || r.hazard==14)) continue;
        color=strongerColor(color,reportHeadingColor(r));
    }
    return color?color:infoBlue;
}

uint32_t reportGroupPriorityColor() {
    if (!view().count) return muted;
    if (useTrainingColors(view().groupMember(selected,0))) return muted;
    uint32_t color=0;
    for (const auto &warning:warnings)
        color=strongerColor(color,categoryColor(warning.category));
    for (unsigned i=0;i<view().groupSize(selected);++i) {
        const auto &report=view().groupMember(selected,i);
        if (!report.dcx && !warnings.empty() && (report.hazard==10 || report.hazard==14)) continue;
        color=strongerColor(color,reportHeadingColor(report));
    }
    return color?color:infoBlue;
}

uint32_t reportClassificationColor() {
    if (!view().count) return muted;
    if (useTrainingColors(view().groupMember(selected,0))) return muted;
    uint32_t color=0;
    for (unsigned i=0;i<view().groupSize(selected);++i) {
        const auto &report=view().groupMember(selected,i);
        if (report.dcx) continue;
        switch (QzssDcr::getBits(report.frame,14,3)) {
        case 1: color=strongerColor(color,warningRed); break;
        case 2: color=strongerColor(color,advisoryGold); break;
        case 3: color=strongerColor(color,infoBlue); break;
        }
    }
    return color?color:reportGroupPriorityColor();
}

void drawJapanMap() {
    const bool subdued=view().count && useTrainingColors(view().groupMember(selected,0));
    const auto category=currentCategory();
    const bool sea=category.hazard==14;
    const uint32_t areaColor=displayColor(category);
    const auto regionalMap=pageMap(category);
    const MapOverlay combined=view().count?regionalMap.overlay:MapOverlay{};
    uint32_t pointColor=0;
    uint32_t prefectureColors[47]{};
    if (!category && view().count) {
        const unsigned members=view().groupSize(selected);
        for (unsigned i=0;i<members;++i) {
            const auto &r=view().groupMember(selected,i);
            if (!r.dcx && !warnings.empty() && (r.hazard==10 || r.hazard==14)) continue;
            if (r.map.hasCoordinate && !pointColor)
                pointColor=r.map.coordinateHazard==2?advisoryGold:reportColor(r);
            for (unsigned p=0;p<47;++p)
                if (r.map.prefectures & (uint64_t{1}<<p))
                    prefectureColors[p]=strongerColor(prefectureColors[p],reportColor(r,p+1));
        }
    }
    for (unsigned p=0;p<47;++p) {
        const unsigned intensity=combined.seismicIntensityByPrefecture[p+1];
        if (intensity) prefectureColors[p]=strongerColor(prefectureColors[p],subdued?muted:seismicMapColor(intensity));
    }
    uint64_t reportedPrefectures=combined.prefectures;
    for (unsigned p=0;p<47;++p)
        if (prefectureColors[p] || regionalMap.prefectureColors[p].fill ||
            combined.seismicIntensityByPrefecture[p+1])
            reportedPrefectures|=uint64_t{1}<<p;
    auto prefectureStroke=[&](unsigned p) {
        if (subdued) return muted;
        if (category && regionalMap.prefectureColors[p].stroke) return regionalMap.prefectureColors[p].stroke;
        if (category) return areaColor;
        return prefectureColors[p];
    };
    auto prefectureFill=[&](unsigned p) {
        if (subdued) return muted;
        if (category && regionalMap.prefectureColors[p].fill) return regionalMap.prefectureColors[p].fill;
        if (category) return areaColor;
        return prefectureColors[p];
    };
    viewport=japanOverview;
    viewportFollowsGps=true;
    if (gpsFix) viewport={"自動",gpsLatitude,gpsLongitude,2.0};
    if (view().count) fitReportTargets(category?&combined:nullptr);
    if (mapZoomed) viewport={"手動",mapZoomLatitude,mapZoomLongitude,mapZoomHeight};
    drawLandBackground();
    const MapOverlay *overlay=view().groupCount()?&combined:nullptr;
    lcd().setClipRect(24+mapShiftX,74,684,622);
    auto detailColorsFor=[&](const JmaAreas::Area *area) -> RegionalMapColors {
        if (subdued) return {muted,muted};
        if (category) {
            const auto found=std::find_if(regionalMap.detailColors.begin(),regionalMap.detailColors.end(),
                [&](const auto &item){return item.first==area;});
            return found==regionalMap.detailColors.end()?RegionalMapColors{areaColor,areaColor}:found->second;
        }
        uint32_t stroke=0;
        const auto size=view().groupSize(selected);
        for (unsigned i=0;i<size;++i) {
            const auto &r=view().groupMember(selected,i);
            const auto &details=r.map.details;
            if (std::find(details.begin(),details.end(),area)==details.end()) continue;
            stroke=strongerColor(stroke,reportColor(r));
            if (stroke==warningRed) break;
        }
        return {stroke,stroke};
    };
    auto tintedMapColor=[](uint32_t base,uint32_t stroke) {
        uint32_t tint=0;
        for (int shift:{0,8,16})
            tint|=((4*((base>>shift)&255)+((stroke>>shift)&255))/5)<<shift;
        return tint;
    };
    auto mapColor565=[](uint32_t color) {
        return static_cast<uint16_t>((((color>>19)&0x1f)<<11)|(((color>>10)&0x3f)<<5)|((color>>3)&0x1f));
    };
    static std::vector<std::pair<uint16_t,uint32_t>> marineFillStrokes,landFillStrokes;
    marineFillStrokes.clear();
    landFillStrokes.clear();
    struct TargetPin { int x=0,y=0,width=0; uint32_t color=0; };
    const bool dcx=!category && view().count && view().groupMember(selected,0).dcx;
    static std::vector<TargetPin> detailPins;
    detailPins.clear();
    if (combined.prefectures || !combined.details.empty() || !combined.ellipses.empty()) {
        static MapShade shade;
        auto paint=[&](uint32_t base,uint32_t stroke,TargetPin *pin=nullptr) {
            // Blend 20% of the outline color into the underlying land or sea.
            const uint32_t tint=tintedMapColor(base,stroke);
            shade.paint([&](int x,int y,int width) {
                lcd().drawFastHLine(x+mapShiftX,y,width,tint);
                if (pin && width>pin->width)
                    *pin={x+width/2+mapShiftX,y,width,stroke};
            });
        };
        for (const auto &ring:JapanMapData::rings) {
            if (!(combined.prefectures & (uint64_t{1}<<(ring.prefecture-1))) || ring.count<3) continue;
            int px=0,py=0;
            for (unsigned i=0;i<=ring.count;++i) {
                const auto &p=JapanMapData::points[ring.start+(i==ring.count?0:i)];
                int x,y;
                mapPoint(p.lat,p.lon,x,y);
                x-=mapShiftX;
                if (i) shade.edge(px,py,x,y);
                px=x; py=y;
            }
            const unsigned p=ring.prefecture-1;
            paint(mapLand,prefectureFill(p));
        }
        for (auto area:combined.details) {
            const auto hazard=area->key/10000000;
            if (hazard==5) continue; // Open coastal paths have no interior.
            const auto colors=detailColorsFor(area);
            if (colors.stroke) {
                auto &fills=hazard==14?marineFillStrokes:landFillStrokes;
                const uint32_t base=hazard==14?mapSea:mapLand;
                fills.push_back({mapColor565(tintedMapColor(base,colors.fill)),colors.stroke});
            }
            int px=0,py=0;
            visitAreaPixels(*area,[&](int x,int y,bool first) {
                x-=mapShiftX;
                if (!first) shade.edge(px,py,x,y);
                px=x; py=y;
            });
            TargetPin pin;
            paint(hazard==14?mapSea:mapLand,colors.fill,dcx?&pin:nullptr);
            if (pin.width) {
                pin.color=colors.stroke;
                detailPins.push_back(pin);
            }
        }
        auto normalizeFills=[](auto &fills) {
            std::sort(fills.begin(),fills.end(),[](const auto &a,const auto &b){return a.first<b.first;});
            for (size_t i=1;i<fills.size();) {
                if (fills[i-1].first==fills[i].first) {
                    fills[i-1].second=strongerColor(fills[i-1].second,fills[i].second);
                    fills.erase(fills.begin()+i);
                } else ++i;
            }
        };
        normalizeFills(marineFillStrokes);
        normalizeFills(landFillStrokes);
        for (unsigned i=0;i<view().groupSize(selected);++i) {
            const auto &report=view().groupMember(selected,i);
            for (const auto &ellipse:report.map.ellipses) {
                int px=0,py=0;
                for (unsigned step=0;step<=48;++step) {
                    double latitude,longitude;
                    ellipsePoint(ellipse,step,latitude,longitude);
                    int x,y;
                    mapPoint(latitude,longitude,x,y);
                    x-=mapShiftX;
                    if (step) shade.edge(px,py,x,y);
                    px=x; py=y;
                }
                paint(mapSea,reportColor(report));
            }
        }
    }
    drawMunicipalBoundaries();
    drawFloodRiverLines();
    for (auto area:combined.details) {
        const auto stroke=detailColorsFor(area).stroke;
        int px=0,py=0;
        visitAreaPixels(*area,[&](int x,int y,bool first) {
            if (first) lcd().fillCircle(x,y,1,stroke);
            else {
                lcd().drawLine(px,py,x,y,stroke);
                if (sea && std::abs(y-py)>std::abs(x-px)) lcd().drawLine(px+1,py,x+1,y,stroke);
                else if (sea || area->key/10000000==5) lcd().drawLine(px,py+1,x,y+1,stroke);
            }
            px=x; py=y;
        });
    }
    if (!category) for (unsigned i=0;i<view().groupSize(selected);++i) {
        const auto &report=view().groupMember(selected,i);
        for (const auto &ellipse:report.map.ellipses) {
            int previousX=0,previousY=0;
            for (unsigned step=0;step<=48;++step) {
                double latitude,longitude;
                ellipsePoint(ellipse,step,latitude,longitude);
                int x,y;
                mapPoint(latitude,longitude,x,y);
                if (step) lcd().drawLine(previousX,previousY,x,y,reportColor(report));
                previousX=x; previousY=y;
            }
            if (insideJapanMap(ellipse.latitude,ellipse.longitude))
                drawMarker(ellipse.latitude,ellipse.longitude,reportColor(report),true);
        }
    }
    const bool detailed=viewport.height<=4.0;
    if (sea || detailed || reportedPrefectures || !combined.details.empty()) {
        auto fillStrokeAt=[&](int x1,int y1,int x2,int y2,bool marine) {
            const auto &fills=marine?marineFillStrokes:landFillStrokes;
            if (surface!=&mapFrame || fills.empty()) return uint32_t{0};
            const double dx=x2-x1,dy=y2-y1;
            const double length=std::hypot(dx,dy);
            if (length<1.0) return uint32_t{0};
            const double normalX=-dy/length,normalY=dx/length;
            uint32_t color=0;
            const int centerX=(x1+x2)/2,centerY=(y1+y2)/2;
            constexpr int distance=2;
            for (int sign:{-1,1}) {
                const int sx=centerX+static_cast<int>(std::lround(normalX*distance*sign));
                const int sy=centerY+static_cast<int>(std::lround(normalY*distance*sign));
                const auto pixel=lcd().readPixel(sx,sy);
                const auto found=std::lower_bound(fills.begin(),fills.end(),pixel,
                    [](const auto &entry,uint16_t value){return entry.first<value;});
                if (found!=fills.end() && found->first==pixel)
                    color=strongerColor(color,found->second);
                if (color==warningRed) return color;
            }
            return color;
        };
        drawAdministrativeLines(sea || detailed,reportedPrefectures,[&](unsigned first,unsigned second,
            int x1,int y1,int x2,int y2,double lat,double lon) {
            const bool coast=second==0;
            uint32_t color=0;
            if (!coast || !sea) {
                const unsigned p=first-1;
                if (reportedPrefectures&(uint64_t{1}<<p)) color=prefectureStroke(p);
                if (second && (reportedPrefectures&(uint64_t{1}<<(second-1))))
                    color=strongerColor(color,prefectureStroke(second-1));
            }
            if (color==warningRed) return color;
            if (surface==&mapFrame) {
                const uint32_t filled=fillStrokeAt(x1,y1,x2,y2,coast && sea);
                if (filled) color=strongerColor(color,filled);
                if (coast && sea) return color?color:mapCoastline;
                return color?color:(detailed?mapPrefecture:0u);
            }
            for (const auto *area:combined.details) {
                const auto hazard=area->key/10000000;
                if (hazard==5 || (hazard==14)!=coast) continue;
                if (!pointInAreaNear(*area,lat,lon)) continue;
                color=strongerColor(color,detailColorsFor(area).stroke);
                if (color==warningRed) break;
            }
            if (color) return color;
            if (coast && sea) return mapCoastline;
            return detailed?mapPrefecture:0u;
        });
    }

    for (const auto &pin:detailPins)
        drawMarkerAt(pin.x,pin.y,pin.color,true);
    const unsigned coordinateCount=!category && view().count?view().groupCoordinateCount(selected):0;
    const bool hasCoordinate=coordinateCount!=0;
    for (unsigned i=0;hasCoordinate && i<view().groupSize(selected);++i) {
        const auto &entry=view().groupMember(selected,i).map;
        if (entry.hasCoordinate && entry.ellipses.empty() && insideJapanMap(entry.latitude,entry.longitude)) {
            const auto &report=view().groupMember(selected,i);
            const uint32_t color=useTrainingColors(report)?muted:
                entry.coordinateHazard==2?advisoryGold:reportColor(report);
            drawMarker(entry.latitude,entry.longitude,color,false);
        }
    }

    lcd().clearClipRect();
    lcd().fillTriangle(44+mapShiftX,86,36+mapShiftX,111,44+mapShiftX,106,ink);
    lcd().fillTriangle(44+mapShiftX,86,52+mapShiftX,111,44+mapShiftX,106,muted);
    label(37+mapShiftX,116,"N",muted,20);
    if (hasCoordinate) {
        char coordinates[90];
        if (coordinateCount>1)
            snprintf(coordinates,sizeof coordinates,"座標 %+.4f, %+.4f ほか%u件",overlay->latitude,overlay->longitude,coordinateCount-1);
        else {
            const char *labelName=overlay->coordinateHazard==15?"DCX対象中心":overlay->coordinateHazard==12?"台風中心":"震源";
            snprintf(coordinates,sizeof coordinates,"%s %+.4f, %+.4f",labelName,overlay->latitude,overlay->longitude);
        }
        label(32+mapShiftX,672,coordinates,pointColor,20);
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
        case Move::previousGroup: return groups>1;
        case Move::nextGroup: return groups>1;
        case Move::previousPage: return page>0;
        case Move::nextPage: return (page+1)*pageRows()<lines.size();
    }
    return false;
}

void showReportPage(unsigned nextPage) {
    const auto previousCategory=currentCategory();
    page=nextPage;
    if (previousCategory==currentCategory()) {
        markDirty(renderBody);
    } else {
        mapFrameDirty=true;
        markDirty(renderBody|renderMap);
    }
}

void navigate(Move move) {
    if (!availableMove(move)) return;
    lastTurn=millis();
    const unsigned groups=view().groupCount();
    switch (move) {
        case Move::previousGroup: selectReport(selected?selected-1:groups-1); break;
        case Move::nextGroup: selectReport((selected+1)%groups); break;
        case Move::previousPage: showReportPage(page-1); break;
        case Move::nextPage: showReportPage(page+1); break;
    }
}

void advanceReport() {
    if (availableMove(Move::nextPage)) navigate(Move::nextPage);
    else if (view().groupCount()==1 && page) selectReport(0);
    else navigate(Move::nextGroup);
}

uint32_t tintedPanel(uint32_t accent,unsigned divisor) {
    uint32_t color=0;
    for (int shift:{0,8,16})
        color|=((((divisor-1)*((panel>>shift)&255)+((accent>>shift)&255))/divisor)<<shift);
    return color;
}

void rememberMapPosition() {
    mapFrameGpsValid=gpsFix;
    mapFrameGpsLatitude=gpsLatitude;
    mapFrameGpsLongitude=gpsLongitude;
}

void drawCurrentLocation() {
    if (!gpsFix || !insideJapanMap(gpsLatitude,gpsLongitude)) return;
    lcd().setClipRect(24+mapShiftX,74,684,622);
    drawMarker(gpsLatitude,gpsLongitude,green,true);
    lcd().clearClipRect();
}

void drawMapPanel() {
#if defined(QZSS_ENABLE_DASHBOARD_PROFILE)
    const uint32_t profileStarted=micros();
#endif
    if (mapFrameAvailable) {
        if (!mapFrameReady || mapFrameDirty) {
            auto *destination=surface;
            surface=&mapFrame;
            lcd().fillScreen(bg);
            drawJapanMap();
            surface=destination;
        }
        lcd().setClipRect(mapPanelX,mapPanelY,mapPanelWidth,mapPanelHeight);
        mapFrame.pushSprite(surface,0,0);
        lcd().clearClipRect();
    } else {
        lcd().fillRect(mapPanelX,mapPanelY,mapPanelWidth,mapPanelHeight,bg);
        drawJapanMap();
    }
    drawCurrentLocation();
    if (mapFrameDirty || !mapFrameReady || !mapFrameAvailable) {
        mapFitGpsLatitude=gpsLatitude;
        mapFitGpsLongitude=gpsLongitude;
    }
    mapFrameReady=true;
    mapFrameDirty=false;
    rememberMapPosition();
#if defined(QZSS_ENABLE_DASHBOARD_PROFILE)
    recordProfile(ProfileStage::Map,micros()-profileStarted);
#endif
}

struct MarkerRegion { int x,y,w,h; };

MarkerRegion redrawMapMarker() {
    int left=708+mapShiftX,right=24+mapShiftX,top=696,bottom=74;
    auto include=[&](double lat,double lon) {
        if (!insideJapanMap(lat,lon)) return;
        int x,y;
        mapPoint(lat,lon,x,y);
        left=std::min(left,x-18); right=std::max(right,x+19);
        top=std::min(top,y-18); bottom=std::max(bottom,y+19);
    };
    if (mapFrameGpsValid) include(mapFrameGpsLatitude,mapFrameGpsLongitude);
    if (gpsFix) include(gpsLatitude,gpsLongitude);
    left=std::max(left,24+mapShiftX); right=std::min(right,708+mapShiftX);
    top=std::max(top,74); bottom=std::min(bottom,696);
    const MarkerRegion region{left,top,right-left,bottom-top};
    if (region.w>0 && region.h>0) {
        lcd().setClipRect(region.x,region.y,region.w,region.h);
        mapFrame.pushSprite(surface,0,0);
        lcd().clearClipRect();
        drawCurrentLocation();
    }
    rememberMapPosition();
    return region;
}

void drawHeadingMarquee(uint32_t now,bool advance) {
    if (!headingScrollActive || headingScrollText.empty()) return;
    if (advance) {
        if (now-headingScrollAt<45) return;
        headingScrollAt=now;
        const int cycle=lcd().textWidth(headingScrollText.c_str())+64;
        if (++headingScrollOffset>=cycle) headingScrollOffset=0;
    }
    constexpr int y=84,height=42;
    auto *destination=surface;
    lcd().setClipRect(headingScrollX,y,headingScrollWidth,height);
    lcd().fillRect(headingScrollX,y,headingScrollWidth,height,tintedPanel(headingScrollColor,4));
    lcd().setFont(&fonts::lgfxJapanGothic_32);
    lcd().setTextColor(headingScrollColor);
    const int textWidth=lcd().textWidth(headingScrollText.c_str());
    const int firstX=headingScrollX-headingScrollOffset;
    lcd().drawString(headingScrollText.c_str(),firstX,87);
    lcd().drawString(headingScrollText.c_str(),firstX+1,87);
    lcd().drawString(headingScrollText.c_str(),firstX+textWidth+64,87);
    lcd().drawString(headingScrollText.c_str(),firstX+textWidth+65,87);
    lcd().clearClipRect();
    if (destination==&canvas && advance) {
        M5.Display.setClipRect(headingScrollX,y,headingScrollWidth,height);
        canvas.pushSprite(&M5.Display,0,0);
        M5.Display.clearClipRect();
    }
}

void drawReport() {
    reportDrawnAt=millis();
    reportTintRemaining=0;
    auto bodyColor=[&](std::optional<uint32_t> receivedAt) {
        if (demo || !receivedAt) return ink;
        const uint32_t age=reportDrawnAt-*receivedAt;
        if (age>=recentReportDuration) return ink;
        const uint32_t remaining=recentReportDuration-age;
        if (!reportTintRemaining || remaining<reportTintRemaining) reportTintRemaining=remaining;
        return recentReportInk;
    };
    const bool fullWidth=isNankaiGroup(selected);
    drawnReportFullWidth=fullWidth;
    const unsigned displayRows=pageRows();
    const int px=16;
    const int pw=fullWidth?1248:534;
    if (!fullWidth) lcd().fillRect(px+pw,66,mapPanelX-(px+pw),638,bg);
    lcd().fillRect(px,66,pw,638,bg);
    lcd().fillRoundRect(px,66,pw,638,16,panel);
    const unsigned groups=view().groupCount();
    if (!groups) {
        headingScrollActive=false;
        const bool off=!displayMask;
        const int cx=px+pw/2,cy=276;
        for (int radius=24;radius<=72;radius+=24) lcd().drawCircle(cx,cy,radius,0x285365);
        lcd().drawLine(cx,cy,cx+50,cy-50,green);
        lcd().fillCircle(cx+30,cy-30,6,green);
        lcd().fillCircle(cx,cy,6,green);
        centered(px,382,pw,demo?"試験電文の検証に失敗しました":off?"全種別が非表示です":"表示する通報はありません",ink,24);
        const char *hint=demo?"右上の「デモ終了」で戻ります":off?"種別設定で通報種別を選択してください":
            !seen?"GPSユニットの接続を確認してください":
            !rx.valid?"空の開けた場所で信号を待ってください":
            (rx.mt43||rx.mt44)?"選択した種別の通報を待っています":"L1S 受信済み / MT43・MT44 待機中";
        centered(px,428,pw,hint,muted,20);
    } else {
        const auto &r=view().groupMember(selected,0);
        const auto category=currentCategory();
        const size_t first=page*displayRows;
        const ReportSection *section=nullptr;
        for (const auto &item:sections) {
            if (item.start>first) break;
            section=&item;
        }
        const uint32_t accent=category?displayColor(category):section?section->color:displayColor(category);
        const uint32_t titleAccent=reportClassificationColor();
        char s[112];
        std::string heading;
        if (category) heading=lines[first].text;
        else if (section) heading=section->title;
        else {
            const auto firstNewline=r.text.find('\n');
            const auto next=r.text.find('\n',firstNewline==std::string::npos?0:firstNewline+1);
            if (firstNewline!=std::string::npos)
                heading=r.text.substr(firstNewline+1,next-firstNewline-1);
        }
        const int cardX=px+16,cardWidth=pw-32;
        const int titleX=cardX+16,headingWidth=cardWidth-32;
        lcd().fillRoundRect(cardX,76,cardWidth,54,10,tintedPanel(titleAccent,4));
        lcd().fillRoundRect(cardX+5,85,4,36,2,titleAccent);
        const int headingSize=largeText?32:24;
        lcd().setFont(headingSize==32?&fonts::lgfxJapanGothic_32:&fonts::lgfxJapanGothic_24);
        const bool headingOverflows=lcd().textWidth(heading.c_str())>headingWidth-1;
        headingScrollActive=largeText && headingOverflows;
        if (headingScrollActive) {
            headingScrollText=heading;
            headingScrollColor=titleAccent;
            headingScrollX=titleX;
            headingScrollWidth=headingWidth-1;
            headingScrollOffset=0;
            headingScrollAt=millis();
            drawHeadingMarquee(headingScrollAt,false);
        } else if (!headingOverflows) {
            label(titleX,91,heading.c_str(),titleAccent,headingSize);
            label(titleX+1,91,heading.c_str(),titleAccent,headingSize);
        } else {
            auto wrapped=headerLines(heading,headingWidth-1,24);
            if (wrapped.size()>2) {
                wrapped.resize(2);
                auto &last=wrapped.back().cells[0];
                while (!last.empty() && lcd().textWidth((last+"…").c_str())>headingWidth-1) {
                    size_t offset=last.size()-1;
                    while (offset && (static_cast<unsigned char>(last[offset])&0xc0)==0x80) --offset;
                    last.resize(offset);
                }
                last+="…";
            }
            for (unsigned i=0;i<wrapped.size();++i) {
                const auto &text=wrapped[i].cells[0];
                const int y=wrapped.size()==1?91:79+i*24;
                label(titleX,y,text.c_str(),titleAccent,24);
                label(titleX+1,y,text.c_str(),titleAccent,24);
            }
        }

        std::string_view time=category?lines[first].stamp:section?section->stamp:issue;
        std::string_view classification;
        if (time.starts_with("【")) {
            const auto closing=time.find("】 ");
            if (closing!=time.npos) {
                classification=time.substr(std::strlen("【"),closing-std::strlen("【"));
                time.remove_prefix(closing+std::strlen("】 "));
            }
        }
        const bool reception=time.starts_with("受信");
        if (time.starts_with("受信 ")) time.remove_prefix(std::strlen("受信 "));
        else if (reception) time="不明";
        if (time.ends_with(" 発表")) time.remove_suffix(std::strlen(" 発表"));
        if (time=="発表時刻不明" || time.empty()) time="不明";
        const std::string timeText(time);
        label(cardX,142,reception?"受信":"発表",muted,largeText?24:20);
        label(cardX+52,139,timeText.c_str(),ink,largeText?32:24);
        const int timeEnd=cardX+52+lcd().textWidth(timeText.c_str());
        if (r.training) classification="訓練・試験";
        const std::string badge(classification);
        lcd().setFont(largeText?&fonts::lgfxJapanGothic_24:&fonts::lgfxJapanGothicP_20);
        const int badgeWidth=badge.empty()?0:lcd().textWidth(badge.c_str())+14;
        const int metadataRight=cardX+cardWidth;
        if (category) {
            snprintf(s,sizeof s,category.hazard==14?"対象 %u海域":"対象 %u地域",regionCount(category));
            const int countX=metadataRight-lcd().textWidth(s);
            if (timeEnd+10+(r.training?badgeWidth+8:0)<=countX)
                label(countX,142,s,muted,largeText?24:20);
        }
        if (badgeWidth && timeEnd+10+badgeWidth<=metadataRight &&
            (r.training || !category || timeEnd+10+badgeWidth<metadataRight-120)) {
            lcd().fillRoundRect(timeEnd+10,137,badgeWidth,28,7,tintedPanel(accent,6));
            label(timeEnd+17,142,badge.c_str(),muted,largeText?24:20);
        }
        lcd().drawFastHLine(cardX,180,cardWidth,rule);
        const size_t start=first+(category?1:0);
        size_t end=std::min(lines.size(),first+displayRows);
        while (end>start && lines[end-1].text.empty()) --end;
        auto rowHeight=[&](const TextLine &line) {
            if (fullWidth) return 35;
            if (line.sectionLabel) return largeText?28:24;
            return largeText?38:line.instruction?33:30;
        };
        auto sectionGap=[&](size_t i) {
            if (i==start || lines[i].continuation) return 0;
            const auto &line=lines[i],&previous=lines[i-1];
            if (previous.sectionLabel) return 0;
            if (line.paragraphStart || line.title || line.instruction!=previous.instruction) return 12;
            if (!previous.title && line.region!=previous.region) return 8;
            return 0;
        };
        int textHeight=0,requestedGap=0;
        for (size_t i=start;i<end;++i) {
            textHeight+=rowHeight(lines[i]);
            requestedGap+=sectionGap(i);
        }
        const int gapBudget=std::clamp(462-textHeight,0,requestedGap);
        int rowY=186,gap=0;
        for (size_t i=start;i<end;++i) {
            const auto &line=lines[i];
            gap+=sectionGap(i);
            const int y=rowY+(requestedGap?gapBudget*gap/requestedGap:0);
            const int height=rowHeight(line);
            rowY+=height;
            if (line.sectionLabel) {
                label(cardX+7,y+1,line.text.c_str(),line.color?line.color:muted,largeText?24:20);
                continue;
            }
            if (line.instruction) {
                lcd().fillRect(cardX,y,cardWidth,height,tintedPanel(accent,7));
                lcd().fillRect(cardX,y,3,height,accent);
                label(cardX+9,y+1,line.text.c_str(),bodyColor(line.receivedAt[0]),32);
                continue;
            }
            if (line.title) {
                if (!line.continuation)
                    lcd().fillRoundRect(cardX,y+(largeText?4:5),3,largeText?26:19,1,line.color?line.color:accent);
                label(cardX+9,y+3,line.text.c_str(),line.color?line.color:accent,largeText||fullWidth?32:24);
                continue;
            }
            if (line.eewColumns) {
                auto drawArea=[&](int x,const std::string &name,unsigned column) {
                    if (name.empty()) return;
                    const uint32_t markerColor=line.color?line.color:ink;
                    lcd().fillCircle(x+8,y+height/2,4,markerColor);
                    label(x+20,y+4,name.c_str(),bodyColor(line.receivedAt[column]),largeText?32:24);
                };
                drawArea(px+16,line.text,0);
                drawArea(px+182,line.right,1);
                drawArea(px+348,line.third,2);
                continue;
            }
            if (!line.right.empty()) {
                auto drawArea=[&](int x,const std::string &name,std::optional<uint32_t> receivedAt) {
                    const uint32_t markerColor=line.color?line.color:ink;
                    lcd().fillCircle(x+8,y+height/2,4,markerColor);
                    label(x+20,y+3,name.c_str(),bodyColor(receivedAt),largeText?32:24);
                };
                drawArea(px+16,line.text,line.receivedAt[0]);
                drawArea(px+270,line.right,line.receivedAt[1]);
                continue;
            }
            const uint32_t markerColor=line.color?line.color:ink;
            const bool bulleted=line.region || line.color;
            if (bulleted && !line.continuation) lcd().fillCircle(px+24,y+height/2,4,markerColor);
            const int x=bulleted?px+36:cardX+9;
            if (!line.text.empty())
                label(x,y+3,line.text.c_str(),bodyColor(line.receivedAt[0]),largeText||fullWidth?32:24);
            if (!line.stamp.empty() && !line.continuation) {
                lcd().setFont(&fonts::lgfxJapanGothic_24);
                const int stampX=cardX+cardWidth-lcd().textWidth(line.stamp.c_str());
                label(stampX,y+3,line.stamp.c_str(),muted,24);
            }
        }
        const unsigned currentPage=reportPageOffsets[selected]+page+1;
        const unsigned totalPages=reportPageOffsets.back();
        lcd().drawFastHLine(cardX,656,cardWidth,rule);
        lcd().drawFastHLine(cardX,656,std::max(1,int(cardWidth*currentPage/totalPages)),infoBlue);
        char stamp[24]="未同期";
        if (r.received) strftime(stamp,sizeof stamp,"%H:%M:%S",localtime(&r.received));
        if (demo)
            snprintf(s,sizeof s,"MT43:%u MT44:%u CRC OK",demoReports.mt43Frames,demoReports.mt44Frames);
        else
            snprintf(s,sizeof s,"J%02u  受信 %s",r.sv,stamp);
        label(px+16,668,s,muted,demo?14:largeText?24:20);
        snprintf(s,sizeof s,"%u / %u ページ",currentPage,totalPages);
        lcd().setFont(largeText?&fonts::lgfxJapanGothic_24:&fonts::lgfxJapanGothicP_20);
        const int pageWidth=lcd().textWidth(s)+16;
        const int pageX=cardX+cardWidth-pageWidth;
        lcd().fillRoundRect(pageX,664,pageWidth,28,7,buttonBg);
        centered(pageX,668,pageWidth,s,ink,largeText?24:20);
    }
}


constexpr int settingsCardLeftX=32,settingsCardRightX=648,settingsCardWidth=600,settingsCardHeight=156;
constexpr int settingsRowTopY=80,settingsRowMiddleY=256,settingsRowBottomY=432;
constexpr int settingsTopButtonY=134,settingsMiddleButtonY=310,settingsBottomButtonY=486;
constexpr int settingsButtonHeight=78,settingsPairLeftX=668,settingsPairRightX=958,settingsPairWidth=270;
constexpr int settingsDoneX=560,settingsDoneY=604,settingsDoneWidth=160,settingsDoneHeight=64;
constexpr int filterGridX=52,filterGridY=150,filterColumnStep=400,filterRowStep=66;
constexpr int filterTileWidth=376,filterTileHeight=58,filterActionY=88,filterActionHeight=48;
constexpr int filterDoneX=560,filterDoneY=606,filterDoneWidth=160,filterDoneHeight=64;

void drawSettings() {
    auto section=[&](int x,int y,int width,int height,const char *title) {
        lcd().fillRoundRect(x,y,width,height,14,panel);
        label(x+18,y+4,title,muted,22);
    };
    auto settingButton=[&](int x,int y,int width,int height,const char *text,
                           bool active=false,bool enabled=true) {
        const uint32_t textColor=enabled?(active?green:ink):muted;
        lcd().fillRoundRect(x,y,width,height,12,buttonBg);
        lcd().drawRoundRect(x,y,width,height,12,active?green:rule);
        centered(x,y+(height-20)/2,width,text,textColor,20);
    };
    label(42,26,filterSettingsMode?"種別設定":"設定",ink,28);
    if (!filterSettingsMode)
        settingButton(190,12,170,58,demo?"デモ終了":"デモ開始",demo);
    label(390,28,"変更は自動保存",muted,16);

    if (filterSettingsMode) {
        section(32,76,1216,510,"受信する情報");
        char summary[48];
        snprintf(summary,sizeof summary,"受信対象  %u / %u 種",
                 static_cast<unsigned>(__builtin_popcount(displayMask&allHazards)),
                 static_cast<unsigned>(std::size(filterOptions)));
        label(filterGridX,102,summary,green,20);
        settingButton(980,filterActionY,120,filterActionHeight,"全てオン");
        settingButton(1108,filterActionY,124,filterActionHeight,"全てオフ");

        unsigned visibleIndex=0;
        for (const auto &option:filterOptions) {
            const unsigned column=visibleIndex/6,row=visibleIndex%6;
            const int x=filterGridX+static_cast<int>(column)*filterColumnStep;
            const int y=filterGridY+static_cast<int>(row)*filterRowStep;
            const bool enabled=displayMask&(uint32_t{1}<<option.bit);
            lcd().fillRoundRect(x,y,filterTileWidth,filterTileHeight,12,buttonBg);
            lcd().drawRoundRect(x,y,filterTileWidth,filterTileHeight,12,enabled?green:rule);
            label(x+14,y+18,option.label,enabled?ink:muted,20);
            const int switchX=x+304,switchY=y+12;
            lcd().fillRoundRect(switchX,switchY,56,34,17,enabled?green:0x395267);
            lcd().fillCircle(switchX+(enabled?40:16),switchY+17,13,enabled?bg:ink);
            ++visibleIndex;
        }
        settingButton(filterDoneX,filterDoneY,filterDoneWidth,filterDoneHeight,"閉じる");
        return;
    }

    section(settingsCardLeftX,settingsRowTopY,settingsCardWidth,settingsCardHeight,"通知音");
    section(settingsCardRightX,settingsRowTopY,settingsCardWidth,settingsCardHeight,"警報音");
    section(settingsCardLeftX,settingsRowMiddleY,settingsCardWidth,settingsCardHeight,"地図・GNSS");
    section(settingsCardRightX,settingsRowMiddleY,settingsCardWidth,settingsCardHeight,"表示設定");
    section(settingsCardLeftX,settingsRowBottomY,settingsCardWidth,settingsCardHeight,"画面");
    section(settingsCardRightX,settingsRowBottomY,settingsCardWidth,settingsCardHeight,"自動切替・明るさ");

    const bool enabledUpdate=updateSound!=UpdateSound::Off;
    const char *updateTarget=updateSound==UpdateSound::Off?"通知 オフ":
                             updateSound==UpdateSound::Local?"対象 現在地":"対象 全て";
    settingButton(52,settingsTopButtonY,172,settingsButtonHeight,
                  updateTarget,enabledUpdate);
    settingButton(246,settingsTopButtonY,172,settingsButtonHeight,
                  updateVolumeLabels[updateLevel-1]);
    settingButton(440,settingsTopButtonY,172,settingsButtonHeight,
                  "更新音 試聴",false,enabledUpdate);

    settingButton(settingsPairLeftX,settingsTopButtonY,settingsPairWidth,settingsButtonHeight,
                  alarmLabels[alarmLevel],alarmLevel>0);
    settingButton(settingsPairRightX,settingsTopButtonY,settingsPairWidth,settingsButtonHeight,
                  "警報音 試聴",false,alarmLevel>0);

    settingButton(52,settingsMiddleButtonY,270,settingsButtonHeight,
                  includeRemoteIslands?"離島 含む":"離島 除く",includeRemoteIslands);
    settingButton(342,settingsMiddleButtonY,270,settingsButtonHeight,
                  gnssPortLabels[static_cast<unsigned>(gnssPortMode)]);
    settingButton(settingsPairLeftX,settingsMiddleButtonY,settingsPairWidth,settingsButtonHeight,
                  largeText?"文字 大きめ":"文字 標準",largeText);
    settingButton(settingsPairRightX,settingsMiddleButtonY,settingsPairWidth,settingsButtonHeight,
                  aquariumOnly?"水槽 オン":"水槽 オフ",aquariumOnly);
    char receiveSummary[48];
    snprintf(receiveSummary,sizeof receiveSummary,"受信対象 %u / %u 種",
             static_cast<unsigned>(__builtin_popcount(displayMask&allHazards)),
             static_cast<unsigned>(std::size(filterOptions)));
    centered(settingsPairRightX,settingsRowMiddleY+4,settingsPairWidth,receiveSummary,muted,16);

    const bool manual=dimming==Dimming::Manual;
    settingButton(52,settingsBottomButtonY,270,settingsButtonHeight,
                  manual?"調光 手動":"調光 時刻",manual);
    settingButton(342,settingsBottomButtonY,270,settingsButtonHeight,
                  powerSaveLabels[static_cast<unsigned>(powerSave)],powerSave!=PowerSaveMode::Off);

    char timer[36]="切替 オフ";
    if (intervals[intervalIndex]) snprintf(timer,sizeof timer,"切替 %u秒",intervals[intervalIndex]);
    settingButton(settingsPairLeftX,settingsBottomButtonY,settingsPairWidth,settingsButtonHeight,
                  timer,intervals[intervalIndex]!=0);
    char brightness[32];
    snprintf(brightness,sizeof brightness,"明るさ %u%%",activeBrightness);
    settingButton(settingsPairRightX,settingsBottomButtonY,settingsPairWidth,settingsButtonHeight,brightness);
    settingButton(settingsDoneX,settingsDoneY,settingsDoneWidth,settingsDoneHeight,"設定を閉じる");
}

void saveFilter() {
    displayMask&=allHazards;
    rx.setDisplayMask(displayMask);
    gnssDecodeWorker.setDisplayMask(displayMask);
    preferences.putUInt("display2",displayMask);
    markDirty(settingsMode?renderBody:renderAll);
}

void applyGnssPortMode() {
    gps.end();
    M5.Power.setExtOutput(probeGrove(),m5::ext_PA);
    if (gnssPortMode==GnssPortMode::GroveOnly) {
        usbVbusEnabled=false;
        M5.Power.setExtOutput(false,m5::ext_USB);
    } else {
        if (!usbHostStarted) {
            M5.Power.setExtOutput(false,m5::ext_USB);
            usbHostStarted=usbGps.begin(gpsProbeRates[0]);
            // Give the host task time to start before powering the root port.
            delay(500);
            if (usbHostStarted) usbHostStarted=usbGps.powerRootPort();
        }
        if (!usbVbusEnabled) usbVbusEnabled=M5.Power.setExtOutput(true,m5::ext_USB);
    }
    usbRecovery=UsbRecovery::Watching;
    gpsFix=false;
    mapFrameDirty=true;
    beginGpsProbe();
    markDirty(settingsMode?renderBody:renderAll);
}

void serviceUsbRecovery(uint32_t now) {
    static uint32_t lastPoll=0;
    static uint32_t pendingSince=0;
    static bool pending=false;
    if (gnssPortMode==GnssPortMode::GroveOnly) {
        pending=false;
        return;
    }
    if (!usbHostStarted || now-lastPoll<500) return;
    lastPoll=now;

    if (usbRecovery==UsbRecovery::PowerOff) {
        usbVbusEnabled=M5.Power.setExtOutput(true,m5::ext_USB);
        usbRecovery=UsbRecovery::Retried;
        return;
    }
    if (!usbVbusEnabled || usbRecovery==UsbRecovery::Retried) return;

    const bool silent=gpsReady && gnssPort==GnssPort::Usb &&
        now-lastByte>=gnssSilenceMs && !usbGps.available();
    if (silent) {
        if (M5.Power.setExtOutput(false,m5::ext_USB)) {
            usbVbusEnabled=false;
            usbRecovery=UsbRecovery::PowerOff;
#if defined(QZSS_ENABLE_VERBOSE_SERIAL_LOGS)
            Serial.println("[qzss] USB GNSS silent; cycling USB-A power");
#endif
        }
        beginGpsProbe();
        pending=false;
        return;
    }

    const bool enumerating=usbGps.deviceCount()>0 && !usbGps.hasConfiguredDevice();
    if (!enumerating) {
        pending=false;
        return;
    }
    if (!pending) {
        pending=true;
        pendingSince=now;
        return;
    }
    if (now-pendingSince>=4000) {
        usbVbusEnabled=!M5.Power.setExtOutput(false,m5::ext_USB);
        usbRecovery=usbVbusEnabled?UsbRecovery::Retried:UsbRecovery::PowerOff;
    }
}
} // namespace

void setup() {
    auto cfg = M5.config();
    cfg.external_display_value=0;
    // The selected GNSS mode enables only the required external rails.
    cfg.output_power=false;
    M5.begin(cfg);
    Serial.begin(115200);
    if (!rx.setCapacity(128)) {
#if defined(QZSS_ENABLE_VERBOSE_SERIAL_LOGS)
        Serial.println("[qzss] history allocation failed; using 32 entries");
#endif
    }
    preferences.begin("qzss-dcr",false);
    const auto portMode=preferences.getUChar("gnssPort",0);
    if (portMode<std::size(gnssPortLabels)) gnssPortMode=static_cast<GnssPortMode>(portMode);
    const auto savedPowerSave=preferences.getUChar("powerSave",static_cast<uint8_t>(powerSave));
    if (savedPowerSave<std::size(powerSaveLabels)) powerSave=static_cast<PowerSaveMode>(savedPowerSave);
    setenv("TZ","JST-9",1);
    tzset();
    if (lcd().width()<lcd().height()) lcd().setRotation(1);
    canvas.setPsram(true);
    canvas.setColorDepth(16);
    if (canvas.createSprite(1280,720)) surface=&canvas;
    mapBackground.setPsram(true);
    mapBackground.setColorDepth(16);
    mapBackgroundAvailable=mapBackground.createSprite(700,638)!=nullptr;
    mapFrame.setPsram(true);
    mapFrame.setColorDepth(16);
    mapFrameAvailable=mapFrame.createSprite(1280,720)!=nullptr;
    municipalLayer.setPsram(true);
    municipalLayer.setColorDepth(16);
    municipalLayerAvailable=municipalLayer.createSprite(700,638)!=nullptr;
    lcd().setTextWrap(false);
    gps.setRxBufferSize(8192);
    applyGnssPortMode();
    const auto savedSound=preferences.getUChar("updateSound",static_cast<uint8_t>(updateSound));
    if (savedSound<std::size(updateLabels)) updateSound=static_cast<UpdateSound>(savedSound);
    alarmLevel=preferences.getUChar("alarm",2);
    if (alarmLevel>=std::size(soundVolumes)) alarmLevel=2;
    updateLevel=preferences.getUChar("updateLevel",1);
    if (!updateLevel || updateLevel>=std::size(soundVolumes)) updateLevel=1;
    manualBrightness=preferences.getUChar("brightness",80);
    if (!manualBrightness || manualBrightness>100 || manualBrightness%20) manualBrightness=80;
    const auto mode=preferences.getUChar("dimming",preferences.getBool("autoBright",false)?1:0);
    // Mode 2 was camera dimming. Keep automatic dimming via the clock.
    if (mode==1 || mode==2) dimming=Dimming::Clock;
    applyBrightness();
    includeRemoteIslands=preferences.getBool("mapIslands",false);
    largeText=preferences.getBool("largeText",false);
    aquariumOnly=preferences.getBool("aquariumOnly",false);
    displayMask=preferences.getUInt("display2",allHazards)&allHazards;
    rx.setDisplayMask(displayMask);
    if (gnssDecodeWorker.start(displayMask)) {
#if defined(QZSS_ENABLE_VERBOSE_SERIAL_LOGS)
        Serial.println("[qzss] GNSS decoder task started on separate P4 core");
#endif
    } else {
#if defined(QZSS_ENABLE_VERBOSE_SERIAL_LOGS)
        Serial.println("[qzss] decode worker unavailable; using loop decoder");
#endif
    }
    intervalIndex=preferences.getUChar("rotation",3);
    if (intervalIndex>=std::size(intervals)) intervalIndex=3;
    lastScreenActivity=millis();
}

void loop() {
    const uint32_t statsNow=millis();
    if (gnssDecodeWorker.running() && statsNow-lastReceiverStatsSync>=100) {
        applyReceiverStats();
        lastReceiverStatsSync=statsNow;
    }
    serviceUsbRecovery(millis());
    if (gpsFix && millis()-lastFix>=fixTimeout) {
        gpsFix=false;
        mapFrameDirty=true;
        markDirty(renderStatus|renderMap);
    }
    M5.update();
    auto touch=M5.Touch.getDetail();
    const int dx=touch.distanceX(),dy=touch.distanceY();
    const bool wakeTouch=screenBlank() && touch.wasPressed();
    if (touch.isPressed()) wakeDisplay(millis());
    if (wakeTouch) {
        tapActionPendingRelease=true;
        tapSoundPending=true;
    }
    const bool dashboard=!settingsMode && !wakeTouch && !rawFrameOverlay;
    const bool fullWidthBody=isNankaiGroup(selected);
    const bool aquariumPanelVisible=!screenBlank() && !batteryDischarging && !settingsMode && !demo &&
        !receiverDetails && !rawFrameOverlay && (aquariumOnly || view().groupCount()==0);
    const bool swipeArea=dashboard && !receiverDetails && !rawFrameOverlay &&
        touch.base_x>=16 && touch.base_x<(fullWidthBody?1264:550) &&
        touch.base_y>=66 && touch.base_y<704;
    const uint32_t touchNow=millis();
    if (aquariumPanelVisible && touch.wasPressed() && touch.y>=66 && touch.y<720) {
        tapSoundPending=true;
        tapActionPendingRelease=true;
        cycleAquariumBackground();
    }
    if (touch.wasPressed() && swipeArea && !aquariumPanelVisible) {
        rawPressStarted=touchNow;
        rawPressTracking=true;
    }
    if (touch.wasReleased()) rawPressTracking=false;
    if (rawPressTracking && touch.isPressed()) {
        if (abs(dx)>touchTapSlop || abs(dy)>touchTapSlop) rawPressTracking=false;
        else if (touchNow-rawPressStarted>=5000 && view().groupCount()) {
            rawPressTracking=false;
            openRawFrameOverlay();
            tapActionPendingRelease=true;
        }
    }
    if (dashboard && touch.isPressed()) lastTurn=millis();
    if (dashboard && !receiverDetails && !fullWidthBody && !aquariumPanelVisible && touch.wasPressed() &&
        touch.y>=74 && touch.y<696 && touch.x>=572 && touch.x<1256) {
        tapSoundPending=true;
        toggleMapZoom(touch.x,touch.y);
        tapActionPendingRelease=true;
    }
    if (dashboard && !receiverDetails && touch.wasPressed() &&
        touch.y>=4 && touch.y<62 && touch.x>=1158 && touch.x<1272) {
        tapSoundPending=true;
        settingsMode=true;
        filterSettingsMode=false;
        tapActionPendingRelease=true;
        markDirty();
    }
    if (tapActionPendingRelease && touch.wasReleased()) {
        tapActionPendingRelease=false;
    } else if (swipeArea && touch.wasReleased() &&
        (abs(dx)>=touchSwipeThreshold || abs(dy)>=touchSwipeThreshold)) {
        if (abs(dx)*2>=abs(dy)*3) navigate(dx<0?Move::nextPage:Move::previousPage);
    } else if (!tapActionPendingRelease &&
               ((touch.wasPressed() && !swipeArea) ||
                (touch.wasReleased() && (!swipeArea || (abs(dx)<=touchTapSlop && abs(dy)<=touchTapSlop))))) {
        if (touch.wasReleased()) {
            touch.x=touch.base_x;
            touch.y=touch.base_y;
        }
        tapSoundPending=true;
        if (rawFrameOverlay) {
            rawFrameOverlay=false;
            markDirty(renderDetails);
        } else if (receiverDetails) {
            receiverDetails=false;
            markDirty(renderDetails);
        } else if (settingsMode) {
            if (!filterSettingsMode && touch.y>=12 && touch.y<70 &&
                touch.x>=190 && touch.x<360) {
                if (!demo) {
                    if (pageCountSource==&demoReports) pageCountsDirty=true;
                    demoReports.load();
                    demoReports.setDisplayMask(displayMask);
                }
                refreshLive(false);
                demo=!demo;
                settingsMode=false;
                filterSettingsMode=false;
                selectReport(0);
            } else if (filterSettingsMode) {
                if (touch.y>=filterActionY && touch.y<filterActionY+filterActionHeight &&
                    touch.x>=980 && touch.x<1100) {
                    displayMask|=allHazards;
                    saveFilter();
                } else if (touch.y>=filterActionY && touch.y<filterActionY+filterActionHeight &&
                           touch.x>=1108 && touch.x<1232) {
                    displayMask&=~allHazards;
                    saveFilter();
                } else if (touch.y>=filterGridY && touch.y<filterGridY+filterRowStep*6 &&
                           touch.x>=filterGridX && touch.x<filterGridX+filterColumnStep*3) {
                    const int column=(touch.x-filterGridX)/filterColumnStep;
                    const int row=(touch.y-filterGridY)/filterRowStep;
                    const int cellX=filterGridX+column*filterColumnStep;
                    const int cellY=filterGridY+row*filterRowStep;
                    const unsigned index=static_cast<unsigned>(column*6+row);
                    if (column<3 && row<6 && index<std::size(filterOptions) &&
                        touch.x<cellX+filterTileWidth && touch.y<cellY+filterTileHeight) {
                        displayMask^=uint32_t{1}<<filterOptions[index].bit;
                        saveFilter();
                    }
                } else if (touch.y>=filterDoneY && touch.y<filterDoneY+filterDoneHeight &&
                           touch.x>=filterDoneX && touch.x<filterDoneX+filterDoneWidth) {
                    filterSettingsMode=false;
                    settingsMode=false;
                    if (demo) {
                        if (pageCountSource==&demoReports) pageCountsDirty=true;
                        demoReports.load();
                        demoReports.setDisplayMask(displayMask);
                        selectReport(0);
                    } else if (!aquariumModeActive()) {
                        refreshLive(false);
                    }
                }
            } else if (touch.y>=settingsTopButtonY && touch.y<settingsTopButtonY+settingsButtonHeight &&
                       touch.x>=52 && touch.x<224) {
                const auto mode=(static_cast<unsigned>(updateSound)+1)%std::size(updateLabels);
                updateSound=static_cast<UpdateSound>(mode);
                preferences.putUChar("updateSound",mode);
            } else if (touch.y>=settingsTopButtonY && touch.y<settingsTopButtonY+settingsButtonHeight &&
                       touch.x>=246 && touch.x<418) {
                updateLevel=updateLevel%std::size(updateVolumeLabels)+1;
                preferences.putUChar("updateLevel",updateLevel);
            } else if (touch.y>=settingsTopButtonY && touch.y<settingsTopButtonY+settingsButtonHeight &&
                       touch.x>=440 && touch.x<612) {
                if (updateSound!=UpdateSound::Off) playUpdateSound();
            } else if (touch.y>=settingsTopButtonY && touch.y<settingsTopButtonY+settingsButtonHeight &&
                       touch.x>=settingsPairLeftX && touch.x<settingsPairLeftX+settingsPairWidth) {
                alarmLevel=(alarmLevel+1)%std::size(soundVolumes);
                preferences.putUChar("alarm",alarmLevel);
                if (playingSound==PlayingSound::Alarm) {
                    playingSound=PlayingSound::None;
                    soundStepDelay=0;
                    M5.Speaker.stop(0);
                }
            } else if (touch.y>=settingsTopButtonY && touch.y<settingsTopButtonY+settingsButtonHeight &&
                       touch.x>=settingsPairRightX && touch.x<settingsPairRightX+settingsPairWidth) {
                startAlarm();
            } else if (touch.y>=settingsMiddleButtonY && touch.y<settingsMiddleButtonY+settingsButtonHeight &&
                       touch.x>=52 && touch.x<322) {
                includeRemoteIslands=!includeRemoteIslands;
                preferences.putBool("mapIslands",includeRemoteIslands);
                mapFrameDirty=true;
            } else if (touch.y>=settingsMiddleButtonY && touch.y<settingsMiddleButtonY+settingsButtonHeight &&
                       touch.x>=342 && touch.x<612) {
                gnssPortMode=static_cast<GnssPortMode>((static_cast<unsigned>(gnssPortMode)+1)%std::size(gnssPortLabels));
                preferences.putUChar("gnssPort",static_cast<uint8_t>(gnssPortMode));
                applyGnssPortMode();
            } else if (touch.y>=settingsMiddleButtonY && touch.y<settingsMiddleButtonY+settingsButtonHeight &&
                       touch.x>=settingsPairLeftX && touch.x<settingsPairLeftX+settingsPairWidth) {
                largeText=!largeText;
                preferences.putBool("largeText",largeText);
                pageCounts.clear();
                pageCountSource=nullptr;
                pageCountsDirty=true;
                selectReport(selected);
            } else if (touch.y>=settingsMiddleButtonY && touch.y<settingsMiddleButtonY+settingsButtonHeight &&
                       touch.x>=settingsPairRightX && touch.x<settingsPairRightX+settingsPairWidth) {
                aquariumOnly=!aquariumOnly;
                preferences.putBool("aquariumOnly",aquariumOnly);
            } else if (touch.y>=settingsBottomButtonY && touch.y<settingsBottomButtonY+settingsButtonHeight &&
                       touch.x>=52 && touch.x<322) {
                setDimming(dimming==Dimming::Manual?Dimming::Clock:Dimming::Manual);
            } else if (touch.y>=settingsBottomButtonY && touch.y<settingsBottomButtonY+settingsButtonHeight &&
                       touch.x>=342 && touch.x<612) {
                powerSave=static_cast<PowerSaveMode>((static_cast<unsigned>(powerSave)+1)%std::size(powerSaveLabels));
                preferences.putUChar("powerSave",static_cast<uint8_t>(powerSave));
                wakeDisplay(millis());
            } else if (touch.y>=settingsBottomButtonY && touch.y<settingsBottomButtonY+settingsButtonHeight &&
                       touch.x>=settingsPairLeftX && touch.x<settingsPairLeftX+settingsPairWidth) {
                intervalIndex=(intervalIndex+1)%std::size(intervals);
                preferences.putUChar("rotation",intervalIndex);
            } else if (touch.y>=settingsBottomButtonY && touch.y<settingsBottomButtonY+settingsButtonHeight &&
                       touch.x>=settingsPairRightX && touch.x<settingsPairRightX+settingsPairWidth) {
                manualBrightness=(activeBrightness/20%5+1)*20;
                preferences.putUChar("brightness",manualBrightness);
                setDimming(Dimming::Manual);
            } else if (touch.y>=settingsDoneY && touch.y<settingsDoneY+settingsDoneHeight &&
                       touch.x>=settingsDoneX && touch.x<settingsDoneX+settingsDoneWidth) {
                filterSettingsMode=false;
                settingsMode=false;
                if (!aquariumModeActive() || demo) refreshLive(!demo);
            }
            markDirty(settingsMode?renderBody:renderAll);
        } else if (demo && touch.y<62 && touch.x>=930 && touch.x<1046) {
            demo=false;
            refreshLive(false);
            selectReport(0);
            markDirty();
        } else if (!demo && touch.y<62 && touch.x>=930 && touch.x<1046) {
            receiverDetails=true;
            markDirty(renderDetails);
        } else if (touch.y<62 && touch.x>=1050 && touch.x<1162) {
            settingsMode=true;
            filterSettingsMode=true;
            markDirty();
        } else if (touch.y<62 && touch.x>=1162) {
            settingsMode=true;
            filterSettingsMode=false;
            markDirty();
        } else if (touch.y>=62 && (fullWidthBody || touch.x<564)) {
            advanceReport();
        }
        if (touch.wasPressed()) tapActionPendingRelease=true;
    }
    bool liveRefreshPending=false,focusLiveRefresh=false;
    auto acceptReport=[&](const Report &incoming,uint32_t receivedAt) {
#if defined(QZSS_ENABLE_VERBOSE_SERIAL_LOGS)
        Serial.printf("[qzss] report hazard=%u bytes=%u\n",incoming.hazard,
                      static_cast<unsigned>(incoming.text.size()));
#endif
        if (incoming.dcx && incoming.dcxCleared) {
            const bool fixed=gpsFix && millis()-lastFix<fixTimeout;
            if (updateSound!=UpdateSound::Off &&
                (updateSound!=UpdateSound::Local || (fixed && localTarget(incoming)))) playUpdateSound();
        } else soundNewReport(incoming);
        if (live.add(incoming,receivedAt,rx)) {
            liveRefreshPending=true;
            focusLiveRefresh|=ReportList::enabled(displayMask,incoming);
        }
    };
    if (gpsReady && millis()-lastByte>=gnssSilenceMs && !gnssStream().available()) {
        // Give USB recovery its timed poll before discarding the active port.
        if (gnssPort!=GnssPort::Usb || usbRecovery==UsbRecovery::Retried)
            beginGpsProbe();
    }
    if (gpsProbeActive) serviceGpsProbe();
    Stream &input=gnssStream();
    const auto receiveStart=micros();
    for (unsigned bytes=0;gpsReady && bytes<512 && input.available();++bytes) {
        if (bytes && bytes%32==0 && micros()-receiveStart>=2500) break;
        int b=input.read();
        if (b<0) break;
        seen=true;
        lastByte=millis();
        const bool hadFix=gpsFix;
        clockByte(b);
        if (gpsFix!=hadFix) {
            mapFrameDirty=true;
            markDirty(renderStatus|renderMap);
        }
        if (gnssDecodeWorker.running()) {
            gnssDecodeWorker.submit(static_cast<uint8_t>(b),gnssModule,lastByte);
        } else {
            bool newReport=rx.feed(b,lastByte);
            if (gnssModule==GnssModule::UbloxM10 || gnssModule==GnssModule::Ag3335) {
                uint8_t frame[32],satelliteId=0;
                const auto model=gnssModule==GnssModule::UbloxM10?
                    GnssDcrInput::Model::UbloxM10:GnssDcrInput::Model::Ag3335;
                if (fallbackDcrParser.feed(static_cast<uint8_t>(b),model,frame,satelliteId)) {
                    ++binaryDcrFrames;
                    lastBinaryDcr=lastByte;
                    newReport=rx.feedFrame(frame,satelliteId,lastByte)||newReport;
                }
            }
            if (newReport) acceptReport(rx.at(0),lastByte);
        }
    }
    if (gnssDecodeWorker.running()) gnssDecodeWorker.flush();
    if (gnssDecodeWorker.running()) {
        GnssDecodeWorker::Event event{};
        while (gnssDecodeWorker.poll(event)) {
            if (event.kind==GnssDecodeWorker::EventKind::Repeat) {
                rx.importRepeat(event.id,event.repeats);
                continue;
            }
            const uint32_t receivedAt=event.report.started;
            const bool imported=rx.importDecoded(std::move(event.report));
            if (imported) {
                applyReceiverStats();
                lastReceiverStatsSync=millis();
                acceptReport(rx.at(0),receivedAt);
            }
        }
    }
    if (liveRefreshPending && !aquariumModeActive()) refreshLive(focusLiveRefresh);
    if (mapFrameReady && !settingsMode && !isNankaiGroup(selected)) {
        bool moved=mapFrameGpsValid!=gpsFix;
        if (gpsFix && mapFrameGpsValid) {
            int x,y,oldX,oldY;
            mapPoint(gpsLatitude,gpsLongitude,x,y);
            mapPoint(mapFrameGpsLatitude,mapFrameGpsLongitude,oldX,oldY);
            moved=x!=oldX || y!=oldY;
            if (!mapZoomed && moved) {
                // Refit before GPS leaves the padded map or when the viewport
                // follows a moving position. Reuse the map for small movements.
                int fitX,fitY;
                mapPoint(mapFitGpsLatitude,mapFitGpsLongitude,fitX,fitY);
                const bool outOfBounds=x<44+mapShiftX || x>=688+mapShiftX || y<94 || y>=676;
                mapFrameDirty|=outOfBounds || (viewportFollowsGps &&
                    (std::abs(x-fitX)>=8 || std::abs(y-fitY)>=8));
            }
        }
        if (moved)
            markDirty(mapFrameDirty || !mapFrameAvailable?renderMap:renderMarker);
    }
    uint32_t now=millis();
    serviceSounds(now);
    serviceDisplayPower(now);
    if (!settingsMode && !screenBlank() && reportTintRemaining &&
        now-reportDrawnAt>=reportTintRemaining) {
        markDirty(renderBody);
    }
    if (now-lastExpiry>=1000) {
        lastExpiry=now;
        if (dimming==Dimming::Clock) applyBrightness();
        if (live.expire(now) && !aquariumModeActive()) refreshLive(false);
    }
    const unsigned seconds=intervals[intervalIndex];
    const uint32_t rotationDelay=seconds*1000u*(largeText?2u:1u);
    if (!screenBlank() && !settingsMode && !rawFrameOverlay && (!aquariumModeActive() || demo) &&
        view().count && seconds && now-lastTurn>=rotationDelay) {
        if ((page+1)*pageRows()<lines.size()) {
            showReportPage(page+1);
        }
        else {
            const unsigned groups=view().groupCount();
            unsigned next=(selected+1)%groups;
            if (!view().at(0).training && view().groupMember(next,0).training) next=0;
            if (next!=selected || page) selectReport(next);
        }
        lastTurn=now;
    }
    if (gnssModule==GnssModule::At6668 && (!rx.qsm || now-rx.lastQsm>15000) && now-lastConfig>15000) configure();
    const bool aquariumIdle=!batteryDischarging && !settingsMode && !demo &&
        !receiverDetails && !rawFrameOverlay && (aquariumOnly || view().groupCount()==0);
    constexpr uint32_t aquariumBackgroundInterval=10u*60u*1000u;
    static uint32_t aquariumBackgroundSince=0;
    if (!aquariumIdle || screenBlank()) aquariumBackgroundSince=0;
    else if (!aquariumBackgroundSince) aquariumBackgroundSince=now;
    else if (now-aquariumBackgroundSince>=aquariumBackgroundInterval) {
        if (cycleAquariumBackground()) markDirty(renderAll);
        aquariumBackgroundSince=now;
    }
    static bool aquariumWasIdle=false;
    if (aquariumWasIdle!=aquariumIdle) {
        markDirty(renderAll);
        invalidateAquariumDisplay();
    }
    aquariumWasIdle=aquariumIdle;
    auto pushRegion=[](int x,int y,int width,int height) {
        M5.Display.setClipRect(x,y,width,height);
        canvas.pushSprite(&M5.Display,0,0);
        M5.Display.clearClipRect();
    };
    if (dirty && !screenBlank()) {
        const bool full=surface!=&canvas || dirtyRegions==renderAll;
        const bool fullWidth=isNankaiGroup(selected);
        const bool detailsOverlay=receiverDetails || rawFrameOverlay;
        const bool aquariumCoversBody=aquariumModeActive() && !settingsMode && !demo && !detailsOverlay;
        const bool restoreDetails=(dirtyRegions&renderDetails) && !detailsOverlay;
        const bool redrawStatus=full || (dirtyRegions&renderStatus);
        const bool redrawBody=!aquariumCoversBody && (full || restoreDetails || (dirtyRegions&renderBody));
        const bool redrawMap=!aquariumCoversBody && !fullWidth && (full || restoreDetails || (dirtyRegions&renderMap) ||
            (detailsOverlay && (dirtyRegions&renderMarker)));
        const bool redrawDetails=detailsOverlay &&
            (full || (dirtyRegions&renderDetails) || redrawBody || redrawMap);
        MarkerRegion marker{0,0,0,0};
        if (full) lcd().fillScreen(bg);
        bool settingsDrawnDirect=false;
        if (settingsMode) {
            if (full) drawSettings();
            else {
                auto *destination=surface;
                surface=&M5.Display;
                drawSettings();
                surface=destination;
                settingsDrawnDirect=true;
            }
        }
        else {
            if (redrawStatus) {
                lcd().fillRect(0,0,1280,66,bg);
                statusBar(now);
                lastClockCheck=now;
                lastStatusUpdate=now;
            }
            if (redrawMap) drawMapPanel();
            else if (!aquariumCoversBody && !fullWidth && mapFrameAvailable && (dirtyRegions&renderMarker))
                marker=redrawMapMarker();
            if (redrawBody) drawReport();
            if (redrawDetails) {
                if (receiverDetails) drawReceiverDetails(now);
                else drawRawFrameOverlay();
            }
        }
        if (surface==&canvas && !settingsDrawnDirect) {
            if (full) canvas.pushSprite(0,0);
            else {
                if (redrawStatus) pushRegion(0,0,1280,66);
                if (redrawBody) pushRegion(16,66,fullWidth?1248:mapPanelX-16,638);
                if (redrawMap) pushRegion(mapPanelX,mapPanelY,mapPanelWidth,mapPanelHeight);
                else if (marker.w>0 && marker.h>0) pushRegion(marker.x,marker.y,marker.w,marker.h);
                if (redrawDetails) {
                    if (receiverDetails && largeText) pushRegion(48,76,1184,592);
                    else pushRegion(186,112,908,496);
                }
            }
        }
        if (restoreBacklightAfterDraw) {
            restoreBacklightAfterDraw=false;
            applyBrightness();
        }
        static bool firstFrame=true;
        if (firstFrame) {
#if defined(QZSS_ENABLE_VERBOSE_SERIAL_LOGS)
            Serial.println("[qzss] dashboard ready");
#endif
            firstFrame=false;
        }
        dirty=false;
        dirtyRegions=0;
    }
    if (aquariumIdle && !screenBlank()) drawAquariumIdle();
    // Map and body redraws can happen more often than once a second. The clock
    // must still reach the display even if neither redraw includes the header.
    const uint32_t afterDraw=millis();
    if (!screenBlank() && !settingsMode && !receiverDetails && !rawFrameOverlay &&
        (!aquariumModeActive() || demo))
        drawHeadingMarquee(afterDraw,true);
    if (!screenBlank() && !settingsMode && afterDraw-lastClockCheck>=100) {
        lastClockCheck=afterDraw;
        if (drawStatusClock(false) && surface==&canvas)
            pushRegion(statusClockX(),12,96,40);
    }
    if (!screenBlank() && !settingsMode && afterDraw-lastStatusUpdate>=1000) {
        lastStatusUpdate=afterDraw;
        if (!demo) {
            auto *destination=surface;
            surface=&M5.Display;
            drawReceiverStatus(afterDraw,false);
            drawBatteryStatus(false);
            surface=destination;
        }
        if (receiverDetails) drawReceiverDetailsValues(afterDraw);
    }
    delay(gpsReady && input.available()?1:4);
}
