#include "GnssDecodeWorker.h"

#include <atomic>
#include <cstring>
#include <new>
#include <utility>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "GnssDcrInput.h"

struct GnssDecodeWorker::State {
    struct InputBatch {
        uint32_t received[inputBatchCapacity];
        uint8_t values[inputBatchCapacity];
        GnssModule module;
        uint16_t generation;
        uint8_t count;
    };
    struct QueuedEvent {
        EventKind kind;
        uint64_t id;
        unsigned repeats;
        Report *report;
    };

    explicit State(uint32_t mask):decoder(),displayMask(mask) {}

    QueueHandle_t inputQueue=nullptr;
    QueueHandle_t eventQueue=nullptr;
    Receiver decoder;
    std::atomic<uint32_t> displayMask;
    std::atomic<bool> inputOverflow{false};
    portMUX_TYPE statsMux=portMUX_INITIALIZER_UNLOCKED;
    Stats publishedStats{};
    uint16_t generation=0;
    bool started=false;
};

bool GnssDecodeWorker::start(uint32_t displayMask) {
    if (state_) return state_->started;
    try {
        state_=new State(displayMask);
    } catch (const std::bad_alloc &) {
        return false;
    }
    state_->inputQueue=xQueueCreate(64,sizeof(State::InputBatch));
    state_->eventQueue=xQueueCreate(12,sizeof(State::QueuedEvent));
    if (!state_->inputQueue || !state_->eventQueue) {
        if (state_->inputQueue) vQueueDelete(state_->inputQueue);
        if (state_->eventQueue) vQueueDelete(state_->eventQueue);
        delete state_;
        state_=nullptr;
        return false;
    }
    state_->decoder.setDisplayMask(displayMask);
    const BaseType_t workerCore=xPortGetCoreID()==0?1:0;
    if (xTaskCreatePinnedToCore(taskEntry,"gnssDecode",16384,state_,1,nullptr,workerCore)!=pdPASS) {
        vQueueDelete(state_->inputQueue);
        vQueueDelete(state_->eventQueue);
        delete state_;
        state_=nullptr;
        return false;
    }
    state_->started=true;
    return true;
}

void GnssDecodeWorker::resetInput() {
    if (!state_) return;
    ++state_->generation;
    xQueueReset(state_->inputQueue);
    state_->inputOverflow.store(false,std::memory_order_relaxed);
    pendingCount_=0;
}

bool GnssDecodeWorker::submit(uint8_t value,GnssModule module,uint32_t received) {
    if (!running()) return false;
    if (pendingCount_ && (module!=pendingModule_ || pendingGeneration_!=state_->generation) && !flushInput())
        return false;
    if (!pendingCount_) {
        pendingModule_=module;
        pendingGeneration_=state_->generation;
    }
    pendingValues_[pendingCount_]=value;
    pendingReceived_[pendingCount_]=received;
    if (++pendingCount_==inputBatchCapacity) return flushInput();
    return true;
}

bool GnssDecodeWorker::flushInput() {
    if (!pendingCount_) return true;
    State::InputBatch batch{};
    batch.module=pendingModule_;
    batch.generation=pendingGeneration_;
    batch.count=pendingCount_;
    std::memcpy(batch.values,pendingValues_,pendingCount_);
    std::memcpy(batch.received,pendingReceived_,pendingCount_*sizeof(pendingReceived_[0]));
    pendingCount_=0;
    if (xQueueSend(state_->inputQueue,&batch,0)==pdPASS) return true;
    state_->inputOverflow.store(true,std::memory_order_relaxed);
    return false;
}

bool GnssDecodeWorker::flush() {
    return running() && flushInput();
}

void GnssDecodeWorker::setDisplayMask(uint32_t mask) {
    if (state_) state_->displayMask.store(mask,std::memory_order_relaxed);
}

bool GnssDecodeWorker::poll(Event &event) {
    if (!running()) return false;
    State::QueuedEvent queued{};
    if (xQueueReceive(state_->eventQueue,&queued,0)!=pdPASS) return false;
    event=Event{};
    event.kind=queued.kind;
    event.id=queued.id;
    event.repeats=queued.repeats;
    if (queued.report) {
        event.report=std::move(*queued.report);
        delete queued.report;
    }
    return true;
}

GnssDecodeWorker::Stats GnssDecodeWorker::stats() const {
    if (!state_) return {};
    Stats result;
    portENTER_CRITICAL(&state_->statsMux);
    result=state_->publishedStats;
    portEXIT_CRITICAL(&state_->statsMux);
    return result;
}

bool GnssDecodeWorker::running() const {
    return state_ && state_->started;
}

void GnssDecodeWorker::taskEntry(void *argument) {
    run(static_cast<State *>(argument));
}

void GnssDecodeWorker::run(State *state) {
    GnssDcrInput::Parser binaryParser;
    uint16_t generation=0;
    unsigned binaryFrames=0;
    uint32_t lastBinary=0,lastStatsPublish=0;
    State::InputBatch batch{};
    for (;;) {
        if (xQueueReceive(state->inputQueue,&batch,portMAX_DELAY)!=pdPASS) continue;
        if (batch.generation!=generation || state->inputOverflow.exchange(false,std::memory_order_relaxed)) {
            state->decoder.resetInput();
            binaryParser.reset();
            generation=batch.generation;
        }
        const uint32_t mask=state->displayMask.load(std::memory_order_relaxed);
        if (state->decoder.displayMask!=mask) state->decoder.setDisplayMask(mask);

        bool statsChanged=false;
        for (uint8_t i=0;i<batch.count;++i) {
            const uint32_t received=batch.received[i];
            uint32_t serial=state->decoder.processedFrameSerial();
            state->decoder.feed(batch.values[i],received);
            if (state->decoder.processedFrameSerial()!=serial) {
                publishResult(state);
                statsChanged=true;
            }

            if (batch.module==GnssModule::UbloxM10 || batch.module==GnssModule::Ag3335) {
                uint8_t frame[32],satelliteId=0;
                const auto model=batch.module==GnssModule::UbloxM10?
                    GnssDcrInput::Model::UbloxM10:GnssDcrInput::Model::Ag3335;
                if (binaryParser.feed(batch.values[i],model,frame,satelliteId)) {
                    ++binaryFrames;
                    lastBinary=received;
                    serial=state->decoder.processedFrameSerial();
                    state->decoder.feedFrame(frame,satelliteId,received);
                    if (state->decoder.processedFrameSerial()!=serial) {
                        publishResult(state);
                        statsChanged=true;
                    }
                }
            }
        }
        const uint32_t lastReceived=batch.received[batch.count-1];
        if (statsChanged || lastReceived-lastStatsPublish>=100) {
            publishStats(state,binaryFrames,lastBinary);
            lastStatsPublish=lastReceived;
        }
    }
}

void GnssDecodeWorker::publishStats(State *state,unsigned binaryFrames,uint32_t lastBinary) {
    const Stats snapshot={state->decoder.qsm,state->decoder.valid,state->decoder.mt43,state->decoder.mt44,
        state->decoder.badNmea,state->decoder.badFrame,state->decoder.failed,state->decoder.sv,state->decoder.mt,
        state->decoder.lastValid,state->decoder.lastQsm,state->decoder.lastMt43,state->decoder.lastMt44,
        binaryFrames,lastBinary};
    portENTER_CRITICAL(&state->statsMux);
    state->publishedStats=snapshot;
    portEXIT_CRITICAL(&state->statsMux);
}

void GnssDecodeWorker::publishResult(State *state) {
    State::QueuedEvent event{};
    if (state->decoder.processedFrameAccepted()) {
        event.kind=EventKind::Report;
        try {
            event.report=new(std::nothrow) Report(state->decoder.at(0));
        } catch (const std::bad_alloc &) {
            event.report=nullptr;
        }
        if (!event.report) return;
    } else if (state->decoder.processedFrameDuplicate()) {
        event.kind=EventKind::Repeat;
        event.id=state->decoder.processedFrameId();
        event.repeats=state->decoder.processedFrameRepeats();
    } else return;
    if (xQueueSend(state->eventQueue,&event,portMAX_DELAY)!=pdPASS && event.report) delete event.report;
}
