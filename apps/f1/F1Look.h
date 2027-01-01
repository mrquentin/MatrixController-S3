#pragma once

#ifndef _F1LOOK_h
#define _F1LOOK_h

#include <cstdint>
#include <string>
#include <string_view>
#include "display/IDisplay.h"

/// What the F1 screens need to know about countries, drivers and teams that the timing data doesn't say.
namespace F1 {
    constexpr int32_t CountryFlagWidth = 9;
    constexpr int32_t CountryFlagHeight = 5;

    /// Draws a country's flag. country is a code as used by F1 and the IOC ("GBR", "MON", "UAE").
    /// Returns false, drawing nothing, for one without a picture.
    bool drawCountryFlag(IDisplay& display, int32_t x, int32_t y, std::string_view country, uint8_t scale = 1);

    /// The country code of a nationality as Jolpica gives it, e.g. "Dutch" is "NED". Empty if unknown.
    const char* countryOfNationality(std::string_view nationality);

    /// The country code of a driver by three-letter code, for when the timing data leaves it out. Empty if unknown.
    const char* countryOfDriver(std::string_view code);

    struct Team {
        const char* id;     // Jolpica's constructorId
        const char* name;   // at most 12 characters
        uint32_t color;
    };
    /// nullptr for a team that isn't known.
    const Team* findTeam(std::string_view id);

    struct Circuit {
        int key;            // F1's circuit key, also used by OpenF1
        const char* id;     // Jolpica's circuitId
        const char* name;   // at most 14 characters
        float latitude;
        float longitude;
        // As formula1.com gives them. The record is the fastest lap of a race on the current layout
        const char* length; // in km
        int laps;
        const char* record;
        const char* recordBy;
        int recordYear;
    };
    /// nullptr for a circuit that isn't known.
    const Circuit* findCircuit(int key);

    /// Capitals without accents, which is all the small font has: "São Paulo" becomes "SAO PAULO".
    std::string plainCapitals(std::string_view text);
}

#endif
