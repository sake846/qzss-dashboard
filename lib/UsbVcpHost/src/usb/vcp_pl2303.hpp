/*
 * USB Virtual COM Port support for Prolific PL2303 G-series adapters.
 */
#pragma once

#include <array>
#include <cstdint>

#include "usb/cdc_acm_host.h"
#include "sdkconfig.h"

#ifndef CONFIG_COMPILER_CXX_EXCEPTIONS
#error This component requires C++ exceptions
#endif

namespace esp_usb {
class PL2303G : public CdcAcmDevice {
public:
    PL2303G(uint16_t pid, const cdc_acm_host_device_config_t *dev_config, uint8_t interface_idx = 0)
        : interface_idx_(interface_idx)
    {
        const esp_err_t error = open_vendor_specific(vid, pid, interface_idx_, dev_config);
        if (error != ESP_OK) {
            throw (error);
        }
    }

    esp_err_t line_coding_set(cdc_acm_line_coding_t *line_coding) override
    {
        if (!line_coding) {
            return ESP_ERR_INVALID_ARG;
        }

        uint8_t data[7] = {
            static_cast<uint8_t>(line_coding->dwDTERate & 0xff),
            static_cast<uint8_t>((line_coding->dwDTERate >> 8) & 0xff),
            static_cast<uint8_t>((line_coding->dwDTERate >> 16) & 0xff),
            static_cast<uint8_t>((line_coding->dwDTERate >> 24) & 0xff),
            line_coding->bCharFormat,
            line_coding->bParityType,
            line_coding->bDataBits,
        };
        return send_custom_request(0x21, 0x20, 0, interface_idx_, sizeof(data), data);
    }

    esp_err_t set_control_line_state(bool dtr, bool rts) override
    {
        const uint16_t state = (dtr ? 0x01 : 0) | (rts ? 0x02 : 0);
        return send_custom_request(0x21, 0x22, state, interface_idx_, 0, nullptr);
    }

    static constexpr uint16_t vid = 0x067b;
    static constexpr std::array<uint16_t, 6> pids = {
        0x23a3, 0x23b3, 0x23c3, 0x23d3, 0x23e3, 0x23f3,
    };

private:
    uint8_t interface_idx_;
};
} // namespace esp_usb
