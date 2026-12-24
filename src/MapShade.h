#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// Collect crossings for one area at a time. Multipart rings can contain holes.
class MapShade {
    static constexpr int top=74, bottom=696;
    std::vector<std::vector<int>> rows{size_t(bottom-top)};
    int first=bottom,last=top;
public:
    void edge(int x1,int y1,int x2,int y2) {
        if (y1>y2) { std::swap(x1,x2); std::swap(y1,y2); }
        const int start=std::max(top,y1),end=std::min(bottom,y2);
        if (start>=end) return;
        first=std::min(first,start);
        last=std::max(last,end);
        for (int y=start;y<end;++y)
            rows[y-top].push_back(x1+int(int64_t(y-y1)*(x2-x1)/(y2-y1)));
    }

    template<class Draw>
    void paint(Draw draw) {
        for (int y=first;y<last;++y) {
            auto &xs=rows[y-top];
            std::sort(xs.begin(),xs.end());
            for (size_t i=1;i<xs.size();i+=2) {
                const int left=std::max(24,xs[i-1]),right=std::min(708,xs[i]);
                if (left<right) draw(left,y,right-left);
            }
            xs.clear();
        }
        first=bottom;
        last=top;
    }
};
