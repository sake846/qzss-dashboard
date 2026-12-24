#pragma once

#include "QzssMessageFormat.h"
#include "QzssDcrCodeTables.h"
#include "QzssReportId.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <time.h>

namespace QzssDcr
{
using DcrCode = QzssDcrCodeTables::Id;

struct DcrChatBlock {
    std::string text;
    bool target = false;
    bool instruction = false;
    bool gapBefore = false;
};

class DcrChat
{
  public:
    DcrChat(std::string &output, std::string_view header, std::vector<std::string> *instructions=nullptr,
            std::vector<std::string> *targets=nullptr, std::vector<RegionGroup> *regionGroups=nullptr)
        : output(output), header(header), instructions(instructions), targets(targets), regionGroups(regionGroups) {}

    void noteRegionGroup(const std::string &original,const std::string &heading,const std::vector<std::string> &regions) {
        pendingGroups.push_back({original,heading,regions});
    }

    template <typename... Args> bool append(const char *format, Args... args)
    {
        char line[2048];
        const int length = std::snprintf(line, sizeof(line), format, args...);
        return length >= 0 && static_cast<size_t>(length) < sizeof(line) &&
               appendBlock(std::string_view(line, static_cast<size_t>(length)));
    }

    bool appendBlock(std::string_view text, bool target = false, bool instruction = false, bool gapBefore = false)
    {
        if (text.empty())
            return true;
        for (auto &block : blocks) {
            if (block.text == text) {
                block.target |= target;
                block.instruction |= instruction;
                block.gapBefore |= gapBefore;
                return true;
            }
        }
        blocks.push_back({std::string(text), target, instruction, gapBefore});
        return true;
    }

    bool appendTarget(std::string_view text) { return appendBlock(text, true); }
    bool appendInstruction(std::string_view text) { return appendBlock(text, false, true); }

    bool appendText(std::string_view text)
    {
        while (!text.empty()) {
            const size_t end = text.find('\n');
            auto line = text.substr(0, end);
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
                line.remove_prefix(1);
            while (!line.empty() && (line.back() == ' ' || line.back() == '\t'))
                line.remove_suffix(1);
            if (!line.empty() && !appendBlock(line))
                return false;
            if (end == text.npos)
                break;
            text.remove_prefix(end + 1);
        }
        return true;
    }

    bool paragraphBreak() { return true; }
    bool headerBreak() { return true; }

    bool finish()
    {
        if (instructions) instructions->clear();
        if (targets) targets->clear();
        if (regionGroups) *regionGroups=pendingGroups;
        std::string complete(header);
        bool previousTarget = false;
        bool previousInstruction = false;
        std::string body;
        for (const auto &block : blocks) {
            if (instructions && block.instruction) instructions->push_back(block.text);
            if (targets && block.target) targets->push_back(block.text);
            if (!body.empty()) {
                const bool paragraph = block.target || previousTarget || block.gapBefore ||
                                       (previousInstruction && !block.instruction);
                body.append(paragraph ? "\n\n" : "\n");
            }
            body.append(block.text);
            previousTarget = block.target;
            previousInstruction = block.instruction;
        }
        if (!blocks.empty()) {
            complete.append("\n\n");
            complete.append(body);
        }

        output = std::move(complete);
        return true;
    }

  private:
    std::string &output;
    std::string_view header;
    std::vector<std::string> *instructions;
    std::vector<std::string> *targets;
    std::vector<RegionGroup> *regionGroups;
    std::vector<RegionGroup> pendingGroups;
    std::vector<DcrChatBlock> blocks;
};

const char *dcrName(DcrCode table, uint64_t code, const char *fallback);
bool formatDcrJapaneseTime(time_t timestamp, char *output, size_t capacity);
} // namespace QzssDcr
