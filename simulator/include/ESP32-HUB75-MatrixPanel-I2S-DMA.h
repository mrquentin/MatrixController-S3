#pragma once
#include <algorithm>
#include <cstdint>
#include "display/Color.h"
#include "display/DisplayConfig.h"

// The HUB75 driver as src/display/Hub75Display.cpp uses it, drawing into memory
enum gpio_num_t : int8_t {};
enum gpio_drive_cap_t { GPIO_DRIVE_CAP_0 };
inline void gpio_set_drive_capability(gpio_num_t, gpio_drive_cap_t) {}

struct HUB75_I2S_CFG {
    struct i2s_pins { int8_t r1, g1, b1, r2, g2, b2, a, b, c, d, e, lat, oe, clk; };
    enum clk_speed { HZ_15M };
    HUB75_I2S_CFG(uint16_t, uint16_t, uint16_t, i2s_pins) {}
    void setPixelColorDepthBits(uint8_t) {}
    bool double_buff = false;
    uint8_t min_refresh_rate = 60;
    clk_speed i2sspeed{};
};

class MatrixPanel_I2S_DMA {
public:
    /// What the panel lights up
    static inline Color shown[PanelWidth * PanelHeight];

    explicit MatrixPanel_I2S_DMA(const HUB75_I2S_CFG& config) : _doubleBuffer(config.double_buff) {}
    bool begin() { return true; }
    void setBrightness8(uint8_t) {}
    void drawPixelRGB888(int16_t x, int16_t y, uint8_t r, uint8_t g, uint8_t b) {
        target()[y * PanelWidth + x] = {r, g, b};
    }
    void fillScreenRGB888(uint8_t r, uint8_t g, uint8_t b) { fillRect(0, 0, PanelWidth, PanelHeight, r, g, b); }
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t r, uint8_t g, uint8_t b) {
        for (int row = y; row < y + h; ++row) std::fill_n(target() + row * PanelWidth + x, w, Color{r, g, b});
    }
    // The next frame starts from the one before, as the board's two buffers do
    void flipDMABuffer() {
        if (_doubleBuffer) std::swap_ranges(shown, shown + PanelWidth * PanelHeight, _back);
    }
    int calculated_refresh_rate = 0;

private:
    Color* target() { return _doubleBuffer ? _back : shown; }
    bool _doubleBuffer;
    Color _back[PanelWidth * PanelHeight]{};
};
