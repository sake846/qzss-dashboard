#pragma once
#include <array>
#include <string>
#include <string_view>
#include <vector>

struct EewRegionRow {
    std::array<std::string,3> cells{};
    bool fullWidth=false;
    bool continuation=false;
};

// Preserve source order. Split only when an entire name exceeds the row width.
template<class Measure>
std::vector<EewRegionRow> layoutRegionNames(const std::vector<std::string> &names,Measure measure,
                                            int columnWidth,int rowWidth,unsigned columns) {
    std::vector<EewRegionRow> result;
    unsigned column=columns;
    for (const auto &name:names) {
        if (name.empty()) continue;
        if (measure(name)<=columnWidth) {
            if (column==columns) { result.emplace_back(); column=0; }
            result.back().cells[column++]=name;
            continue;
        }
        column=columns;
        std::string part;
        bool continuation=false;
        std::string_view rest=name;
        while (!rest.empty()) {
            size_t n=1;
            while (n<rest.size() && (static_cast<unsigned char>(rest[n])&0xc0)==0x80) ++n;
            const auto glyph=rest.substr(0,n);
            rest.remove_prefix(n);
            part.append(glyph);
            if (measure(part)>rowWidth && part.size()>n) {
                part.resize(part.size()-n);
                result.push_back({{part,{},{}},true,continuation});
                continuation=true;
                part=std::string(glyph);
            }
        }
        if (!part.empty()) result.push_back({{part,{},{}},true,continuation});
    }
    return result;
}

template<class Measure>
std::vector<EewRegionRow> layoutEewRegions(std::string_view text,Measure measure,int columnWidth,int rowWidth) {
    std::vector<std::string> names;
    constexpr std::string_view separator="・";
    while (!text.empty()) {
        const auto split=text.find(separator);
        names.emplace_back(text.substr(0,split));
        if (split==text.npos) break;
        text.remove_prefix(split+separator.size());
    }
    return layoutRegionNames(names,measure,columnWidth,rowWidth,3);
}
