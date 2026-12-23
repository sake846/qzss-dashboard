#pragma once
#include "Receiver.h"
#include "DemoSentences.h"
#include <memory>

class DemoReports : public ReportList {
public:
    unsigned validFrames=0;
    bool verified=false;

    void load() {
        // Use an isolated decoder, including its multipart buffers, on each start.
        auto decoder=std::make_unique<Receiver>();
        tm date{};
        date.tm_year=2026-1900;
        date.tm_mon=11;
        date.tm_mday=24;
        const auto reference=QzssDcr::utcEpoch(&date);
        count=0;
        bool trainingOnly=true;
        for (const char *line:demoSentences) {
            for (const char *c=line;*c;++c) {
                if (!decoder->feed(*c,0,reference)) continue;
                const auto &item=decoder->at(0);
                if (!item.training || count>=HISTORY_CAPACITY) {
                    trainingOnly=false;
                    continue;
                }
                auto &r=history[count++];
                r=item;
                // Present simultaneous hazards separately, retaining their multipart groups.
                r.groupKey=(item.groupKey<<4)|item.hazard;
                r.received=0;
            }
        }
        validFrames=decoder->mt43;
        verified=trainingOnly && validFrames==std::size(demoSentences) &&
                 !decoder->badNmea && !decoder->badFrame && !decoder->failed &&
                 count==19 && groupCount()==13;
        if (!verified) count=0;
    }
};
