#include <climits>
#include <cstring>
#include <vector>
#include "display/Shapes.h"
#include "display/Text.h"
#include "matrix/Http.h"
#include "matrix/MatrixApp.h"

/// Does what its settings say, most of which the controller has to survive. See ui/simulator/packages.test.ts
class TestApp final : public App {
public:
    [[nodiscard]] const char* id() const override { return "test"; }
    [[nodiscard]] const char* name() const override { return "Test"; }

    void settings(AppSettings& settings) override {
        settings.text("does", "Does", _does, 32);
        settings.text("url", "URL", _url, 200);
        settings.text("host", "Host", _host, 64);
        if (_does == "own host") _host = "192.168.1.1";
        if (_does == "loop in settings") while (true) spin();
    }

    void activate() override {
        if (_url.empty()) return;
        _status = 0;
        Http::getJson(_url, [this](const int status, const Json& answer) {
            _status = status;
            // Nothing in here may fail, whatever the answer is
            for (const Json& item : answer["a"]["b"][size_t{3}]) _status += item.key().size();
            if (_does == "read forever") while (true) if (answer["current"].isNull()) break;
        });
    }

    void render(IDisplay& display, const uint32_t nowMs) override {
        if (_does == "abort early" && nowMs < 100) abort();
        if (_does == "loop") while (true) spin();
        if (_does == "draw forever") while (true) display.fill(Colors::Red);
        if (_does == "recurse") recurse(1);
        if (_does == "null") *reinterpret_cast<volatile int*>(0xFFFFFFF0) = 1;
        if (_does == "allocate") while (true) _memory.emplace_back(100'000);
        if (_does == "abort") abort();
        // Hardly any instructions for a lot of work
        if (_does == "copy forever") {
            _memory.emplace_back(200'000);
            while (true) memset(_memory[0].data(), static_cast<int>(nowMs), _memory[0].size());
        }
        if (_does == "ask forever") while (true) Http::getJson("https://example.com/", [](int, const Json&) {});
        if (_does == "draw far away") {
            constexpr int32_t Far[] = {INT_MIN, INT_MIN + 1, -40000, 40000, INT_MAX};
            for (const int32_t a : Far) {
                for (const int32_t b : Far) {
                    drawLine(display, a, b, b, a, Colors::Red);
                    drawCircle(display, a, b, INT_MAX, Colors::Red);
                    fillCircle(display, 0, 0, a, Colors::Red);
                    drawText(display, a, b, "far", Colors::Red, Fonts::Font5x7, 255);
                    display.setPixel(static_cast<int16_t>(a), static_cast<int16_t>(b), Colors::Red);
                    display.fillRect(static_cast<int16_t>(a), static_cast<int16_t>(b), -5, 32767, Colors::Red);
                }
            }
        }
        char text[32];
        snprintf(text, sizeof(text), "status %d", _status);
        drawTextCentered(display, 20, text, Colors::White);
    }

private:
    static void spin() { static volatile int count; count = count + 1; }
    static int recurse(const int depth) {
        volatile char used[64];
        memset(const_cast<char*>(used), depth, sizeof(used));
        return recurse(depth + 1) + used[0];
    }

    std::string _does;
    std::string _url;
    std::string _host;
    int _status = -1;
    std::vector<std::vector<char>> _memory;
};

MATRIX_APP(TestApp)
