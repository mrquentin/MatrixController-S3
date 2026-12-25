#include "apps/F1Look.h"

#include <cctype>

namespace F1 {
    namespace {
        struct CountryFlag {
            const char* country;
            const char* pixels;  // 9 x 5, see colorOf()
        };

        constexpr CountryFlag CountryFlags[] = {
            {"ARG", "SSSSSSSSS" "SSSSSSSSS" "WWWWYWWWW" "SSSSSSSSS" "SSSSSSSSS"},
            {"AUS", "RWRBBBBBB" "WRWBBBWBB" "RWRBBWBBB" "BBBBBBBWB" "BWBBBWBBB"},
            {"AUT", "RRRRRRRRR" "RRRRRRRRR" "WWWWWWWWW" "RRRRRRRRR" "RRRRRRRRR"},
            {"AZE", "SSSSSSSSS" "SSSSSSSSS" "RRRWWRRRR" "GGGGGGGGG" "GGGGGGGGG"},
            {"BEL", "KKKYYYRRR" "KKKYYYRRR" "KKKYYYRRR" "KKKYYYRRR" "KKKYYYRRR"},
            {"BRA", "GGGGYGGGG" "GGYYBYYGG" "GYYBBBYYG" "GGYYBYYGG" "GGGGYGGGG"},
            {"BRN", "WWRRRRRRR" "WWWRRRRRR" "WWRRRRRRR" "WWWRRRRRR" "WWRRRRRRR"},
            {"CAN", "RRWWWWWRR" "RRWWRWWRR" "RRWRRRWRR" "RRWWRWWRR" "RRWWWWWRR"},
            {"CHN", "RYRYRRRRR" "YYYRYRRRR" "RYRRYRRRR" "RRRYRRRRR" "RRRRRRRRR"},
            {"DEN", "RRWRRRRRR" "RRWRRRRRR" "WWWWWWWWW" "RRWRRRRRR" "RRWRRRRRR"},
            {"ESP", "RRRRRRRRR" "YYYYYYYYY" "YYRYYYYYY" "YYYYYYYYY" "RRRRRRRRR"},
            {"FIN", "WWBWWWWWW" "WWBWWWWWW" "BBBBBBBBB" "WWBWWWWWW" "WWBWWWWWW"},
            {"FRA", "BBBWWWRRR" "BBBWWWRRR" "BBBWWWRRR" "BBBWWWRRR" "BBBWWWRRR"},
            {"GBR", "RBBWRWBBR" "BRBWRWBRB" "RRRRRRRRR" "BRBWRWBRB" "RBBWRWBBR"},
            {"GER", "KKKKKKKKK" "KKKKKKKKK" "RRRRRRRRR" "YYYYYYYYY" "YYYYYYYYY"},
            {"HUN", "RRRRRRRRR" "RRRRRRRRR" "WWWWWWWWW" "GGGGGGGGG" "GGGGGGGGG"},
            {"ITA", "GGGWWWRRR" "GGGWWWRRR" "GGGWWWRRR" "GGGWWWRRR" "GGGWWWRRR"},
            {"JPN", "WWWWWWWWW" "WWWRRRWWW" "WWWRRRWWW" "WWWRRRWWW" "WWWWWWWWW"},
            {"KSA", "GGGGGGGGG" "GWWWWWWWG" "GGGGGGGGG" "GGWWWWWGG" "GGGGGGGGG"},
            {"MEX", "GGGWWWRRR" "GGGWWWRRR" "GGGWOWRRR" "GGGWWWRRR" "GGGWWWRRR"},
            {"MON", "RRRRRRRRR" "RRRRRRRRR" "RRRRRRRRR" "WWWWWWWWW" "WWWWWWWWW"},
            {"NED", "RRRRRRRRR" "RRRRRRRRR" "WWWWWWWWW" "BBBBBBBBB" "BBBBBBBBB"},
            {"NZL", "RWRBBBBBB" "WRWBBBRBB" "RWRBBRBRB" "BBBBBBBBB" "BBBBBBRBB"},
            {"POR", "GGGGRRRRR" "GGGYYRRRR" "GGGYYRRRR" "GGGYYRRRR" "GGGGRRRRR"},
            {"QAT", "WWMMMMMMM" "WWWMMMMMM" "WWMMMMMMM" "WWWMMMMMM" "WWMMMMMMM"},
            {"SGP", "RWRWRRRRR" "WRRRWRRRR" "RWRWRRRRR" "WWWWWWWWW" "WWWWWWWWW"},
            {"SWE", "BBYBBBBBB" "BBYBBBBBB" "YYYYYYYYY" "BBYBBBBBB" "BBYBBBBBB"},
            {"THA", "RRRRRRRRR" "WWWWWWWWW" "BBBBBBBBB" "WWWWWWWWW" "RRRRRRRRR"},
            {"TUR", "RRRRRRRRR" "RRWWRRRRR" "RWRRRWRRR" "RRWWRRRRR" "RRRRRRRRR"},
            {"UAE", "RRGGGGGGG" "RRGGGGGGG" "RRWWWWWWW" "RRKKKKKKK" "RRKKKKKKK"},
            {"USA", "BWBWRRRRR" "WBWBWWWWW" "BWBWRRRRR" "WWWWWWWWW" "RRRRRRRRR"},
        };

        Color colorOf(const char letter) {
            switch (letter) {
                case 'R': return {225, 0, 20};
                case 'G': return {0, 150, 50};
                case 'B': return {0, 40, 190};
                case 'S': return {70, 160, 255};
                case 'Y': return {255, 205, 0};
                case 'O': return {150, 90, 20};
                case 'M': return {140, 10, 50};
                case 'W': return {230, 230, 230};
                default: return Colors::Black;
            }
        }

        struct Mapping {
            const char* from;
            const char* country;
        };

        constexpr Mapping Nationalities[] = {
            {"American", "USA"},   {"Argentine", "ARG"},   {"Australian", "AUS"},     {"Austrian", "AUT"},
            {"Belgian", "BEL"},    {"Brazilian", "BRA"},   {"British", "GBR"},        {"Canadian", "CAN"},
            {"Chinese", "CHN"},    {"Danish", "DEN"},      {"Dutch", "NED"},          {"Finnish", "FIN"},
            {"French", "FRA"},     {"German", "GER"},      {"Italian", "ITA"},        {"Japanese", "JPN"},
            {"Mexican", "MEX"},    {"Monegasque", "MON"},  {"New Zealander", "NZL"},  {"Portuguese", "POR"},
            {"Spanish", "ESP"},    {"Swedish", "SWE"},     {"Thai", "THA"},
        };

        // Everyone who raced in 2026
        constexpr Mapping Drivers[] = {
            {"ALB", "THA"}, {"ALO", "ESP"}, {"ANT", "ITA"}, {"BEA", "GBR"}, {"BOR", "BRA"}, {"BOT", "FIN"},
            {"CAM", "BRA"}, {"COL", "ARG"}, {"GAS", "FRA"}, {"HAD", "FRA"}, {"HAM", "GBR"}, {"HIR", "JPN"},
            {"HUL", "GER"}, {"LAW", "NZL"}, {"LEC", "MON"}, {"LIN", "GBR"}, {"NOR", "GBR"}, {"OCO", "FRA"},
            {"PER", "MEX"}, {"PIA", "AUS"}, {"RUS", "GBR"}, {"SAI", "ESP"}, {"STR", "CAN"}, {"TSU", "JPN"},
            {"VER", "NED"},
        };

        constexpr Team Teams[] = {
            {"alpine", "ALPINE", 0x00A1E8},           {"aston_martin", "ASTON MARTIN", 0x229971},
            {"audi", "AUDI", 0xF50537},               {"cadillac", "CADILLAC", 0xAAAAAD},
            {"ferrari", "FERRARI", 0xE8002D},         {"haas", "HAAS", 0xDEE1E2},
            {"mclaren", "MCLAREN", 0xFF8000},         {"mercedes", "MERCEDES", 0x27F4D2},
            {"rb", "RACING BULLS", 0x6692FF},         {"red_bull", "RED BULL", 0x3671FF},
            {"williams", "WILLIAMS", 0x1868DB},
        };

        constexpr Circuit Circuits[] = {
            {2, 52.0786f, -1.0169f},    // Silverstone
            {4, 47.5789f, 19.2486f},    // Hungaroring
            {7, 50.4372f, 5.9714f},     // Spa-Francorchamps
            {9, 30.1328f, -97.6411f},   // Austin
            {10, -37.8497f, 144.968f},  // Melbourne
            {12, 2.7608f, 101.738f},    // Kuala Lumpur
            {14, -23.7036f, -46.6997f}, // Interlagos
            {15, 41.57f, 2.2611f},      // Catalunya
            {19, 47.2197f, 14.7647f},   // Spielberg
            {22, 43.7347f, 7.4206f},    // Monaco
            {23, 45.5f, -73.5228f},     // Montreal
            {39, 45.6156f, 9.2811f},    // Monza
            {46, 34.8431f, 136.541f},   // Suzuka
            {49, 31.3389f, 121.22f},    // Shanghai
            {55, 52.3888f, 4.5409f},    // Zandvoort
            {59, 40.9517f, 29.405f},    // Istanbul
            {61, 1.2914f, 103.864f},    // Singapore
            {63, 26.0325f, 50.5106f},   // Sakhir
            {65, 19.4042f, -99.0907f},  // Mexico City
            {70, 24.4672f, 54.6031f},   // Yas Marina
            {144, 40.3725f, 49.8533f},  // Baku
            {147, 37.227f, -8.6267f},   // Portimao
            {149, 21.6319f, 39.1044f},  // Jeddah
            {150, 25.49f, 51.4542f},    // Lusail
            {151, 25.9581f, -80.2389f}, // Miami
            {152, 36.1147f, -115.173f}, // Las Vegas
            {153, 40.4653f, -3.6153f},  // Madrid
        };

        template <size_t Count>
        const char* lookUp(const Mapping (&mappings)[Count], const std::string_view text) {
            for (const Mapping& mapping : mappings) if (text == mapping.from) return mapping.country;
            return "";
        }

        /// The letter under an accent, for U+00C0 to U+00FF. '\0' for the few that aren't an accented letter.
        char withoutAccent(const unsigned char low) {
            static constexpr char Letters[] = "AAAAAAACEEEEIIIIDNOOOOO\0OUUUUYTS";
            static_assert(sizeof(Letters) == 32 + 1);
            return low == 0xBF ? 'Y' : Letters[low & 0x1F];
        }
    }

    bool drawCountryFlag(IDisplay& display, const int32_t x, const int32_t y, const std::string_view country,
                         const uint8_t scale) {
        for (const CountryFlag& flag : CountryFlags) {
            if (country != flag.country) continue;
            for (int32_t i = 0; i < CountryFlagWidth * CountryFlagHeight; ++i) {
                display.fillRect(static_cast<int16_t>(x + i % CountryFlagWidth * scale),
                                 static_cast<int16_t>(y + i / CountryFlagWidth * scale), scale, scale,
                                 colorOf(flag.pixels[i]));
            }
            return true;
        }
        return false;
    }

    const char* countryOfNationality(const std::string_view nationality) { return lookUp(Nationalities, nationality); }
    const char* countryOfDriver(const std::string_view code) { return lookUp(Drivers, code); }

    const Team* findTeam(const std::string_view id) {
        for (const Team& team : Teams) if (id == team.id) return &team;
        return nullptr;
    }

    const Circuit* findCircuit(const int key) {
        for (const Circuit& circuit : Circuits) if (circuit.key == key) return &circuit;
        return nullptr;
    }

    std::string plainCapitals(const std::string_view text) {
        std::string plain;
        for (size_t i = 0; i < text.size(); ++i) {
            const auto c = static_cast<unsigned char>(text[i]);
            if (c < 0x80) {
                plain += static_cast<char>(toupper(c));
            } else if (c == 0xC3 && i + 1 < text.size()) {
                // U+00C0 to U+00FF: the accented letters of the names in F1
                if (const char letter = withoutAccent(static_cast<unsigned char>(text[++i]))) plain += letter;
            } else if ((c & 0xC0) == 0xC0) {
                plain += '?';
            }
        }
        return plain;
    }
}
