#pragma once

#ifndef _HUB75DISPLAY_h
#define _HUB75DISPLAY_h

#include <memory>
#include "display/IDisplay.h"
#include "display/DisplayConfig.h"
#include "display/FrameMirror.h"
#include "display/Orientation.h"

class MatrixPanel_I2S_DMA;

/// IDisplay backed by a HUB75 panel on the Adafruit MatrixPortal S3,
/// driven by the ESP32-HUB75-MatrixPanel-DMA library.
/// Every drawing call is a safe no-op until begin() succeeds.
class Hub75Display final : public IDisplay {
public:
    Hub75Display();
    ~Hub75Display() override;

    Hub75Display(const Hub75Display&) = delete;
    Hub75Display& operator=(const Hub75Display&) = delete;

    /// Allocates the DMA buffers and starts refreshing the panel. Returns false if allocation fails.
    /// Call only once: the driver doesn't release its DMA channel when a panel is destroyed, so a
    /// second panel can't connect while the first one's channel keeps reading freed memory.
    bool begin(const DisplayConfig& config);

    [[nodiscard]] uint16_t width() const override;
    [[nodiscard]] uint16_t height() const override;

    void setPixel(int16_t x, int16_t y, Color color) override;
    void fill(Color color) override;
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, Color color) override;

    /// Capped at MaxBrightness.
    void setBrightness(uint8_t level);

    void present() override;

    /// Turns the image by 180° from the next drawing call on. Width and height stay the same, so
    /// apps don't notice; redraw the whole frame afterwards.
    void setOrientation(Orientation orientation);

    /// What the panel shows, for the web UI. Always the right way up, whichever way the panel hangs,
    /// and in the colours as drawn: brightness isn't applied.
    [[nodiscard]] FrameMirror& mirror() { return _mirror; }

private:
    /// The driver shows a new frame only once it's through with the one before, and doesn't say when. Drawing
    /// earlier would change a picture that is still on the panel, which shows as a flicker.
    void waitForSwap();

    std::unique_ptr<MatrixPanel_I2S_DMA> _panel;
    FrameMirror _mirror;
    DisplayConfig _config;
    Orientation _orientation = Orientation::Upright;
    bool _swapping = false;
    uint32_t _presentedMs = 0;
};

#endif
