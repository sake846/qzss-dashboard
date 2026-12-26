/*
 * Based on Bert Melis' USBHostSerial (MIT), using Espressif ESP-IDF
 * USB Host CDC/VCP components (Apache-2.0).
 */
#include "UsbVcpDriver.h"

#include <cassert>
#include <cstring>
#include <memory>

using namespace esp_usb;

std::atomic<UsbVcpDriver*> UsbVcpDriver::instance_{nullptr};

UsbVcpDriver::UsbVcpDriver() {
    txRingBuffer_=xRingbufferCreateStatic(sizeof(txBuffer_),RINGBUF_TYPE_BYTEBUF,txBuffer_,&txRingBufferData_);
    rxRingBuffer_=xRingbufferCreateStatic(sizeof(rxBuffer_),RINGBUF_TYPE_BYTEBUF,rxBuffer_,&rxRingBufferData_);
    assert(txRingBuffer_ && rxRingBuffer_);
}

UsbVcpDriver::~UsbVcpDriver() {
    // This is a process-lifetime USB host. Firmware never destroys the global instance.
}

bool UsbVcpDriver::begin(uint32_t baud,uint8_t stopBits,uint8_t parity,uint8_t dataBits) {
    if (!baud) return false;
    if (setupDone_) {
        setBaudRate(baud);
        return true;
    }

    lineCoding_.dwDTERate=baud;
    lineCoding_.bCharFormat=stopBits;
    lineCoding_.bParityType=parity;
    lineCoding_.bDataBits=dataBits;
    requestedBaud_.store(baud,std::memory_order_release);

    disconnected_=xSemaphoreCreateBinary();
    if (!disconnected_) return false;
    xSemaphoreGive(disconnected_);

    hostConfig_.skip_phy_setup=false;
    hostConfig_.root_port_unpowered=true;
    hostConfig_.intr_flags=ESP_INTR_FLAG_LEVEL1;
#if CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK
    // This host library requires an explicit accept when filtering is enabled.
    // Leave the configuration selected by the USB host library in place.
    hostConfig_.enum_filter_cb=[](const usb_device_desc_t *,uint8_t *) { return true; };
#endif
    // Tab5's USB-A jack is wired to ESP32-P4 USB-OTG peripheral 0 (high speed).
    hostConfig_.peripheral_map=1u;
    instance_.store(this,std::memory_order_release);
    const esp_err_t hostError=usb_host_install(&hostConfig_);
    if (hostError!=ESP_OK) {
        ESP_LOGE("UsbVcpHost","USB host install failed: %s",esp_err_to_name(hostError));
        return false;
    }
    ESP_LOGI("UsbVcpHost","USB host ready (peripheral map 0x%lx)",static_cast<unsigned long>(hostConfig_.peripheral_map));
    if (xTaskCreate(usbLibraryTask,"usb_lib",4096,this,10,&usbLibraryTask_)!=pdPASS) return false;
    const cdc_acm_host_driver_config_t cdcConfig={
        .driver_task_stack_size=4096,
        .driver_task_priority=10,
        .xCoreID=0,
        .new_dev_cb=handleNewDevice,
    };
    const esp_err_t cdcError=cdc_acm_host_install(&cdcConfig);
    if (cdcError!=ESP_OK && cdcError!=ESP_ERR_INVALID_STATE) {
        ESP_LOGE("UsbVcpHost","CDC driver install failed: %s",esp_err_to_name(cdcError));
        return false;
    }
    VCP::register_driver<FT23x>();
    VCP::register_driver<CP210x>();
    VCP::register_driver<CH34x>();
    VCP::register_driver<PL2303G>();

    setupDone_=true;
    if (xTaskCreate(serialTask,"usb_gnss",4096,this,5,&serialTask_)!=pdPASS) {
        setupDone_=false;
        return false;
    }
    return true;
}

void UsbVcpDriver::setBaudRate(uint32_t baud) {
    if (baud) requestedBaud_.store(baud,std::memory_order_release);
}

bool UsbVcpDriver::powerRootPort() {
    return setupDone_ && usb_host_lib_set_root_port_power(true)==ESP_OK;
}

int UsbVcpDriver::deviceCount() const {
    usb_host_lib_info_t info{};
    return setupDone_ && usb_host_lib_info(&info)==ESP_OK ? info.num_devices : -1;
}

bool UsbVcpDriver::hasConfiguredDevice() const {
    uint8_t address=0;
    int count=0;
    return setupDone_ && usb_host_device_addr_list_fill(1,&address,&count)==ESP_OK && count>0;
}

std::size_t UsbVcpDriver::available() const {
    UBaseType_t waiting=0;
    vRingbufferGetInfo(rxRingBuffer_,nullptr,nullptr,nullptr,nullptr,&waiting);
    return waiting;
}

uint8_t UsbVcpDriver::read() {
    uint8_t value=0;
    std::size_t count=read(&value,1);
    return count?value:0;
}

std::size_t UsbVcpDriver::read(uint8_t *destination,std::size_t size) {
    if (!destination || !size) return 0;
    std::size_t copied=0;
    while (copied<size) {
        std::size_t chunk=0;
        void *data=xRingbufferReceiveUpTo(rxRingBuffer_,&chunk,0,size-copied);
        if (!data || !chunk) break;
        memcpy(destination+copied,data,chunk);
        copied+=chunk;
        vRingbufferReturnItem(rxRingBuffer_,data);
    }
    return copied;
}

std::size_t UsbVcpDriver::write(uint8_t value) {
    return write(&value,1);
}

std::size_t UsbVcpDriver::write(const uint8_t *data,std::size_t size) {
    if (!data || !size) return 0;
    return xRingbufferSend(txRingBuffer_,data,size,0)==pdTRUE?size:0;
}

bool UsbVcpDriver::handleRx(const uint8_t *data,size_t size,void *argument) {
    auto *self=static_cast<UsbVcpDriver*>(argument);
    if (!size) return true;
    self->receivedBytes_.fetch_add(static_cast<uint32_t>(size),std::memory_order_relaxed);
    if (xRingbufferSend(self->rxRingBuffer_,data,size,0)!=pdTRUE) {
        ESP_LOGW("UsbVcpHost","USB GNSS receive buffer full; bytes dropped");
    }
    return true;
}

void UsbVcpDriver::handleNewDevice(usb_device_handle_t device) {
    auto *self=instance_.load(std::memory_order_acquire);
    const usb_device_desc_t *descriptor=nullptr;
    const esp_err_t error=usb_host_get_device_descriptor(device,&descriptor);
    if (error==ESP_OK && descriptor) {
        if (self) {
            if (self->deviceVid()==descriptor->idVendor && self->devicePid()==descriptor->idProduct) return;
            self->deviceVid_.store(descriptor->idVendor,std::memory_order_release);
            self->devicePid_.store(descriptor->idProduct,std::memory_order_release);
        }
        ESP_LOGI("UsbVcpHost","USB device detected VID:PID=%04x:%04x",
                 descriptor->idVendor,descriptor->idProduct);
    } else {
        ESP_LOGW("UsbVcpHost","USB device detected, descriptor read failed: %s",esp_err_to_name(error));
    }
}

void UsbVcpDriver::handleEvent(const cdc_acm_host_dev_event_data_t *event,void *argument) {
    if (event->type==CDC_ACM_HOST_DEVICE_DISCONNECTED || event->type==CDC_ACM_HOST_ERROR) {
        auto *self=static_cast<UsbVcpDriver*>(argument);
        const bool wasConnected=self->connected_.exchange(false,std::memory_order_acq_rel);
        if (event->type==CDC_ACM_HOST_ERROR && wasConnected)
            ESP_LOGW("UsbVcpHost","USB serial transfer failed (%d), reopening",event->data.error);
        xSemaphoreGive(self->disconnected_);
    }
}

void UsbVcpDriver::usbLibraryTask(void *argument) {
    (void)argument;
    while (true) {
        uint32_t flags=0;
        usb_host_lib_handle_events(portMAX_DELAY,&flags);
        if (flags&USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            const esp_err_t error=usb_host_device_free_all();
            if (error!=ESP_OK && error!=ESP_ERR_NOT_FINISHED) {
                ESP_LOGW("UsbVcpHost","Could not free USB devices: %s",esp_err_to_name(error));
            }
        }
    }
}

void UsbVcpDriver::serialTask(void *argument) {
    auto *self=static_cast<UsbVcpDriver*>(argument);
    while (true) {
        if (!self->hasConfiguredDevice()) {
            vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }
        const cdc_acm_host_device_config_t config={
            .connection_timeout_ms=20,
            .out_buffer_size=512,
            .in_buffer_size=512,
            .event_cb=handleEvent,
            .data_cb=handleRx,
            .user_arg=self,
        };
        // Clear the previous session's notification before opening. An
        // error or disconnect during open must reach the new session.
        while (xSemaphoreTake(self->disconnected_,0)==pdTRUE) {}
        cdc_acm_dev_hdl_t cdcDevice=nullptr;
        std::unique_ptr<CdcAcmDevice> vcp(VCP::open(&config));
        if (!vcp) {
            const esp_err_t error=cdc_acm_host_open(CDC_HOST_ANY_VID,CDC_HOST_ANY_PID,0,&config,&cdcDevice);
            if (error!=ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(250));
                continue;
            }
            self->fallbackCdc_=true;
        } else {
            self->fallbackCdc_=false;
        }
        ESP_LOGI("UsbVcpHost","USB serial interface opened (%s)",self->fallbackCdc_?"CDC-ACM":"VCP adapter");

        auto applyLineCoding=[&](uint32_t baud) {
            cdc_acm_line_coding_t requested=self->lineCoding_;
            requested.dwDTERate=baud;
            return self->fallbackCdc_?cdc_acm_host_line_coding_set(cdcDevice,&requested):vcp->line_coding_set(&requested);
        };
        uint32_t appliedBaud=self->requestedBaud_.load(std::memory_order_acquire);
        esp_err_t error=applyLineCoding(appliedBaud);
        if (error==ESP_OK) {
            error=self->fallbackCdc_?cdc_acm_host_set_control_line_state(cdcDevice,true,true):vcp->set_control_line_state(true,true);
        }
        if (error!=ESP_OK && error!=ESP_ERR_NOT_SUPPORTED) {
            ESP_LOGW("UsbVcpHost","USB serial configuration failed: %s",esp_err_to_name(error));
            self->connected_.store(false,std::memory_order_release);
            if (self->fallbackCdc_) cdc_acm_host_close(cdcDevice);
            vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }
        self->connected_.store(true,std::memory_order_release);

        while (xSemaphoreTake(self->disconnected_,0)!=pdTRUE) {
            const uint32_t requestedBaud=self->requestedBaud_.load(std::memory_order_acquire);
            if (requestedBaud && requestedBaud!=appliedBaud) {
                if (applyLineCoding(requestedBaud)==ESP_OK) appliedBaud=requestedBaud;
            }
            std::size_t size=0;
            void *data=xRingbufferReceiveUpTo(self->txRingBuffer_,&size,pdMS_TO_TICKS(10),USBHOSTSERIAL_BUFFERSIZE);
            if (data) {
                if (self->fallbackCdc_) (void)cdc_acm_host_data_tx_blocking(cdcDevice,static_cast<uint8_t*>(data),size,1000);
                else (void)vcp->tx_blocking(static_cast<uint8_t*>(data),size,1000);
                vRingbufferReturnItem(self->txRingBuffer_,data);
            }
        }
        self->connected_.store(false,std::memory_order_release);
        if (self->fallbackCdc_) cdc_acm_host_close(cdcDevice);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
