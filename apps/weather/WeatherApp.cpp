#include "WeatherApp.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <string_view>
#include "WeatherIcons.h"
#include "display/Shapes.h"
#include "display/Text.h"
#include "matrix/Http.h"
#include "matrix/MatrixApp.h"

MATRIX_APP(WeatherApp)

namespace {
    constexpr uint16_t MaxCityLength = 64;
    // After a network error, try again sooner than the normal refresh interval
    constexpr uint32_t RetryIntervalMs = 60 * 1000;

    constexpr Color HighColor{255, 140, 40};
    constexpr Color LowColor{80, 160, 255};

    uint32_t minutesToMs(const int32_t minutes) {
        return static_cast<uint32_t>(minutes) * 60 * 1000;
    }

    std::string trimmed(const std::string_view text) {
        std::string value(text);
        const auto first = value.find_first_not_of(" \t");
        if (first == std::string::npos) return {};
        const auto last = value.find_last_not_of(" \t");
        return value.substr(first, last - first + 1);
    }

    /// Keeps a valid two-letter country code (uppercased), anything else becomes "no country".
    std::string countryCode(const std::string_view text) {
        std::string code = trimmed(text);
        if (code.size() != 2 || !isalpha(static_cast<unsigned char>(code[0])) ||
            !isalpha(static_cast<unsigned char>(code[1]))) {
            return {};
        }
        for (char& c : code) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        return code;
    }

    /// Rounded to whole degrees; lroundf returns an integer, so -0.3 shows as "0", not "-0".
    void formatTemperature(char* out, const size_t size, const float value) {
        snprintf(out, size, "%ld", lroundf(value));
    }

    /// Draws a temperature followed by a degree ring. Returns its width.
    int32_t drawTemperature(IDisplay& display, const int32_t x, const int32_t y, const float value,
                            const Color color, const uint8_t scale, const bool draw = true) {
        char text[8];
        formatTemperature(text, sizeof(text), value);
        const int32_t textEnd = x + textWidth(text, Fonts::Font5x7, scale);
        const int32_t radius = scale > 1 ? 2 : 1;
        if (draw) {
            drawText(display, x, y, text, color, Fonts::Font5x7, scale);
            drawCircle(display, textEnd + 1 + radius, y + radius, radius, color);
        }
        return textEnd + 1 + 2 * radius + 1 - x;
    }

    void drawMessage(IDisplay& display, const std::string_view first, const std::string_view second = {}) {
        drawLines(display, {{first, Colors::White}, {second, Colors::Gray}});
    }
}

WeatherApp::WeatherApp() : _job([this] { refresh(); }) {
    updateInterval();
}

void WeatherApp::updateInterval() {
    _job.setInterval(_retrying ? RetryIntervalMs : minutesToMs(_settings.refreshMinutes));
}

void WeatherApp::settings(AppSettings& settings) {
    const Settings before = _settings;
    settings.text("city", "City", _settings.city, MaxCityLength, trimmed);
    settings.text("country", "Country code (optional, e.g. FR)", _settings.country, 2, countryCode);
    settings.select("units", "Units", _settings.units,
                    {{"celsius", "Celsius (°C, km/h)"}, {"fahrenheit", "Fahrenheit (°F, mph)"}});
    settings.number("refreshMinutes", "Refresh every (minutes)", _settings.refreshMinutes, 5, 180);

    if (!_settings.sameData(before)) {
        ++_generation;
        _status = _settings.city.empty() ? Status::NoCity : Status::Loading;
        _job.runNow();
    }
    // Last: a shorter interval may be over already, and that run mustn't come before the one asked for above
    if (_settings.refreshMinutes != before.refreshMinutes) updateInterval();
}

void WeatherApp::activate() {
    _job.setEnabled(true);
}

void WeatherApp::deactivate() {
    _job.setEnabled(false);
}

void WeatherApp::refresh() {
    _asked = _settings;
    _askedGeneration = _generation;
    if (_asked.city.empty()) {
        _job.done();
    } else if (!_hasLocation || _asked.city != _locationCity || _asked.country != _locationCountry) {
        findCity();
    } else {
        fetchWeather();
    }
}

void WeatherApp::finish(const bool retry) {
    _retrying = retry;
    updateInterval();
    _job.done();
}

void WeatherApp::fail(const Status status) {
    finish(status == Status::Unavailable);
    // Results are dropped if the settings changed while the request was running
    if (_askedGeneration != _generation) return;
    // A failed refresh keeps showing the last weather rather than an error
    if (status == Status::CityNotFound || _status != Status::Ready) _status = status;
}

void WeatherApp::findCity() {
    std::string url = "https://geocoding-api.open-meteo.com/v1/search?count=1&language=en&format=json&name=";
    url += Http::urlEncode(_asked.city);
    if (!_asked.country.empty()) {
        url += "&countryCode=";
        url += _asked.country;
    }

    JsonDocument filter;
    filter["results"][0]["name"] = true;
    filter["results"][0]["latitude"] = true;
    filter["results"][0]["longitude"] = true;

    Http::getJson(url, [this](const int status, const Json& answer) {
        if (status != Http::Ok) return fail(Status::Unavailable);
        // No "results" at all means nothing matched
        const Json result = answer["results"][size_t{0}];
        if (result.isNull()) return fail(Status::CityNotFound);

        _location.name = result["name"].text(_asked.city.c_str());
        _location.latitude = result["latitude"].number();
        _location.longitude = result["longitude"].number();
        _locationCity = _asked.city;
        _locationCountry = _asked.country;
        _hasLocation = true;
        fetchWeather();
    }, &filter);
}

void WeatherApp::fetchWeather() {
    char url[384];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,is_day"
             "&daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto%s",
             _location.latitude, _location.longitude,
             _asked.fahrenheit() ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");

    Http::getJson(url, [this](const int status, const Json& answer) {
        const Json current = answer["current"];
        if (status != Http::Ok || current.isNull()) return fail(Status::Unavailable);

        finish(false);
        if (_askedGeneration != _generation) return;
        _weather.temperature = current["temperature_2m"].number();
        _weather.humidity = static_cast<int>(current["relative_humidity_2m"].integer());
        _weather.code = static_cast<int>(current["weather_code"].integer(-1));
        _weather.wind = current["wind_speed_10m"].number();
        _weather.isDay = current["is_day"].integer(1) == 1;
        _weather.high = answer["daily"]["temperature_2m_max"][size_t{0}].number(_weather.temperature);
        _weather.low = answer["daily"]["temperature_2m_min"][size_t{0}].number(_weather.temperature);
        _place = _location.name;
        _status = Status::Ready;
    });
}

void WeatherApp::render(IDisplay& display, uint32_t) {
    switch (_status) {
        case Status::NoCity:
            drawMessage(display, "Set a city", "in the web UI");
            break;
        case Status::Loading:
            drawMessage(display, "Loading weather...");
            break;
        case Status::CityNotFound:
            drawMessage(display, "City not found", _settings.city);
            break;
        case Status::Unavailable:
            drawMessage(display, "Weather", "unavailable");
            break;
        case Status::Ready:
            renderReady(display);
            break;
    }
}

void WeatherApp::renderReady(IDisplay& display) const {
    const auto width = static_cast<int32_t>(display.width());

    drawTextCentered(display, 1, _place, Colors::Silver);

    constexpr int32_t RowTop = 12;
    constexpr int32_t IconX = 4;
    drawWeatherIcon(display, IconX, RowTop, _weather.code, _weather.isDay);
    drawTemperature(display, IconX + WeatherIconSize + 6, RowTop + 2, _weather.temperature, Colors::White, 3);

    const int32_t highWidth = drawTemperature(display, 0, 0, _weather.high, HighColor, 1, false);
    const int32_t lowWidth = drawTemperature(display, 0, 0, _weather.low, LowColor, 1, false);
    drawTemperature(display, width - 2 - highWidth, RowTop + 3, _weather.high, HighColor, 1);
    drawTemperature(display, width - 2 - lowWidth, RowTop + 14, _weather.low, LowColor, 1);

    drawTextCentered(display, 41, describeWeather(_weather.code), Colors::White);

    char details[32];
    snprintf(details, sizeof(details), "%d%%  %ld %s", _weather.humidity, lroundf(_weather.wind),
             _settings.fahrenheit() ? "mph" : "km/h");
    drawTextCentered(display, 53, details, Colors::Gray);
}
