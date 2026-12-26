/*
 * USB serial VCP host wrapper based on Bert Melis' USBHostSerial (MIT)
 * and Espressif ESP-IDF USB Host CDC/VCP components (Apache-2.0).
 */
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "usb/cdc_acm_host.h"
#include "usb/usb_host.h"
#include "usb/vcp.hpp"
#include "usb/vcp_ch34x.hpp"
#include "usb/vcp_cp210x.hpp"
#include "usb/vcp_ftdi.hpp"
#include "usb/vcp_pl2303.hpp"

#ifndef USBHOSTSERIAL_BUFFERSIZE
#define USBHOSTSERIAL_BUFFERSIZE 2048
#endif

class UsbVcpDriver {
public:
    UsbVcpDriver();
    ~UsbVcpDriver();

    bool begin(uint32_t baud, uint8_t stopBits = 0, uint8_t parity = 0, uint8_t dataBits = 8);
    void setBaudRate(uint32_t baud);
    bool powerRootPort();
    int deviceCount() const;
    bool hasConfiguredDevice() const;
    bool connected() const { return connected_.load(std::memory_order_acquire); }
    uint16_t deviceVid() const { return deviceVid_.load(std::memory_order_acquire); }
    uint16_t devicePid() const { return devicePid_.load(std::memory_order_acquire); }
    uint32_t receivedBytes() const { return receivedBytes_.load(std::memory_order_relaxed); }
    std::size_t available() const;
    uint8_t read();
    std::size_t read(uint8_t *destination, std::size_t size);
    std::size_t write(uint8_t value);
    std::size_t write(const uint8_t *data, std::size_t size);

private:
    static bool handleRx(const uint8_t *data, size_t size, void *argument);
    static void handleEvent(const cdc_acm_host_dev_event_data_t *event, void *argument);
    static void handleNewDevice(usb_device_handle_t device);
    static void usbLibraryTask(void *argument);
    static void serialTask(void *argument);
    static std::atomic<UsbVcpDriver*> instance_;

    usb_host_config_t hostConfig_{};
    cdc_acm_line_coding_t lineCoding_{};
    std::atomic<uint32_t> requestedBaud_{0};
    std::atomic<bool> connected_{false};
    std::atomic<uint16_t> deviceVid_{0};
    std::atomic<uint16_t> devicePid_{0};
    std::atomic<uint32_t> receivedBytes_{0};
    uint8_t txBuffer_[USBHOSTSERIAL_BUFFERSIZE]{};
    StaticRingbuffer_t txRingBufferData_{};
    RingbufHandle_t txRingBuffer_=nullptr;
    uint8_t rxBuffer_[USBHOSTSERIAL_BUFFERSIZE]{};
    StaticRingbuffer_t rxRingBufferData_{};
    RingbufHandle_t rxRingBuffer_=nullptr;
    bool setupDone_=false;
    bool fallbackCdc_=false;
    SemaphoreHandle_t disconnected_=nullptr;
    TaskHandle_t usbLibraryTask_=nullptr;
    TaskHandle_t serialTask_=nullptr;
};
