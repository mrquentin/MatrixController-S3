#include "display/ScrollingText.h"

#include <cmath>
#include "display/Text.h"

void ScrollingText::setText(const std::string_view text) {
    if (text == _text) return;
    _text = text;
    restart();
}

void ScrollingText::restart() {
    _started = false;
}

void ScrollingText::setColor(const Color color) {
    _color = color;
}

void ScrollingText::setY(const int32_t y) {
    _y = y;
}

void ScrollingText::setSpeed(const float pixelsPerSecond) {
    _speed = pixelsPerSecond;
}

void ScrollingText::setFont(const Font& font, const uint8_t scale) {
    _font = &font;
    _scale = scale == 0 ? 1 : scale;
}

void ScrollingText::draw(IDisplay& display, const uint32_t nowMs) {
    if (!_started) {
        _travelled = 0;
        _lastMs = nowMs;
        _started = true;
    }

    // From the right edge until the text has fully left the screen. What goes beyond that counts
    // towards the next round, so late frames don't hold the text back
    const double cycle = (display.width() + textWidth(_text, *_font, _scale)) * 1000.0;
    _travelled = std::fmod(_travelled + static_cast<double>(_speed) * (nowMs - _lastMs), cycle);
    _lastMs = nowMs;

    const auto x = static_cast<int32_t>(std::floor(display.width() - _travelled / 1000.0));
    drawText(display, x, _y, _text, _color, *_font, _scale);
}
