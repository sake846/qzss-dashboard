#pragma once

#include <limits>
#include <Stream.h>
#include "UsbVcpDriver.h"

class UsbVcpStream final : public Stream {
public:
    bool begin(unsigned long baud) {
        if (started_) {
            driver_.setBaudRate(static_cast<uint32_t>(baud));
            return true;
        }
        started_=driver_.begin(static_cast<uint32_t>(baud));
        return started_;
    }

    bool connected() const { return driver_.connected(); }
    bool powerRootPort() { return driver_.powerRootPort(); }
    int deviceCount() const { return driver_.deviceCount(); }
    bool hasConfiguredDevice() const { return driver_.hasConfiguredDevice(); }
    uint16_t deviceVid() const { return driver_.deviceVid(); }
    uint16_t devicePid() const { return driver_.devicePid(); }
    uint32_t receivedBytes() const { return driver_.receivedBytes(); }

    int available() override {
        const std::size_t count=driver_.available()+(peeked_?1u:0u);
        return count>static_cast<std::size_t>(std::numeric_limits<int>::max())?std::numeric_limits<int>::max():static_cast<int>(count);
    }

    int read() override {
        if (peeked_) {
            peeked_=false;
            return peekValue_;
        }
        return driver_.available()?driver_.read():-1;
    }

    int peek() override {
        if (!peeked_ && driver_.available()) {
            peekValue_=driver_.read();
            peeked_=true;
        }
        return peeked_?peekValue_:-1;
    }

    size_t write(uint8_t value) override { return driver_.write(value); }
    size_t write(const uint8_t *data,size_t size) override { return driver_.write(data,size); }
    void flush() override {}

private:
    UsbVcpDriver driver_;
    bool started_=false;
    bool peeked_=false;
    int peekValue_=-1;
};
