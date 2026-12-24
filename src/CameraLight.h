#pragma once
#include <M5Unified.h>
#include <esp_cam_sensor.h>
#include <esp_cam_sensor_xclk.h>
#include <esp_sccb_io_interface.h>
#include <sc202cs.h>
#include <esp_cam_ctlr.h>
#include <esp_cam_ctlr_csi.h>
#include <driver/isp_core.h>
#include <atomic>

// Use the Tab5's existing internal bus. All SCCB transfers run on the UI
// thread, between touch updates, never from the DMA interrupt.
class CameraLight {
    esp_sccb_io_t bus{};
    esp_cam_sensor_xclk_handle_t clockHandle=nullptr;
    esp_cam_sensor_device_t *sensor=nullptr;
    esp_cam_ctlr_handle_t csi=nullptr;
    isp_proc_handle_t isp=nullptr;
    bool clockOn=false,enabled=false,started=false,queued=false;
    uint8_t *pixels=nullptr;
    size_t bytes=0;
    std::atomic<bool> ready{false};
    uint32_t since=0,lastAttempt=0;
    bool attempted=false;

    static esp_err_t writeReg(esp_sccb_io_t *,const uint8_t *data,size_t size,int) {
        return size==3 && M5.In_I2C.writeRegister(SC202CS_SCCB_ADDR,data[0],data+1,2,400000)
            ?ESP_OK:ESP_FAIL;
    }
    static esp_err_t readReg(esp_sccb_io_t *,const uint8_t *data,size_t size,
                             uint8_t *out,size_t count,int) {
        auto &i2c=M5.In_I2C;
        if (size!=2 || !i2c.start(SC202CS_SCCB_ADDR,false,400000)) return ESP_FAIL;
        bool ok=i2c.write(data,size) && i2c.restart(SC202CS_SCCB_ADDR,true,400000)
            && i2c.read(out,count,true);
        return i2c.stop() && ok?ESP_OK:ESP_FAIL;
    }
    static bool IRAM_ATTR finished(esp_cam_ctlr_handle_t,esp_cam_ctlr_trans_t *t,void *ctx) {
        auto &self=*static_cast<CameraLight *>(ctx);
        if (t->buffer==self.pixels && t->received_size==self.bytes)
            self.ready.store(true,std::memory_order_release);
        return false;
    }
    bool begin() {
        esp_cam_sensor_xclk_config_t clk{};
        clk.esp_clock_router_cfg.xclk_pin=GPIO_NUM_36;
        clk.esp_clock_router_cfg.xclk_freq_hz=24000000;
        if (esp_cam_sensor_xclk_allocate(ESP_CAM_SENSOR_XCLK_ESP_CLOCK_ROUTER,&clockHandle)!=ESP_OK ||
            esp_cam_sensor_xclk_start(clockHandle,&clk)!=ESP_OK) return false;
        clockOn=true;
        auto &io=M5.getIOExpander(0);
        if (!io.digitalWrite(6,false)) return false;
        delay(2);
        if (!io.digitalWrite(6,true)) return false;
        delay(10);
        bus.transmit_reg_a16v8=writeReg;
        bus.transmit_receive_reg_a16v8=readReg;
        esp_cam_sensor_config_t config{};
        config.sccb_handle=&bus;
        config.reset_pin=config.pwdn_pin=config.xclk_pin=GPIO_NUM_NC;
        config.sensor_port=ESP_CAM_SENSOR_MIPI_CSI;
        sensor=sc202cs_detect(&config);
        esp_cam_sensor_format_t fmt{};
        if (!sensor || esp_cam_sensor_set_format(sensor,nullptr)!=ESP_OK ||
            esp_cam_sensor_get_format(sensor,&fmt)!=ESP_OK ||
            fmt.format!=ESP_CAM_SENSOR_PIXFORMAT_RAW8 || fmt.width!=1280 || fmt.height!=720) return false;
        // Fixed integration (sensor lines) and base gain keep samples comparable.
        const uint32_t exposure=400,gain=0;
        if (esp_cam_sensor_set_para_value(sensor,ESP_CAM_SENSOR_EXPOSURE_VAL,&exposure,sizeof exposure)!=ESP_OK ||
            esp_cam_sensor_set_para_value(sensor,ESP_CAM_SENSOR_GAIN,&gain,sizeof gain)!=ESP_OK) return false;
        esp_cam_ctlr_csi_config_t cfg{};
        cfg.h_res=fmt.width;
        cfg.v_res=fmt.height;
        cfg.data_lane_num=fmt.mipi_info.lane_num;
        cfg.lane_bit_rate_mbps=fmt.mipi_info.mipi_clk/1000000;
        cfg.input_data_color_type=cfg.output_data_color_type=CAM_CTLR_COLOR_RAW8;
        cfg.queue_items=1;
        // M5GFX already powers the shared MIPI PHY for the display.
        if (esp_cam_new_csi_ctlr(&cfg,&csi)!=ESP_OK) return false;
        bytes=size_t(fmt.width)*fmt.height;
        pixels=static_cast<uint8_t *>(heap_caps_aligned_alloc(128,bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_DMA));
        if (!pixels) return false;
        esp_cam_ctlr_evt_cbs_t callbacks{};
        callbacks.on_trans_finished=finished;
        if (esp_cam_ctlr_register_event_callbacks(csi,&callbacks,this)!=ESP_OK ||
            esp_cam_ctlr_enable(csi)!=ESP_OK) return false;
        enabled=true;
        esp_isp_processor_cfg_t pipeline{};
        pipeline.clk_hz=80000000;
        pipeline.input_data_source=ISP_INPUT_DATA_SOURCE_CSI;
        pipeline.input_data_color_type=pipeline.output_data_color_type=ISP_COLOR_RAW8;
        pipeline.h_res=fmt.width;
        pipeline.v_res=fmt.height;
        pipeline.has_line_start_packet=pipeline.has_line_end_packet=fmt.mipi_info.line_sync_en;
        pipeline.flags.bypass_isp=true;
        // Bypass routes raw pixels at creation. esp_isp_enable rejects bypass mode.
        if (esp_isp_new_processor(&pipeline,&isp)!=ESP_OK) return false;
        if (esp_cam_ctlr_start(csi)!=ESP_OK) return false;
        started=true;
        int on=1;
        return esp_cam_sensor_ioctl(sensor,ESP_CAM_SENSOR_IOC_S_STREAM,&on)==ESP_OK;
    }
    void release() {
        int off=0;
        if (sensor) esp_cam_sensor_ioctl(sensor,ESP_CAM_SENSOR_IOC_S_STREAM,&off);
        if (started) esp_cam_ctlr_stop(csi);
        if (isp) esp_isp_del_processor(isp);
        if (enabled) esp_cam_ctlr_disable(csi);
        if (csi) esp_cam_ctlr_del(csi);
        if (sensor) esp_cam_sensor_del_dev(sensor);
        if (clockOn) {
            M5.getIOExpander(0).digitalWrite(6,false);
            esp_cam_sensor_xclk_stop(clockHandle);
        }
        if (clockHandle) esp_cam_sensor_xclk_free(clockHandle);
        heap_caps_free(pixels);
        sensor=nullptr; csi=nullptr; isp=nullptr; pixels=nullptr; clockHandle=nullptr;
        started=enabled=clockOn=queued=false;
        ready=false;
    }

public:
    // Returns -1 on failure, 0 while idle or waiting, otherwise 1..256.
    int poll(uint32_t now) {
        if (!started) {
            if (attempted && now-lastAttempt<10000) return 0;
            attempted=true;
            lastAttempt=now;
            if (!begin()) {
                Serial.printf("Camera initialization failed at %s\n",
                    !clockOn?"clock":!sensor?"sensor detection":!csi?"sensor setup / CSI":
                    !enabled?"DMA":!isp?"ISP":"stream start");
                release();
                return -1;
            }
            since=millis();
            return 0;
        }
        if (ready.load(std::memory_order_acquire)) {
            // Sample all four Bayer positions, excluding the edges of the lens.
            uint32_t sum=0,count=0;
            for (unsigned y=72;y<648;y+=16) for (unsigned x=128;x<1152;x+=16) {
                const auto *p=pixels+1280*y+x;
                sum+=p[0]+p[1]+p[1280]+p[1281];
                count+=4;
            }
            release();
            return 1+int(sum/count);
        }
        if (now-since>=1000) {
            Serial.println("Camera frame timeout");
            release();
            return -1;
        }
        if (!queued && now-since>=100) {
            // Initial frames go to the controller's scratch buffer. Queue only
            // one sample so DMA cannot overwrite it while the CPU reads it.
            esp_cam_ctlr_trans_t frame{};
            frame.buffer=pixels;
            frame.buflen=bytes;
            if (esp_cam_ctlr_receive(csi,&frame,0)!=ESP_OK) { release(); return -1; }
            queued=true;
        }
        return 0;
    }
    void cancel() {
        if (started) release();
        attempted=false;
    }
};
