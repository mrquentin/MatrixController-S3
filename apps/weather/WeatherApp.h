#pragma once

#ifndef _WEATHERAPP_h
#define _WEATHERAPP_h

#include <string>
#include "apps/App.h"
#include "matrix/PeriodicJob.h"

/// Current weather and today's high/low for a city, from Open-Meteo (free, no API key).
/// The city name is turned into coordinates with Open-Meteo's geocoding service, and the
/// weather is refreshed in the background while the app is shown.
class WeatherApp final : public App {
public:
    WeatherApp();

    [[nodiscard]] const char* id() const override { return "weather"; }
    [[nodiscard]] const char* name() const override { return "Weather"; }

    void settings(AppSettings& settings) override;

    void activate() override;
    void deactivate() override;
    void render(IDisplay& display, uint32_t nowMs) override;

private:
    enum class Status : uint8_t { NoCity, Loading, CityNotFound, Unavailable, Ready };

    struct Settings {
        std::string city;
        std::string country;  // optional ISO 3166-1 alpha-2 code to pick the right city
        std::string units = "celsius";
        int32_t refreshMinutes = 15;

        [[nodiscard]] bool fahrenheit() const { return units == "fahrenheit"; }
        /// Same place and units, so the weather already shown still applies
        [[nodiscard]] bool sameData(const Settings& other) const {
            return city == other.city && country == other.country && units == other.units;
        }
    };

    struct Location {
        std::string name;
        float latitude = 0;
        float longitude = 0;
    };

    struct Weather {
        float temperature = 0;
        float high = 0;
        float low = 0;
        int code = 0;
        bool isDay = true;
        int humidity = 0;
        float wind = 0;
    };

    // The refresh: finds the city if it isn't known yet, then fetches its weather
    void refresh();
    void findCity();
    void fetchWeather();
    void fail(Status status);
    void finish(bool retry);

    /// Sets the time to the next refresh from the current settings.
    void updateInterval();

    void renderReady(IDisplay& display) const;

    PeriodicJob _job;

    Settings _settings;
    uint32_t _generation = 0;  // bumped when a setting change makes the shown data outdated
    bool _retrying = false;    // the last refresh failed, so the next one comes sooner
    Status _status = Status::NoCity;
    Weather _weather;
    std::string _place;

    // What the refresh underway is for. Its result is dropped if the settings change meanwhile
    Settings _asked;
    uint32_t _askedGeneration = 0;

    // The city lookup is kept until the city setting changes
    Location _location;
    std::string _locationCity;
    std::string _locationCountry;
    bool _hasLocation = false;
};

#endif
