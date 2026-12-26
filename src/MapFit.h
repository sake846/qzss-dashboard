#pragma once
#include "Receiver.h"
#include "JapanMapData.h"
#include "MapIslandData.h"

// Filter only viewport fitting. Alert matching and the original map data are untouched.
template<class Visit>
void visitAutoFitAreas(const std::vector<const JmaAreas::Area *> &details,uint64_t prefectures,
                       bool includeIslands,Visit visit) {
    bool mainland=false,excluded=false;
    auto visitAreas=[&](bool islands) {
        for (const auto *area:details) {
            const auto *paths=MapOverlayBuilder::areaPaths(*area);
            for (auto offset=area->start;offset<area->end;) {
                const auto start=offset;
                const int count=paths[offset++];
                const bool island=area->key/10000000!=15 &&
                    std::binary_search(std::begin(MapIslandData::areaPaths),
                    std::end(MapIslandData::areaPaths),start);
                if (island && !islands) excluded=true;
                else {
                    if (!island) mainland=true;
                    for (int i=0;i<count;++i)
                        visit(35.0+paths[offset+i*2+1]*0.001,
                              136.0+paths[offset+i*2]*0.001);
                }
                offset+=count*2;
            }
        }
        for (unsigned r=0;r<std::size(JapanMapData::rings);++r) {
            const auto &ring=JapanMapData::rings[r];
            if (!(prefectures & (uint64_t{1}<<(ring.prefecture-1)))) continue;
            const bool island=std::binary_search(std::begin(MapIslandData::prefectureRings),
                std::end(MapIslandData::prefectureRings),r);
            if (island && !islands) { excluded=true; continue; }
            if (!island) mainland=true;
            for (unsigned i=0;i<ring.count;++i) {
                const auto &p=JapanMapData::points[ring.start+i];
                visit(p.lat,p.lon);
            }
        }
    };
    visitAreas(includeIslands);
    if (!includeIslands && excluded && !mainland) visitAreas(true);
}
