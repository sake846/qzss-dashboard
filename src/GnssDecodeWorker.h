#pragma once

#include <cstdint>
#include "Receiver.h"

enum class GnssModule : uint8_t { Generic, At6668, UbloxM10, Ag3335 };

class GnssDecodeWorker {
public:
    enum class EventKind : uint8_t { Report, Repeat };

    struct Event {
        EventKind kind=EventKind::Report;
        uint64_t id=0;
        unsigned repeats=0;
        Report report{};
    };

    struct Stats {
        unsigned qsm=0,valid=0,mt43=0,mt44=0,badNmea=0,badFrame=0,failed=0,sv=0,mt=0;
        uint32_t lastValid=0,lastQsm=0,lastMt43=0,lastMt44=0,binaryFrames=0,lastBinary=0;
    };

    GnssDecodeWorker()=default;
    GnssDecodeWorker(const GnssDecodeWorker &)=delete;
    GnssDecodeWorker &operator=(const GnssDecodeWorker &)=delete;

    bool start(uint32_t displayMask);
    void resetInput();
    bool submit(uint8_t value,GnssModule module,uint32_t received);
    bool flush();
    void setDisplayMask(uint32_t mask);
    bool poll(Event &event);
    Stats stats() const;
    bool running() const;

private:
    static constexpr uint8_t inputBatchCapacity=32;
    struct State;
    State *state_=nullptr;
    uint8_t pendingValues_[inputBatchCapacity]{};
    uint32_t pendingReceived_[inputBatchCapacity]{};
    uint16_t pendingGeneration_=0;
    uint8_t pendingCount_=0;
    GnssModule pendingModule_=GnssModule::Generic;

    static void taskEntry(void *argument);
    static void run(State *state);
    static void publishStats(State *state,unsigned binaryFrames,uint32_t lastBinary);
    static void publishResult(State *state);
    bool flushInput();
};
