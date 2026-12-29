#pragma once
#include "Receiver.h"
#include "DemoSentences.h"
#include <memory>

class DemoReports : public ReportList {
public:
    unsigned mt43Frames=0, mt44Frames=0;
    bool verified=false;

    void load() {
        invalidateGroups();
        count=0;
        mt43Frames=mt44Frames=0;
        verified=false;
        // Defer the large demo history allocation until startup is complete.
        constexpr unsigned demoCapacity=256;
        if (historyCapacity<demoCapacity && !setCapacity(demoCapacity)) return;
        // Use an isolated decoder, including its multipart buffers, on each start.
        auto decoder=std::make_unique<Receiver>();
        tm date{};
        date.tm_year=2027-1900;
        date.tm_mon=0;
        date.tm_mday=28;
        const auto reference=QzssDcr::utcEpoch(&date);
        bool trainingOnly=true;
        auto consume=[&](const char *const *lines,std::size_t lineCount) {
            for (std::size_t lineIndex=0;lineIndex<lineCount;++lineIndex) {
                const char *line=lines[lineIndex];
                for (const char *c=line;*c;++c) {
                    if (!decoder->feed(*c,0,reference)) continue;
                    const auto &item=decoder->at(0);
                    if (!item.training || count>=historyCapacity) {
                        trainingOnly=false;
                        continue;
                    }
                    auto &r=history[count++];
                    r=item;
                    // Present simultaneous DCR hazards separately while keeping DCR and DCX apart.
                    r.groupKey=item.dcx?((uint64_t{1}<<63)|item.groupKey):
                        ((item.groupKey<<4)|item.hazard);
                    r.received=0;
                }
            }
        };
        consume(demoSentences,std::size(demoSentences));
        consume(demoDcxSentences,std::size(demoDcxSentences));
        mt43Frames=decoder->mt43;
        mt44Frames=decoder->mt44;
        verified=trainingOnly && mt43Frames==std::size(demoSentences) &&
                 mt44Frames==std::size(demoDcxSentences) &&
                 !decoder->badNmea && !decoder->badFrame && !decoder->failed &&
                 count==19+std::size(demoDcxSentences) &&
                 groupCount()==13+std::size(demoDcxSentences);
        if (!verified) {
            count=0;
            invalidateGroups();
        }
    }
};
