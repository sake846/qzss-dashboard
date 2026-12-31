#include "AquariumDisplay.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <algorithm>
#include <cstring>

#include "bg_images.h"
#include "bubbles.h"
#include "fastmath.h"
#include "gfx.h"
#include "light.h"
#include "renderer.h"
#include "rig.h"
#include "sim.h"

namespace {
constexpr uint32_t frameIntervalUs = 33333;
constexpr int displayWidth = 1280;
constexpr int displayHeight = 654;
constexpr int scale = 3;
constexpr int centerLeft = (displayWidth - FB_W * scale) / 2;
constexpr int centerRight = centerLeft + FB_W * scale;
constexpr int backgroundImageWidth = 320;
constexpr int tankTop = 66;
constexpr int cropTop = 11;
constexpr int sourceRows = displayHeight / scale;
struct BackgroundSample { uint16_t left=0,right=0; uint8_t blend=0; };

Sim aquarium;
M5Canvas backdrop(&M5.Display);
uint16_t* scaledFrame = nullptr;
BackgroundSample backgroundSamples[FB_W]{};
bool backgroundSamplesReady = false;
uint32_t previousFrameUs = 0;
bool initializationAttempted = false;
bool initialized = false;
bool firstDisplayFrame = true;
unsigned currentBackground = 0;
uint8_t previousDirtyTiles[DIRTY_TILE_COUNT] = {};
TaskHandle_t renderTask = nullptr;
TaskHandle_t renderCaller = nullptr;
const Sim* renderSim = nullptr;
int renderY0 = 0;
int renderY1 = 0;

void renderWorker(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        renderBand(*renderSim,renderY0,renderY1);
        xTaskNotifyGive(renderCaller);
    }
}

void renderAquariumFrame() {
    prepareRenderFrame(aquarium);
    if (!renderTask) {
        renderBand(aquarium,0,FB_H);
        return;
    }
    renderSim=&aquarium;
    renderY0=0;
    renderY1=FB_H/2;
    xTaskNotifyGive(renderTask);
    renderBand(aquarium,FB_H/2,FB_H);
    ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
}

bool loadAquariumBackground(unsigned pick) {
    if (!backgroundSamplesReady) {
        for (int x=0;x<FB_W;++x) {
            const uint32_t source=(static_cast<uint32_t>(x)*(backgroundImageWidth-1)*256u)/(FB_W-1);
            backgroundSamples[x]={static_cast<uint16_t>(source>>8),
                static_cast<uint16_t>(std::min<int>((source>>8)+1,backgroundImageWidth-1)),
                static_cast<uint8_t>(source&0xff)};
        }
        backgroundSamplesReady=true;
    }
    backdrop.fillScreen(TFT_BLACK);
    if (!backdrop.drawJpg(BG_IMAGES[pick].data, BG_IMAGES[pick].len, 0, 0)) return false;
    backdrop.readRect(0, 0, FB_W, FB_H, reinterpret_cast<lgfx::rgb565_t*>(BGBUF));
    for (int y = 0; y < FB_H; ++y) {
        uint16_t* row = BGBUF + static_cast<size_t>(y) * FB_W;
        uint16_t sourceRow[backgroundImageWidth];
        std::copy_n(row, backgroundImageWidth, sourceRow);
        for (int x = 0; x < FB_W; ++x) {
            const auto sample=backgroundSamples[x];
            const int blend=sample.blend;
            const uint16_t left = sourceRow[sample.left];
            const uint16_t right = sourceRow[sample.right];
            const int red = ((((left >> 11) & 0x1F) * (256 - blend)) + (((right >> 11) & 0x1F) * blend) + 128) >> 8;
            const int green = ((((left >> 5) & 0x3F) * (256 - blend)) + (((right >> 5) & 0x3F) * blend) + 128) >> 8;
            const int blue = (((left & 0x1F) * (256 - blend)) + ((right & 0x1F) * blend) + 128) >> 8;
            row[x] = static_cast<uint16_t>((red << 11) | (green << 5) | blue);
        }
    }
    currentBackground = pick;
    return true;
}

bool initializeAquarium() {
    if (initialized) return true;
    if (initializationAttempted) return false;
    initializationAttempted = true;

    const size_t framebufferBytes = static_cast<size_t>(FB_W) * FB_H * sizeof(uint16_t);
    FB = static_cast<uint16_t*>(heap_caps_malloc(framebufferBytes,
        MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!FB) FB = static_cast<uint16_t*>(heap_caps_malloc(framebufferBytes,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    BGBUF = static_cast<uint16_t*>(heap_caps_malloc(framebufferBytes,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    scaledFrame = static_cast<uint16_t*>(heap_caps_malloc(
        static_cast<size_t>(displayWidth) * displayHeight * sizeof(uint16_t),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!FB || !BGBUF || !scaledFrame) return false;

    backdrop.setPsram(true);
    backdrop.setColorDepth(16);
    if (!backdrop.createSprite(FB_W, FB_H)) return false;
    const unsigned pick = esp_random() % N_BG_IMAGES;
    if (!loadAquariumBackground(pick)) return false;

    fastMathInit();
    lightInit();
    lightPrepBackdrop();
    bubblesInit();
    if (!buildRigs()) return false;
    makeSim(aquarium);
    renderCaller=xTaskGetCurrentTaskHandle();
    const BaseType_t renderCore=xPortGetCoreID()==0?1:0;
    xTaskCreatePinnedToCore(renderWorker,"aquariumRender",8192,nullptr,1,&renderTask,renderCore);
    previousFrameUs = micros();
    initialized = true;
    return true;
}

uint16_t litBackgroundPixel(uint16_t pixel, int gain) {
    const int red = ((pixel >> 11) * gain) >> 8;
    const int green = (((pixel >> 5) & 0x3F) * gain) >> 8;
    const int blue = ((pixel & 0x1F) * gain) >> 8;
    const uint16_t lit = static_cast<uint16_t>((red << 11) | (green << 5) | blue);
    return static_cast<uint16_t>((lit << 8) | (lit >> 8));
}

void pushAquariumPixels() {
    auto& display = M5.Display;

    for (int row = 0; row < sourceRows; ++row) {
        const int sourceY = cropTop + row;
        const uint16_t* input = FB + static_cast<size_t>(sourceY) * FB_W;
        const uint16_t* background = BGBUF + static_cast<size_t>(sourceY) * FB_W;
        uint16_t* output = scaledFrame + static_cast<size_t>(row) * scale * displayWidth;
        for (int x = 0; x < centerLeft; ++x) {
            const int sourceX = std::min(FB_W-1,(centerLeft-1-x)/scale);
            output[x]=litBackgroundPixel(background[sourceX],lightGainAt(sourceX,sourceY));
        }
        for (int x = 0; x < FB_W; ++x) {
            const int destination=centerLeft+x*scale;
            output[destination]=input[x];
            output[destination+1]=input[x];
            output[destination+2]=input[x];
        }
        for (int x = 0; x < displayWidth-centerRight; ++x) {
            const int sourceX = std::max(0,FB_W-1-x/scale);
            output[centerRight+x]=litBackgroundPixel(background[sourceX],lightGainAt(sourceX,sourceY));
        }
        for (int dy = 1; dy < scale; ++dy)
            std::memcpy(output + static_cast<size_t>(dy) * displayWidth,
                        output, static_cast<size_t>(displayWidth) * sizeof(uint16_t));
    }
    display.pushImage(0,tankTop,displayWidth,displayHeight,
                      reinterpret_cast<const lgfx::swap565_t*>(scaledFrame));
}

int pushDirtyAquariumTiles() {
    constexpr int tilePixelWidth = DIRTY_TILE_W * scale;
    constexpr int tilePixelHeight = DIRTY_TILE_H * scale;
    static uint16_t tilePixels[tilePixelWidth * tilePixelHeight];
    int pushed = 0;

    for (int ty = 0; ty < DIRTY_TILE_ROWS; ++ty) {
        const int sourceY0 = std::max(ty * DIRTY_TILE_H, cropTop);
        const int sourceY1 = std::min((ty + 1) * DIRTY_TILE_H, cropTop + sourceRows);
        if (sourceY0 >= sourceY1) continue;
        for (int tx = 0; tx < DIRTY_TILE_COLS; ++tx) {
            const int index = ty * DIRTY_TILE_COLS + tx;
            const bool current = gDirtyTiles[0][index] || gDirtyTiles[1][index];
            if (!current && !previousDirtyTiles[index]) continue;

            const int sourceX0 = tx * DIRTY_TILE_W;
            const int sourceX1 = std::min(sourceX0 + DIRTY_TILE_W, FB_W);
            const int width = (sourceX1 - sourceX0) * scale;
            const int height = (sourceY1 - sourceY0) * scale;
            for (int sourceY = sourceY0; sourceY < sourceY1; ++sourceY) {
                const uint16_t* input = FB + static_cast<size_t>(sourceY) * FB_W;
                uint16_t* output = tilePixels + static_cast<size_t>(sourceY - sourceY0) * scale * width;
                for (int sourceX = sourceX0; sourceX < sourceX1; ++sourceX) {
                    const uint16_t pixel = __builtin_bswap16(input[sourceX]);
                    const int destination = (sourceX - sourceX0) * scale;
                    output[destination] = pixel;
                    output[destination + 1] = pixel;
                    output[destination + 2] = pixel;
                }
                for (int dy = 1; dy < scale; ++dy)
                    std::memcpy(output + static_cast<size_t>(dy) * width,
                                output, static_cast<size_t>(width) * sizeof(uint16_t));
            }

            M5.Display.pushImage(centerLeft + sourceX0 * scale,
                                 tankTop + (sourceY0 - cropTop) * scale,
                                 width, height,
                                 reinterpret_cast<const lgfx::swap565_t*>(tilePixels));
            previousDirtyTiles[index] = current ? 1 : 0;
            ++pushed;
        }
    }

    return pushed;
}
}

bool drawAquariumIdle() {
    if (!initializeAquarium()) return false;

    const uint32_t now = micros();
    if (now - previousFrameUs > 1000000) {
        firstDisplayFrame = true;
        std::memset(previousDirtyTiles, 0, sizeof(previousDirtyTiles));
    }
    const uint32_t elapsedUs = now - previousFrameUs;
    if (elapsedUs < frameIntervalUs && !firstDisplayFrame) return false;
    previousFrameUs = now;

    const uint32_t simStarted=micros();
    const float elapsed = std::min(elapsedUs / 1000000.0f, 0.15f);
    const int steps = std::max(1, static_cast<int>((elapsed + 0.0332f) / 0.0333f));
    const float step = elapsed / steps;
    for (int i = 0; i < steps; ++i) {
        bubblesStep(step);
        stepSim(aquarium, step);
    }
    const uint32_t simUs=micros()-simStarted;

    const uint32_t renderStarted=micros();
    dirtyTilesReset();
    renderAquariumFrame();
    const uint32_t renderUs=micros()-renderStarted;
    const uint32_t pushStarted=micros();
    int pushedTiles=0;
    if (firstDisplayFrame) {
        fbSwapBand(0, FB_H);
        pushAquariumPixels();
        for (int i = 0; i < DIRTY_TILE_COUNT; ++i)
            previousDirtyTiles[i] = gDirtyTiles[0][i] || gDirtyTiles[1][i];
        pushedTiles = DIRTY_TILE_COUNT;
        firstDisplayFrame = false;
    } else {
        pushedTiles=pushDirtyAquariumTiles();
    }
    const uint32_t pushUs=micros()-pushStarted;

#if defined(QZSS_ENABLE_AQUARIUM_PROFILE)
    static uint32_t profileStarted=now;
    static uint32_t profileFrames=0,profileSimUs=0,profileRenderUs=0,profilePushUs=0;
    static uint32_t profileTileSum=0;
    ++profileFrames;
    profileSimUs+=simUs;
    profileRenderUs+=renderUs;
    profilePushUs+=pushUs;
    profileTileSum+=pushedTiles;
    const uint32_t profileElapsed=now-profileStarted;
    if (profileElapsed>=5000000) {
        Serial.printf("[aquarium] %.1f fps | sim %.1f ms | render %.1f ms | dirty tiles %d | display %.1f ms\n",
            profileFrames*1000000.0f/profileElapsed,
            profileSimUs/1000.0f/profileFrames,
            profileRenderUs/1000.0f/profileFrames,
            profileTileSum/profileFrames,
            profilePushUs/1000.0f/profileFrames);
        profileStarted=now;
        profileFrames=profileSimUs=profileRenderUs=profilePushUs=profileTileSum=0;
    }
#else
    (void)simUs;
    (void)renderUs;
    (void)pushUs;
    (void)pushedTiles;
#endif
    return true;
}

void invalidateAquariumDisplay() {
    firstDisplayFrame = true;
    std::memset(previousDirtyTiles, 0, sizeof(previousDirtyTiles));
}

bool cycleAquariumBackground() {
    if (!initialized || N_BG_IMAGES < 2) return false;
    const unsigned candidate = esp_random() % (N_BG_IMAGES - 1);
    const unsigned next = candidate >= currentBackground ? candidate + 1 : candidate;
    if (!loadAquariumBackground(next)) return false;
    lightPrepBackdrop();
    invalidateAquariumDisplay();
    return true;
}
