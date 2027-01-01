// The app's side of the border with the controller: what it exports, and the display, clock and network
// on top of what the controller offers (Host.h).

#include <map>
#include <string>
#include <utility>
#include <ArduinoJson.h>
#include "Host.h"
#include "display/Shapes.h"
#include "display/Text.h"
#include "matrix/Clock.h"
#include "matrix/Http.h"
#include "matrix/MatrixApp.h"
#include "matrix/PeriodicJob.h"

#define MATRIX_EXPORT(name) extern "C" __attribute__((export_name(#name)))

namespace {
    /// The panel. The controller clears it before a frame and shows it afterwards.
    class Panel final : public IDisplay {
    public:
        [[nodiscard]] uint16_t width() const override { return _width; }
        [[nodiscard]] uint16_t height() const override { return _height; }
        void setPixel(const int16_t x, const int16_t y, const Color color) override { hostSetPixel(x, y, color.toHex()); }
        void fill(const Color color) override { hostFill(color.toHex()); }
        void fillRect(const int16_t x, const int16_t y, const int16_t w, const int16_t h, const Color color) override {
            hostFillRect(x, y, w, h, color.toHex());
        }
        void present() override {}

    private:
        const uint16_t _width = static_cast<uint16_t>(hostWidth());
        const uint16_t _height = static_cast<uint16_t>(hostHeight());
    };

    std::map<int32_t, Http::Done>& waiting() {
        static std::map<int32_t, Http::Done> requests;
        return requests;
    }

    /// What the controller passes to an export goes in here
    std::string& input() {
        static std::string buffer;
        return buffer;
    }

    void returnJson(const JsonDocument& doc) {
        std::string json;
        serializeJson(doc, json);
        hostResult(json.data(), json.size());
    }

    void request(JsonDocument& details, const std::string& url, Http::Done done, const JsonDocument* filter,
                 const uint16_t timeoutMs) {
        details["url"] = url;
        details["timeout"] = timeoutMs;
        if (filter) details["filter"] = *filter;
        std::string json;
        serializeJson(details, json);
        waiting()[hostHttpRequest(json.data(), json.size())] = std::move(done);
    }
}

// ---- Exports ----

/// Makes room for size bytes of input for the next call
MATRIX_EXPORT(app_input) char* appInput(const size_t size) {
    input().resize(size);
    return input().data();
}

MATRIX_EXPORT(app_describe) void appDescribe() {
    App& app = matrixApp();
    JsonDocument doc;
    char api[16];
    snprintf(api, sizeof(api), "%d.%d", MatrixApiMajor, MatrixApiMinor);
    doc["api"] = api;
    doc["id"] = app.id();
    doc["name"] = app.name();
    AppSettings schema = AppSettings::describe(doc["schema"].to<JsonArray>());
    app.settings(schema);
    AppSettings values = AppSettings::read(doc["config"].to<JsonObject>());
    app.settings(values);
    returnJson(doc);
}

/// Input: settings to change, as JSON. Returns all of them, as they are now
MATRIX_EXPORT(app_configure) void appConfigure() {
    JsonDocument doc;
    deserializeJson(doc, input());
    AppSettings changes = AppSettings::write(doc.as<JsonObjectConst>());
    matrixApp().settings(changes);
    doc.clear();
    AppSettings applied = AppSettings::read(doc.to<JsonObject>());
    matrixApp().settings(applied);
    returnJson(doc);
}

MATRIX_EXPORT(app_activate) void appActivate() { matrixApp().activate(); }
MATRIX_EXPORT(app_deactivate) void appDeactivate() { matrixApp().deactivate(); }

/// Called before every frame, and while the app isn't shown if it has requests underway
MATRIX_EXPORT(app_step) void appStep(const uint32_t nowMs) { PeriodicJob::runDue(nowMs); }
/// Asks for all data again
MATRIX_EXPORT(app_refresh) void appRefresh() { PeriodicJob::runAll(); }

MATRIX_EXPORT(app_http_done) void appHttpDone(const int32_t request, const int32_t status) {
    const auto found = waiting().find(request);
    if (found == waiting().end()) return;
    const Http::Done done = std::move(found->second);
    waiting().erase(found);

    done(status, Json(status == Http::Ok ? 1 : 0));
}

MATRIX_EXPORT(app_render) void appRender(const uint32_t nowMs) {
    static Panel panel;
    matrixApp().render(panel, nowMs);
}

// ---- Drawing: the controller has fast versions of these. There is only one display to draw on ----

namespace Fonts {
    // The controller has these glyphs, apps only need the sizes. Font4x5 is drawn here instead (drawText)
    const Font Font5x7{5, 7, 1, ' ', '~', nullptr};
}

namespace {
    /// For fonts that the controller doesn't have. Looks the same as its drawText().
    void drawGlyphs(int32_t x, const int32_t y, const std::string_view text, const Color color, const Font& font,
                    const int32_t scale) {
        for (const char c : text) {
            const uint8_t* glyph = font.columns + ((c >= font.first && c <= font.last ? c : '?') - font.first) * font.glyphWidth;
            for (int32_t column = 0; column < font.glyphWidth; ++column) {
                // The pixels below each other at once, for fewer calls
                for (int32_t from = 0, to; from < font.glyphHeight; from = to + 1) {
                    for (to = from; to < font.glyphHeight && (glyph[column] & (1 << to));) ++to;
                    if (to > from) hostFillRect(x + column * scale, y + from * scale, scale, (to - from) * scale, color.toHex());
                }
            }
            x += font.advance() * scale;
        }
    }
}

int32_t drawText(IDisplay&, const int32_t x, const int32_t y, const std::string_view text, const Color color,
                 const Font& font, uint8_t scale) {
    if (scale == 0) scale = 1;
    if (font.columns) drawGlyphs(x, y, text, color, font, scale);
    else hostDrawText(x, y, text.data(), text.size(), color.toHex(), scale);
    return x + static_cast<int32_t>(text.size()) * font.advance() * scale;
}

void drawLine(IDisplay&, const int32_t x0, const int32_t y0, const int32_t x1, const int32_t y1, const Color color) {
    hostDrawLine(x0, y0, x1, y1, color.toHex());
}
void drawCircle(IDisplay&, const int32_t cx, const int32_t cy, const int32_t radius, const Color color) {
    hostDrawCircle(cx, cy, radius, color.toHex());
}
void fillCircle(IDisplay&, const int32_t cx, const int32_t cy, const int32_t radius, const Color color) {
    hostFillCircle(cx, cy, radius, color.toHex());
}

// ---- Time ----

namespace Clock {
    uint32_t millis() { return hostMillis(); }
    int64_t epochMs() { return hostEpochMs(); }

    tm localTime(const int64_t epochSeconds) {
        int32_t fields[9];
        hostLocalTime(epochSeconds, fields);
        tm local{};
        local.tm_sec = fields[0];
        local.tm_min = fields[1];
        local.tm_hour = fields[2];
        local.tm_mday = fields[3];
        local.tm_mon = fields[4];
        local.tm_year = fields[5];
        local.tm_wday = fields[6];
        local.tm_yday = fields[7];
        local.tm_isdst = fields[8];
        return local;
    }

    int64_t toEpoch(const tm& local) {
        const int32_t fields[9] = {local.tm_sec, local.tm_min, local.tm_hour, local.tm_mday, local.tm_mon,
                                   local.tm_year, 0, 0, -1};
        return hostToEpoch(fields);
    }
}

// ---- Network ----

namespace Http {
    void getJson(const std::string& url, Done done, const JsonDocument* filter, const uint16_t timeoutMs) {
        JsonDocument details;
        request(details, url, std::move(done), filter, timeoutMs);
    }

    void postJson(const std::string& url, const JsonDocument& body, Done done, const JsonDocument* filter,
                  const uint16_t timeoutMs) {
        JsonDocument details;
        std::string text;
        serializeJson(body, text);
        details["body"] = text;
        request(details, url, std::move(done), filter, timeoutMs);
    }

    std::string urlEncode(const std::string_view text) {
        static constexpr char Hex[] = "0123456789ABCDEF";
        std::string encoded;
        for (const char character : text) {
            const auto c = static_cast<unsigned char>(character);
            if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                c == '-' || c == '_' || c == '.' || c == '~') {
                encoded += character;
            } else {
                encoded += '%';
                encoded += Hex[c >> 4];
                encoded += Hex[c & 0x0F];
            }
        }
        return encoded;
    }
}
