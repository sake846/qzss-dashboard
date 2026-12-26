#include <cstdlib>
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"

extern "C" void __real_initArduino();

// The ESP32-P4 main task may use SPM. Arduino initialization reads the OTA
// metadata and initializes NVS, which require a stack in regular DRAM.
extern "C" void __wrap_initArduino() {
    TaskHandle_t worker=nullptr;
    const auto caller=xTaskGetCurrentTaskHandle();
    const auto start=[](void *arg) {
        const auto caller=static_cast<TaskHandle_t>(arg);
        __real_initArduino();
        xTaskNotifyGive(caller);
        vTaskSuspend(nullptr);
        std::abort();
    };
    if (xTaskCreatePinnedToCoreWithCaps(start,"arduinoInit",8192,caller,
            uxTaskPriorityGet(caller),&worker,xPortGetCoreID(),
            MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT|MALLOC_CAP_DMA)!=pdPASS) {
        esp_rom_printf("Arduino startup: internal DRAM stack allocation failed\n");
        std::abort();
    }
    ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    // Both tasks are pinned to the calling core, so the worker is not running.
    vTaskDeleteWithCaps(worker);
}
