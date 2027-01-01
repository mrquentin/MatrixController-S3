#include <Arduino.h>
#include <algorithm>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include "display/Hub75Display.h"
#include "Log.h"

namespace {
    // Adafruit MatrixPortal S3 HUB75 connector wiring. The board labels its color pins
    // R1/G1/B1 = 42/41/40 and R2/G2/B2 = 38/39/37, but our panel takes its color inputs in a
    // different order (sending red lit blue, green lit red, blue lit green), so the color pins
    // are reassigned here to keep Color values true RGB.
    constexpr HUB75_I2S_CFG::i2s_pins MatrixPortalS3Pins = {
        41, 40, 42,          // R1, G1, B1
        39, 37, 38,          // R2, G2, B2
        45, 36, 48, 35, 21,  // A, B, C, D, E
        47, 14, 2            // LAT, OE, CLK
    };

    // The driver sets every HUB75 pin to maximum drive strength. The resulting sharp edges
    // radiate enough noise to cripple WiFi on the MatrixPortal, and 8 MHz doesn't need them.
    constexpr gpio_drive_cap_t Hub75DriveStrength = GPIO_DRIVE_CAP_0;

    // The driver's default of 60 Hz looks steady to the eye, but phone cameras read the image line
    // by line and see diagonal stripes (the setup QR code can't be scanned). The driver gets there by
    // shortening the darkest colour bits, not by raising the clock, so WiFi isn't affected.
    // The setting is a uint8_t, so 255 is the most that can be asked.
    constexpr uint8_t MinRefreshRateHz = 240;

    void reduceDriveStrength(const HUB75_I2S_CFG::i2s_pins& pins) {
        const int8_t all[] = {pins.r1, pins.g1, pins.b1, pins.r2, pins.g2, pins.b2,
                              pins.a, pins.b, pins.c, pins.d, pins.e, pins.lat, pins.oe, pins.clk};
        for (const int8_t pin : all) {
            if (pin >= 0) gpio_set_drive_capability(static_cast<gpio_num_t>(pin), Hub75DriveStrength);
        }
    }
}

// The mirror only gets PSRAM: internal memory is short, and WiFi and the panel need it
Hub75Display::Hub75Display()
    : _mirror([](const size_t bytes) { return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }) {}

// Defined here because MatrixPanel_I2S_DMA is only a complete type in this file
Hub75Display::~Hub75Display() = default;

bool Hub75Display::begin(const DisplayConfig& config) {
    _config = config;
    _config.brightness = std::min(config.brightness, MaxBrightness);

    HUB75_I2S_CFG cfg(PanelWidth, PanelHeight, 1, MatrixPortalS3Pins);
    cfg.double_buff = config.doubleBuffer;
    cfg.min_refresh_rate = MinRefreshRateHz;
    if (config.fastRefresh) {
        // 2 bits is the driver's minimum. Each row then takes 3 time slots instead of 255, and the
        // faster clock halves them again; at reduced drive strength WiFi still copes at 16 MHz
        cfg.setPixelColorDepthBits(2);
        cfg.i2sspeed = HUB75_I2S_CFG::HZ_15M;
    }

    _panel = std::make_unique<MatrixPanel_I2S_DMA>(cfg);
    if (!_panel->begin()) {
        LOGF("HUB75 init failed for %ux%u (double buffer: %d), not enough DMA memory?\n",
                     PanelWidth, PanelHeight, config.doubleBuffer);
        _panel.reset();
        return false;
    }

    reduceDriveStrength(MatrixPortalS3Pins);
    _panel->setBrightness8(_config.brightness);
    clear();
    present();

    LOGF("HUB75 ready: %ux%u, brightness %u, double buffer: %d, refresh %d Hz\n",
                 PanelWidth, PanelHeight, _config.brightness, config.doubleBuffer,
                 _panel->calculated_refresh_rate);
    return true;
}

uint16_t Hub75Display::width() const {
    return PanelWidth;
}

uint16_t Hub75Display::height() const {
    return PanelHeight;
}

void Hub75Display::setPixel(const int16_t x, const int16_t y, const Color color) {
    if (!_panel || x < 0 || y < 0 || x >= PanelWidth || y >= PanelHeight) return;
    if (_swapping) waitForSwap();
    _mirror.setPixel(x, y, color);
    if (_orientation == Orientation::UpsideDown) {
        _panel->drawPixelRGB888(PanelWidth - 1 - x, PanelHeight - 1 - y, color.r, color.g, color.b);
    } else {
        _panel->drawPixelRGB888(x, y, color.r, color.g, color.b);
    }
}

void Hub75Display::fill(const Color color) {
    if (!_panel) return;
    if (_swapping) waitForSwap();
    _mirror.fill(color);
    _panel->fillScreenRGB888(color.r, color.g, color.b);
}

void Hub75Display::fillRect(const int16_t x, const int16_t y, const int16_t w, const int16_t h, const Color color) {
    if (!_panel) return;

    // The driver's fast rect fill doesn't handle empty or off-screen rects
    const Span span = clip(x, y, w, h);
    if (span.empty()) return;
    if (_swapping) waitForSwap();
    _mirror.fillRect(span.x0, span.y0, span.x1, span.y1, color);

    const int32_t left = _orientation == Orientation::UpsideDown ? PanelWidth - span.x1 : span.x0;
    const int32_t top = _orientation == Orientation::UpsideDown ? PanelHeight - span.y1 : span.y0;
    _panel->fillRect(static_cast<int16_t>(left), static_cast<int16_t>(top),
                     static_cast<int16_t>(span.x1 - span.x0), static_cast<int16_t>(span.y1 - span.y0),
                     color.r, color.g, color.b);
}

void Hub75Display::setBrightness(const uint8_t level) {
    _config.brightness = std::min(level, MaxBrightness);
    if (_panel) _panel->setBrightness8(_config.brightness);
}

void Hub75Display::setOrientation(const Orientation orientation) {
    _orientation = orientation;
}

void Hub75Display::present() {
    if (!_panel) return;
    // Ignored by the driver when double buffering is off
    _panel->flipDMABuffer();
    _presentedMs = millis();
    _swapping = _config.doubleBuffer && _panel->calculated_refresh_rate > 0;
    _mirror.present(_presentedMs);
}

void Hub75Display::waitForSwap() {
    _swapping = false;
    // One whole refresh, rounded up, and one more as millis() may have been about to change
    const uint32_t refreshMs = 1000 / _panel->calculated_refresh_rate + 2;
    while (millis() - _presentedMs < refreshMs) delay(1);
}
