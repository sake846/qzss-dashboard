#pragma once
#include "Receiver.h"

// Work on copies only. A frame can contain several independently expiring warnings.
class LiveReports : public ReportList {
    static unsigned dcxMinutes(const Report &r) {
        // Test bulletins are retained for no longer than fifteen minutes.
        if (r.training) return 15;
        switch (r.dcxDuration) {
        case 1: return 6*60;
        case 2: return 12*60;
        case 3: return 24*60;
        default: return 24*60;
        }
    }
    static bool dcxExpired(const Report &r,uint32_t now,time_t utc) {
        const unsigned seconds=dcxMinutes(r)*60;
        return utc && r.issued ? utc>=r.issued+seconds : now-r.started>=seconds*1000u;
    }
    struct Layout { unsigned start, warning, region, count; };
    static Layout layout(unsigned h) {
        switch (h) {
        case 10: return {56,5,19,6};
        case 11: return {53,4,40,3};
        case 14: return {53,5,14,8};
        default: return {0,0,0,1};
        }
    }
    struct Part {
        unsigned bit, code;
        uint64_t area;
    };
    static Part part(const Report &r, unsigned i) {
        auto l=layout(r.hazard);
        unsigned bit=l.start+i*(l.warning+l.region);
        return {bit,QzssDcr::getBits(r.frame,bit,l.warning),
                QzssDcr::getBits64(r.frame,bit+l.warning,l.region)};
    }
    static unsigned info(const Report &r) { return QzssDcr::getBits(r.frame,41,2); }
    static bool clearWeather(const Report &r) { return QzssDcr::getBits(r.frame,53,3)==2; }
    // QZSS DCR application note v3, pp. 28–29. Times are from issue, not retransmission.
    static unsigned minutes(const Report &r,unsigned code) {
        using QzssDcr::getBits;
        const unsigned lifetime=[&]() {
            // Keep non-volcanic cancellation bulletins visible for at most three hours.
            if (r.hazard != 8 && info(r) == 2) return 180;
            switch (r.hazard) {
            case 1: return 5;
            case 2: case 3: return 120;
            case 4: return info(r)==2?120:1440;
            case 5: return getBits(r.frame,80,4)==2?180:getBits(r.frame,80,4)<=2?600:1440;
            case 6: return 600;
            case 9: return getBits(r.frame,69,2)==1?60:360;
            case 8: return info(r)==2?180:1440;
            case 10: return clearWeather(r) || code==21 || code==22?180:1440;
            case 11: return info(r)==2 || code==1?180:1440;
            case 12: return 180;
            case 14: return code==0?180:1440;
            default: return 1440;
            }
        }();
        // Preserve shorter DCR lifetimes while capping test bulletins at fifteen minutes.
        return r.training && lifetime>15 ? 15 : lifetime;
    }
    // Compare the yearless UTC fields across New Year, even before GPS sync.
    static int issueOrder(const Report &a,const Report &b) {
        using QzssDcr::getBits;
        int delta=int(getBits(a.frame,21,20))-int(getBits(b.frame,21,20));
        constexpr int year=12<<16;
        if (delta>year/2) delta-=year;
        if (delta< -year/2) delta+=year;
        return delta;
    }

    static bool replaces(const Report &a,Part x,const Report &b,Part y) {
        using QzssDcr::getBits;
        if (a.hazard!=b.hazard || a.training!=b.training || a.dcx || b.dcx) return false;
        const int delta=issueOrder(a,b);
        // A regional release or cancellation only supersedes the listed areas.
        const bool partialClear=(a.hazard==14 && (!x.code || info(a)==2)) ||
            (a.hazard==10 && (clearWeather(a) || info(a)==2));
        if (delta && !partialClear && (a.hazard==10 || a.hazard==11 || a.hazard==14))
            return x.area && delta>0;
        if (x.area!=y.area || (partialClear && !x.area)) return false;
        auto field=[](const Report &r,unsigned pos,unsigned len){return QzssDcr::getBits(r.frame,pos,len);};
        auto same=[&](unsigned pos,unsigned len){return field(a,pos,len)==field(b,pos,len);};
        bool cleared=false, wasClear=false;
        switch (a.hazard) {
        case 14:
            if (info(a)==2 && x.code && x.code!=y.code) return false;
            cleared=!x.code; wasClear=!y.code;
            break;
        case 10:
            cleared=clearWeather(a); wasClear=clearWeather(b);
            if (x.code!=y.code && !(cleared && x.code==7 && y.code<=6) &&
                !(wasClear && y.code==7 && x.code<=6 && !same(21,20))) return false;
            break;
        case 11: cleared=x.code==1; wasClear=y.code==1; break;
        case 12:
            if (!same(87,7) || (info(a)!=2 && !same(80,7))) return false;
            break;
        case 8: if (!same(76,12)) return false; break;
        case 9: if (!same(71,12) || !same(69,2)) return false; break;
        case 5:
            cleared=getBits(a.frame,80,4)<=2;
            wasClear=getBits(b.frame,80,4)<=2;
            if (!cleared && !wasClear && info(a)==0) return false;
            break;
        case 1: case 2: case 3: {
            unsigned event=a.hazard==3?53:80;
            if (!same(event,16) || (info(a)==0 && info(b)==0)) return false;
            break;
        }
        default: if (info(a)==0 && info(b)==0) return false;
        }
        if (delta) return delta>0;
        if (info(a)!=info(b)) return info(a)>info(b);
        return cleared && !wasClear;
    }

    // Zero only the affected records, then regenerate both text and map from the same copy.
    static bool prune(Report &r,const Report *update,uint32_t now,time_t utc) {
        const auto l=layout(r.hazard);
        bool changed=false, kept=false;
        for (unsigned i=0;i<l.count;++i) {
            auto p=part(r,i);
            if (l.region && !p.area) continue;
            const unsigned seconds=minutes(r,p.code)*60;
            bool remove=utc && r.issued ? utc>=r.issued+seconds : now-r.started>=seconds*1000u;
            if (update && update->hazard==r.hazard) {
                for (unsigned j=0;j<l.count;++j)
                    if (replaces(*update,part(*update,j),r,p)) remove=true;
            }
            if (!remove) { kept=true; continue; }
            changed=true;
            for (unsigned k=p.bit;k<p.bit+l.warning+l.region;++k)
                r.frame[k/8]&=~(0x80u>>(k%8));
        }
        if (!kept) return false;
        if (changed) {
            r.map=MapOverlayBuilder::decode(r.frame,r.hazard);
            if (!QzssDcr::formatDcrMessage(r.frame,r.text,r.issued,nullptr,&r.instructions,&r.targets,&r.regionGroups)) return false;
        }
        return true;
    }
    static void rememberPreviousBody(Report &r,const Report &old) {
        if (!r.previousBody.empty()) return;
        const auto first=old.text.find('\n');
        if (first==std::string::npos) return;
        const auto title=old.text.find('\n',first+1);
        if (title==std::string::npos) return;
        r.previousBody=old.text.substr(title+1);
        r.previousRegionGroups=old.regionGroups;
        r.previousTargets=old.targets;
    }

    static void compareBody(Report &r,const Report &old,uint32_t now,time_t utc) {
        if (r.hazard!=old.hazard || r.training!=old.training || old.dcx) return;
        const auto l=layout(r.hazard);
        for (unsigned i=0;i<l.count;++i) {
            const auto current=part(r,i);
            for (unsigned j=0;j<l.count;++j) {
                const auto previous=part(old,j);
                if (r.hazard==10 || r.hazard==14) {
                    const unsigned lifetime=minutes(old,previous.code)*60;
                    const bool expired=utc && old.issued?utc>=old.issued+lifetime:now-old.started>=lifetime*1000u;
                    if (!expired && current.area && current.area==previous.area && current.code==previous.code &&
                        (info(r)==2)==(info(old)==2) && (info(r)==1)==(info(old)==1) &&
                        (r.hazard!=10 || clearWeather(r)==clearWeather(old)))
                        r.unchangedRegionalParts|=1u<<i;
                } else if (replaces(r,current,old,previous)) {
                    rememberPreviousBody(r,old);
                    return;
                }
            }
        }
    }
public:
    bool expire(uint32_t now) {
        const time_t utc=QzssDcr::receiverTime();
        unsigned n=0;
        bool changed=false;
        for (unsigned i=0;i<count;++i) {
            auto &r=history[i];
            if (r.dcx) {
                if (!r.issued && utc) r.issued=utc;
                if (dcxExpired(r,now,utc)) { changed=true; continue; }
                if (i!=n) history[n]=std::move(r);
                ++n;
                continue;
            }
            if (!r.issued && utc) r.issued=QzssDcr::issueTime(r.frame);
            uint8_t before[32];
            std::memcpy(before,r.frame,sizeof before);
            if (!prune(r,nullptr,now,utc)) continue;
            changed|=std::memcmp(before,r.frame,sizeof before)!=0;
            if (i!=n) history[n]=std::move(r);
            ++n;
        }
        changed|=n!=count;
        if (n!=count) invalidateGroups();
        count=n;
        return changed;
    }

    bool add(Report r,uint32_t now,const ReportList &archive) {
        invalidateGroups();
        const auto utc=QzssDcr::receiverTime();
        if (r.dcx) {
            unsigned n=0;
            bool removed=false;
            for (unsigned i=0;i<count;++i) {
                auto &old=history[i];
                const bool same=old.dcx && old.training==r.training && old.dcxProvider==r.dcxProvider && old.hazard==r.hazard;
                const bool replace=same && (r.dcxMessageType==2 || old.dcxTargetKey==r.dcxTargetKey);
                if (replace) {
                    if (old.dcxTargetKey==r.dcxTargetKey) rememberPreviousBody(r,old);
                    removed=true;
                    continue;
                }
                if (i!=n) history[n]=std::move(old);
                ++n;
            }
            count=n;
            if (r.dcxCleared || dcxExpired(r,now,utc)) return removed;
            for (unsigned i=0;i<count;++i) if (history[i].id==r.id) return false;
            unsigned pos=0;
            if (pos==historyCapacity) return false;
            if (count<historyCapacity) ++count;
            for (unsigned i=count-1;i>pos;--i) history[i]=std::move(history[i-1]);
            history[pos]=std::move(r);
            return true;
        }
        // A clear can expire sooner than the warning it superseded.
        for (unsigned i=1;i<archive.count;++i) {
            const auto &old=archive.at(i);
            if (old.hazard==r.hazard && now-old.started<86400000u &&
                !prune(r,&old,now,utc)) return false;
        }
        for (unsigned i=0;i<count;++i) {
            if (history[i].id==r.id) return false;
            if (!prune(r,&history[i],now,utc)) return false;
        }
        if (!prune(r,nullptr,now,utc)) return false;
        // Later frames of a regional bulletin still need the previous issue,
        // even after the first frame has replaced it in the live list.
        if (r.hazard==10 || r.hazard==14) {
            const Report *previousIssue=nullptr;
            for (unsigned i=1;i<archive.count;++i) {
                const auto &old=archive.at(i);
                if (old.dcx || old.hazard!=r.hazard || old.training!=r.training ||
                    now-old.started>=86400000u || issueOrder(r,old)<=0) continue;
                if (!previousIssue || issueOrder(old,*previousIssue)>0) previousIssue=&old;
            }
            if (previousIssue) for (unsigned i=1;i<archive.count;++i) {
                const auto &old=archive.at(i);
                if (now-old.started<86400000u && issueOrder(old,*previousIssue)==0)
                    compareBody(r,old,now,utc);
            }
        }
        unsigned n=0;
        for (unsigned i=0;i<count;++i) {
            compareBody(r,history[i],now,utc);
            if (history[i].hazard==r.hazard && !prune(history[i],&r,now,utc)) continue;
            if (i!=n) history[n]=std::move(history[i]);
            ++n;
        }
        // Put every newly accepted bulletin first, including test bulletins.
        unsigned pos=0;
        if (pos==historyCapacity) return false;
        count=n<historyCapacity?n+1:historyCapacity;
        for (unsigned i=count-1;i>pos;--i) history[i]=std::move(history[i-1]);
        r.groupKey=r.hazard+(r.training?16:0);
        history[pos]=std::move(r);
        return true;
    }
};
