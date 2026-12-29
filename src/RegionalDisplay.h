#pragma once
#include "Receiver.h"
#include <optional>

namespace RegionalDisplay {
struct Category {
    unsigned hazard=0, code=0;
    bool cleared=false, cancelled=false;
    unsigned issueSlot=0;
    bool operator==(const Category &) const = default;
    explicit operator bool() const { return hazard!=0; }
};
struct Warning {
    Category category;
    unsigned region, status;
    std::string header;
    std::optional<uint32_t> receivedAt;
};

inline std::string name(QzssDcrCodeTables::Id table,unsigned code) {
    if (const char *s=QzssDcrCodeTables::lookup(table,code,nullptr,0)) return s;
    return "コード "+std::to_string(code);
}

inline void collect(std::vector<Warning> &items,const Report &r) {
    using QzssDcr::getBits;
    const auto status=getBits(r.frame,41,2);
    const auto issueSlot=getBits(r.frame,21,20);
    const auto header=r.text.substr(0,r.text.find('\n'));
    const bool weather=r.hazard==10;
    const unsigned stride=weather?24:19;
    const unsigned start=weather?56:53;
    for (unsigned i=0;i<(weather?6:8);++i) {
        const unsigned region=getBits(r.frame,start+5+stride*i,weather?19:14);
        if (!region) continue;
        const unsigned code=getBits(r.frame,start+stride*i,5);
        const Category category{r.hazard,code,weather?getBits(r.frame,53,3)==2:code==0,status==2,issueSlot};
        const auto duplicate=std::find_if(items.begin(),items.end(),[&](const Warning &w) {
            return w.category==category && w.region==region && w.status==status;
        });
        if (duplicate==items.end()) items.push_back({category,region,status,header,
            (r.unchangedRegionalParts&(1u<<i))?std::nullopt:std::optional{r.started}});
    }
}

inline void order(std::vector<Warning> &items) {
    auto rank=[](Category c) {
        if (c.cancelled || c.cleared) return 0u;
        if (c.hazard==10) return c.code<=7?40u-c.code:1u;
        return c.code>23?1u:c.code;
    };
    std::sort(items.begin(),items.end(),[&](const Warning &a,const Warning &b) {
        auto x=a.category,y=b.category;
        if (x.hazard!=y.hazard) return x.hazard<y.hazard;
        if (rank(x)!=rank(y)) return rank(x)>rank(y);
        if (x.code!=y.code) return x.code<y.code;
        if (x.cancelled!=y.cancelled) return x.cancelled<y.cancelled;
        if (x.cleared!=y.cleared) return x.cleared<y.cleared;
        if (a.region!=b.region) return a.region<b.region;
        return a.status<b.status;
    });
}
} // namespace RegionalDisplay
