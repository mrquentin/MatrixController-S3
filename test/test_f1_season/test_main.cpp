#include <unity.h>
#include "../FakeDisplay.h"
#include "../../apps/f1/F1Look.h"
#include "../../apps/f1/F1Season.h"

namespace {
    /// An answer as it is after the filter.
    JsonDocument filtered(const char* text, void (*writeFilter)(JsonDocument&)) {
        JsonDocument filter, doc;
        writeFilter(filter);
        TEST_ASSERT_FALSE(deserializeJson(doc, text, DeserializationOption::Filter(filter)));
        return doc;
    }
}

void setUp() {}
void tearDown() {}

// The answers below are the servers' own, cut down to a few entries

void test_sessions() {
    const JsonDocument doc = filtered(R"([
        {"session_key":2,"session_type":"Practice","session_name":"Practice 1","date_start":"2027-03-05T01:30:00+00:00","date_end":"2027-03-05T02:30:00+00:00","meeting_key":1310,"circuit_key":10,"is_cancelled":false},
        {"session_key":3,"session_name":"Practice 2","date_start":"2027-03-05T05:00:00+00:00","date_end":"2027-03-05T06:00:00+00:00","meeting_key":1310,"circuit_key":10,"is_cancelled":true},
        {"session_key":1,"session_type":"Practice","session_name":"Day 1","date_start":"2027-02-24T04:00:00+00:00","date_end":"2027-02-24T12:00:00+00:00","meeting_key":1309,"circuit_key":63,"is_cancelled":false}
    ])", F1::sessionsFilter);
    F1::Season season;
    TEST_ASSERT_TRUE(F1::parseSessions(doc.as<JsonVariantConst>(), season.sessions));
    TEST_ASSERT_EQUAL(2, season.sessions.size());

    const F1::Session* next = F1::nextSession(season, 0);
    TEST_ASSERT_EQUAL_STRING("DAY 1", next->name.c_str());
    TEST_ASSERT_EQUAL(1309, next->meetingKey);
    TEST_ASSERT_EQUAL(63, next->circuitKey);
    TEST_ASSERT_TRUE(next->startMs == 1803441600000);
    // It stays the next one until its end
    TEST_ASSERT_TRUE(F1::nextSession(season, next->endMs - 1) == next);
    TEST_ASSERT_EQUAL_STRING("FP1", F1::nextSession(season, next->endMs)->name.c_str());
    TEST_ASSERT_NULL(F1::nextSession(season, INT64_MAX));

    // Nothing in the answer: keeps what is known
    const JsonDocument none = filtered(R"({"detail":"No results found."})", F1::sessionsFilter);
    TEST_ASSERT_FALSE(F1::parseSessions(none.as<JsonVariantConst>(), season.sessions));
    TEST_ASSERT_EQUAL(2, season.sessions.size());
}

void test_session_names() {
    TEST_ASSERT_EQUAL_STRING("FP3", F1::shortSessionName("Practice 3").c_str());
    TEST_ASSERT_EQUAL_STRING("SPRINT QUALI", F1::shortSessionName("Sprint Qualifying").c_str());
    TEST_ASSERT_EQUAL_STRING("QUALIFYING", F1::shortSessionName("Qualifying").c_str());
    TEST_ASSERT_EQUAL_STRING("RACE", F1::shortSessionName("Race").c_str());
}

void test_track_winner() {
    const JsonDocument doc = filtered(R"({"MRData":{"limit":"1","offset":"42","total":"43","RaceTable":{"circuitId":"interlagos","Races":[
        {"season":"2024","round":"21","raceName":"Brazilian Grand Prix","Results":[{"number":"1","position":"1","Driver":{"driverId":"perez","familyName":"Pérez"}}]}]}}})",
                                      F1::winnersFilter);
    F1::TrackWinner winner;
    int total = 0;
    TEST_ASSERT_TRUE(F1::parseWinners(doc.as<JsonVariantConst>(), total, winner));
    TEST_ASSERT_EQUAL(43, total);
    TEST_ASSERT_EQUAL_STRING("PEREZ", winner.name.c_str());
    TEST_ASSERT_EQUAL(2024, winner.year);

    // A new circuit has no winner, which isn't a failure. An answer without the list is
    F1::TrackWinner none;
    const JsonDocument empty = filtered(R"({"MRData":{"total":"0","RaceTable":{"Races":[]}}})", F1::winnersFilter);
    TEST_ASSERT_TRUE(F1::parseWinners(empty.as<JsonVariantConst>(), total, none));
    TEST_ASSERT_EQUAL(0, total);
    TEST_ASSERT_TRUE(none.name.empty());
    const JsonDocument error = filtered(R"({"detail":"Not found."})", F1::winnersFilter);
    TEST_ASSERT_FALSE(F1::parseWinners(error.as<JsonVariantConst>(), total, none));
}

void test_next_track() {
    F1::Season season;
    TEST_ASSERT_NULL(F1::nextTrack(season, 0));
    F1::Session session;
    session.endMs = 1000;
    session.meetingKey = 5;
    session.circuitKey = 63;
    season.sessions.push_back(session);
    // The meeting isn't known yet
    TEST_ASSERT_NULL(F1::nextTrack(season, 0));
    season.meeting = {5, "PRE-SEASON TESTING", "BRN"};
    TEST_ASSERT_NULL(F1::nextTrack(season, 0));
    season.meeting.name = "BAHRAIN GP";
    TEST_ASSERT_NOT_NULL(F1::nextTrack(season, 0));
    TEST_ASSERT_EQUAL_STRING("SAKHIR", F1::nextTrack(season, 0)->name);
    season.sessions[0].circuitKey = 9999;
    TEST_ASSERT_NULL(F1::nextTrack(season, 0));
}

void test_meeting() {
    const JsonDocument doc = filtered(R"([{"meeting_key":1296,"meeting_name":"São Paulo Grand Prix","location":"São Paulo","country_code":"BRA"}])",
                                      F1::meetingFilter);
    F1::Meeting meeting;
    TEST_ASSERT_TRUE(F1::parseMeeting(doc.as<JsonVariantConst>(), meeting));
    TEST_ASSERT_EQUAL_STRING("SAO PAULO GP", meeting.name.c_str());
    TEST_ASSERT_EQUAL_STRING("BRA", meeting.country.c_str());
}

void test_driver_standings_and_moves() {
    const auto parse = [](const char* text) {
        F1::Standings standings;
        TEST_ASSERT_TRUE(F1::parseStandings(filtered(text, F1::standingsFilter).as<JsonVariantConst>(), standings));
        return standings;
    };
    F1::Standings now = parse(R"({"MRData":{"StandingsTable":{"season":"2026","round":"23","StandingsLists":[{"season":"2026","round":"23","DriverStandings":[
        {"position":"1","points":"442","wins":"10","Driver":{"driverId":"antonelli","code":"ANT","familyName":"Antonelli","nationality":"Italian"},"Constructors":[{"constructorId":"mercedes","name":"Mercedes"}]},
        {"position":"2","points":"91.5","wins":"0","Driver":{"driverId":"lawson","code":"LAW","familyName":"Lawson","nationality":"New Zealander"},"Constructors":[{"constructorId":"rb"},{"constructorId":"red_bull"}]},
        {"position":"3","points":"14","wins":"0","Driver":{"driverId":"hulkenberg","code":"HUL","familyName":"Hülkenberg","nationality":"German"},"Constructors":[{"constructorId":"audi"}]}
    ]}]}}})");
    TEST_ASSERT_EQUAL(2026, now.season);
    TEST_ASSERT_EQUAL(23, now.round);
    TEST_ASSERT_EQUAL(3, now.rows.size());
    TEST_ASSERT_EQUAL_STRING("442", now.rows[0].points.c_str());
    TEST_ASSERT_EQUAL_STRING("NZL", now.rows[1].country.c_str());
    TEST_ASSERT_TRUE(now.rows[1].pointsValue == 91.5f);
    // The team they drive for now
    TEST_ASSERT_EQUAL_HEX32(F1::findTeam("red_bull")->color, now.rows[1].teamColor);
    TEST_ASSERT_EQUAL_STRING("HULKENBERG", now.rows[2].name.c_str());

    F1::Standings before = now;
    std::swap(before.rows[0], before.rows[1]);
    before.rows.pop_back();
    F1::compareStandings(before, now);
    TEST_ASSERT_EQUAL(1, now.rows[0].moved);
    TEST_ASSERT_EQUAL(-1, now.rows[1].moved);
    TEST_ASSERT_EQUAL(0, now.rows[2].moved);  // new, so didn't move
}

void test_team_standings() {
    const JsonDocument doc = filtered(R"({"MRData":{"StandingsTable":{"StandingsLists":[{"season":"2026","round":"23","ConstructorStandings":[
        {"position":"1","points":"116","Constructor":{"constructorId":"rb","name":"RB F1 Team","nationality":"Italian"}},
        {"position":"2","points":"3","Constructor":{"constructorId":"new","name":"New F1 Team"}}
    ]}]}}})", F1::standingsFilter);
    F1::Standings standings;
    TEST_ASSERT_TRUE(F1::parseStandings(doc.as<JsonVariantConst>(), standings));
    TEST_ASSERT_EQUAL_STRING("RACING BULLS", standings.rows[0].name.c_str());
    TEST_ASSERT_EQUAL_STRING("NEW", standings.rows[1].name.c_str());
}

void test_no_standings_before_the_first_race() {
    const JsonDocument doc = filtered(R"({"MRData":{"total":"0","StandingsTable":{"season":"2027","round":null,"StandingsLists":[]}}})",
                                      F1::standingsFilter);
    F1::Standings standings;
    standings.season = 2026;
    TEST_ASSERT_FALSE(F1::parseStandings(doc.as<JsonVariantConst>(), standings));
    TEST_ASSERT_EQUAL(2026, standings.season);
}

void test_result() {
    const JsonDocument doc = filtered(R"({"MRData":{"RaceTable":{"season":"2026","round":"23","Races":[{"raceName":"Abu Dhabi Grand Prix","Results":[
        {"position":"1","positionText":"1","points":"25","Driver":{"code":"VER","familyName":"Verstappen","nationality":"Dutch"},"Constructor":{"constructorId":"red_bull"},"grid":"4","laps":"58","status":"Finished","Time":{"millis":"5256635","time":"1:27:36.635"}},
        {"position":"2","positionText":"2","points":"18","Driver":{"code":"PIA","familyName":"Piastri","nationality":"Australian"},"Constructor":{"constructorId":"mclaren"},"grid":"5","laps":"58","status":"Finished","Time":{"time":"+1.672"}},
        {"position":"3","positionText":"3","points":"0","Driver":{"familyName":"Sainz","nationality":"Spanish"},"Constructor":{"constructorId":"williams"},"grid":"15","laps":"57","status":"Lapped","Time":{"time":"+25.512"}},
        {"position":"4","positionText":"R","points":"0","Driver":{"code":"LIN","familyName":"Lindblad","nationality":"British"},"Constructor":{"constructorId":"rb"},"grid":"9","laps":"3","status":"Retired"}
    ]}]}}})", F1::resultFilter);
    F1::RaceResult result;
    TEST_ASSERT_TRUE(F1::parseResult(doc.as<JsonVariantConst>(), result));
    TEST_ASSERT_EQUAL_STRING("ABU DHABI GP", result.race.c_str());
    TEST_ASSERT_EQUAL_STRING("WINNER", result.rows[0].gap.c_str());
    TEST_ASSERT_EQUAL(4, result.rows[0].gridPosition);
    TEST_ASSERT_EQUAL_STRING("+1.672", result.rows[1].gap.c_str());
    TEST_ASSERT_EQUAL_STRING("+1 LAP", result.rows[2].gap.c_str());
    TEST_ASSERT_EQUAL_STRING("SAI", result.rows[2].code.c_str());
    TEST_ASSERT_EQUAL_STRING("DNF", result.rows[3].gap.c_str());
}

void test_forecast() {
    JsonDocument doc;
    deserializeJson(doc, R"({"hourly":{"time":["2026-12-28T13:00"],"temperature_2m":[21.1],"precipitation_probability":[40]}})");
    F1::Forecast forecast;
    TEST_ASSERT_TRUE(F1::parseForecast(doc.as<JsonVariantConst>(), forecast));
    TEST_ASSERT_EQUAL(40, forecast.rainChance);
    deserializeJson(doc, R"({"error":true,"reason":"out of allowed range"})");
    TEST_ASSERT_FALSE(F1::parseForecast(doc.as<JsonVariantConst>(), forecast));
}

void test_plain_capitals() {
    TEST_ASSERT_EQUAL_STRING("PEREZ", F1::plainCapitals("Pérez").c_str());
    TEST_ASSERT_EQUAL_STRING("SAO PAULO", F1::plainCapitals("São Paulo").c_str());
    TEST_ASSERT_EQUAL_STRING("RAIKKONEN ?", F1::plainCapitals("Räikkönen 赛").c_str());
    // Cut off in the middle of a letter
    TEST_ASSERT_EQUAL_STRING("P?", F1::plainCapitals("P\xC3").c_str());
}

void test_country_flags() {
    FakeDisplay display(128, 64);
    TEST_ASSERT_TRUE(F1::drawCountryFlag(display, 10, 10, "ITA"));
    TEST_ASSERT_EQUAL(F1::CountryFlagWidth * F1::CountryFlagHeight, display.litPixels());
    for (const char* unknown : {"", "XXX"}) TEST_ASSERT_FALSE(F1::drawCountryFlag(display, 0, 0, unknown));
    // Every country the look-ups can give has a picture
    for (const char* driver : {"ANT", "VER", "HAM", "LEC", "PIA", "GAS", "LAW", "COL", "BOR", "HUL", "SAI", "ALB", "TSU", "STR", "BOT", "PER"}) {
        TEST_ASSERT_TRUE_MESSAGE(F1::drawCountryFlag(display, 0, 0, F1::countryOfDriver(driver)), driver);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_sessions);
    RUN_TEST(test_session_names);
    RUN_TEST(test_track_winner);
    RUN_TEST(test_next_track);
    RUN_TEST(test_meeting);
    RUN_TEST(test_driver_standings_and_moves);
    RUN_TEST(test_team_standings);
    RUN_TEST(test_no_standings_before_the_first_race);
    RUN_TEST(test_result);
    RUN_TEST(test_forecast);
    RUN_TEST(test_plain_capitals);
    RUN_TEST(test_country_flags);
    return UNITY_END();
}
