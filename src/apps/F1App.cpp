#include "apps/F1App.h"

#include <Arduino.h>
#include <algorithm>
#include <cstdio>
#include "SystemClock.h"
#include "apps/F1Screens.h"
#include "display/Text.h"
#include "net/HttpJson.h"

namespace {
    constexpr uint16_t MaxHostLength = 64;
    // Flags must show up quickly; MultiViewer is on the local network, so polling is cheap
    constexpr uint32_t PollIntervalMs = 1000;
    constexpr uint32_t RetryIntervalMs = 5000;
    constexpr uint16_t RequestTimeoutMs = 3000;
    // A few failed polls in a row are tolerated before the data is treated as gone
    constexpr int32_t StaleAfterMs = 15000;
    constexpr uint32_t TaskStackSize = 8 * 1024;

    // A new flag takes the whole screen this long, then moves to the bottom strip
    constexpr uint32_t FlagFullScreenMs = 5000;
    constexpr uint32_t FinishFullScreenMs = 10000;
    // The green flag's strip then goes away after this long; other flags keep theirs
    constexpr uint32_t GreenBandMs = 10000;
    // With both a flag and a pit lane closure, the strip switches between them this often
    constexpr uint32_t BandAlternateMs = 3000;

    // Overtakes and battles take the whole screen this long
    constexpr uint32_t EventMs = 5000;
    // One that had to wait longer than this for its turn is old news
    constexpr uint32_t EventExpiresMs = 12000;

    // How long a finished session stays up before the screens between sessions take over
    constexpr uint32_t FinalShownMs = 10 * 60 * 1000;

    void drawMessage(IDisplay& display, const std::string_view first, const std::string_view second,
                     const std::string_view third) {
        drawLines(display, {{first, Colors::White}, {second, Colors::Gray}, {third, Colors::Gray}});
    }

    /// Accepts a pasted URL like "http://192.168.1.20:10101/" and keeps only the host.
    std::string hostOf(const std::string_view text) {
        std::string host(text);
        host.erase(0, host.find_first_not_of(" \t"));
        const auto scheme = host.find("://");
        if (scheme != std::string::npos) host.erase(0, scheme + 3);
        const auto end = host.find_first_of(":/ \t");
        if (end != std::string::npos) host.erase(end);
        return host;
    }

    /// Whether a flag is announced full screen before moving to the strip.
    bool hasFullScreen(const F1::Flag flag, const F1::LiveState& state) {
        // The chequered flag is about the winner. In other sessions it only ends them, the strip is enough
        if (flag == F1::Flag::Chequered) return F1::isRace(state.kind) && !state.drivers.empty();
        return flag != F1::Flag::None;
    }

    int pagesFor(const size_t rows, const int32_t places) {
        const int shown = std::min(static_cast<int>(rows), static_cast<int>(places));
        return (shown + F1::RowsPerPage - 1) / F1::RowsPerPage;
    }
}

F1App::F1App() : _task("f1", TaskStackSize, [this] { poll(); }) {
    _task.setInterval(PollIntervalMs);
}

void F1App::settings(AppSettings& settings) {
    std::lock_guard lock(_mutex);

    const std::string host = _host;
    const int32_t port = _port;
    settings.text("host", "MultiViewer address (IP of the PC)", _host, MaxHostLength, hostOf);
    settings.number("port", "MultiViewer port", _port, 1, 65535);
    settings.select("places", "Places shown", _places,
                    {{"5", "Top 5"}, {"10", "Top 10"}, {"15", "Top 15"}, {"20", "Top 20"}, {"all", "Everyone"}});
    settings.select("gaps", "Gaps in a race", _gaps, {{"interval", "To the car ahead"}, {"leader", "To the leader"}});
    settings.toggle("alerts", "Show overtakes and battles full screen", _alerts);
    settings.select("screenSeconds", "Time per screen", _screenSeconds,
                    {{"10", "10 seconds"}, {"15", "15 seconds"}, {"20", "20 seconds"}, {"30", "30 seconds"}});
    settings.toggle("countdown", "Between sessions: countdown", _showCountdown);
    settings.toggle("track", "Between sessions: next track", _showTrack);
    settings.toggle("drivers", "Between sessions: driver standings", _showDrivers);
    settings.toggle("teams", "Between sessions: team standings", _showTeams);
    settings.toggle("result", "Between sessions: last race result", _showResult);

    if (_host == host && _port == port) return;
    startOver();
    _status = _host.empty() ? Status::NotConfigured : Status::Connecting;
    _task.runNow();
}

void F1App::startOver() {
    ++_generation;
    _answered = false;
    _flagKnown = false;
    _watcher.reset();
    _eventShown = false;
    _betweenShown = false;
}

bool F1App::isStale(const uint32_t nowMs) const {
    const int32_t age = F1::ageMs(_state, nowMs);
    // Far in the future is really weeks ago: millis() has gone more than half way round since
    return age > StaleAfterMs || age < -StaleAfterMs;
}

void F1App::activate() {
    {
        std::lock_guard lock(_mutex);
        // A flag that changed while another app was shown isn't new anymore
        startOver();
        _active = true;
        _season.setEnabled(true);
        // After a short look at another app the last data is still good; anything else has to be
        // asked for again first
        if (!_host.empty() && (_status != Status::Live || isStale(millis()))) _status = Status::Connecting;
    }
    _task.setEnabled(true);
}

void F1App::deactivate() {
    _task.setEnabled(false);
    std::lock_guard lock(_mutex);
    _active = false;
    _season.setEnabled(false);
}

void F1App::poll() {
    String url;
    std::string query;
    uint32_t generation;
    {
        std::lock_guard lock(_mutex);
        if (_host.empty()) return;
        url = "http://" + String(_host.c_str()) + ":" + String(_port) + "/api/graphql";
        // The last answer's session type decides how much to fetch, also from before the app was left:
        // without the drivers, practice and qualifying would start with "No laps yet"
        query = F1::buildQuery(&_state);
        generation = _generation;
    }

    JsonDocument body;
    body["query"] = query.c_str();
    String payload;
    serializeJson(body, payload);

    // Keep only what is displayed, so TimingData's per-driver details are never stored
    JsonDocument filter;
    F1::buildResponseFilter(filter);

    JsonDocument doc;
    HttpOptions options;
    options.timeoutMs = RequestTimeoutMs;
    const bool reached = postJson(url, payload, doc, &filter, options) == HTTP_CODE_OK;
    const uint32_t now = millis();

    F1::LiveState state;
    const bool live = reached && F1::parseLiveState(doc["data"], now, SystemClock::epochMs(), state);

    std::lock_guard lock(_mutex);
    if (generation != _generation) return;

    _answered |= reached;
    if (live) {
        _state = std::move(state);
        _status = Status::Live;
        _watcher.update(_state, now);
        // The first answer only tells which session it is: get the rest right away
        if (F1::buildQuery(&_state) != query) _task.runNow();
    } else if (reached) {
        // MultiViewer answered, but no live timing session is open
        _status = Status::NoSession;
    } else if (_status != Status::Live) {
        // Live data stays up until render() finds it stale
        _status = Status::Unreachable;
    }
    _task.setInterval(reached ? PollIntervalMs : RetryIntervalMs);
    // Nothing of it is shown during a session, which leaves the memory and network to the timing
    if (_active) _season.setEnabled(_status != Status::Live || F1::isOver(_state));
}

void F1App::render(IDisplay& display, const uint32_t nowMs) {
    std::lock_guard lock(_mutex);

    // Checked here because a poll that hangs or can't run wouldn't notice
    if (_status == Status::Live && isStale(nowMs)) _status = Status::Unreachable;
    if (_status != Status::Live) _flagKnown = false;

    const bool live = _status == Status::Live;
    if (!live || !F1::isOver(_state)) _overKnown = false;
    else if (!_overKnown) {
        _overKnown = true;
        _overSinceMs = nowMs;
    }
    // A finished session may stay open in MultiViewer for days
    const bool between = !live || (_overKnown && nowMs - _overSinceMs >= FinalShownMs);
    if (between && renderBetween(display, nowMs)) return;
    _betweenShown = false;

    char address[80];
    snprintf(address, sizeof(address), "%s:%ld", _host.c_str(), static_cast<long>(_port));

    switch (_status) {
        case Status::NotConfigured:
            drawMessage(display, "Set the MultiViewer", "address in the", "web UI");
            break;
        case Status::Connecting:
            drawMessage(display, "Connecting to", "MultiViewer...", address);
            break;
        case Status::Unreachable:
            drawMessage(display, "MultiViewer", "not reachable", address);
            break;
        case Status::NoSession:
            drawMessage(display, "No live session", "Open live timing", "in MultiViewer");
            break;
        case Status::Live:
            renderLive(display, nowMs);
            break;
    }
}

int32_t F1App::places() const {
    return _places == "all" ? F1::MaxDrivers : atoi(_places.c_str());
}

int F1App::screenAt(const uint32_t sinceMs, const uint32_t nowMs, const int count) const {
    return count > 1 ? static_cast<int>((nowMs - sinceMs) / (atoi(_screenSeconds.c_str()) * 1000) % count) : 0;
}

bool F1App::renderBetween(IDisplay& display, const uint32_t nowMs) {
    const std::shared_ptr<const F1::Season> season = _season.season();
    const int64_t epochMs = SystemClock::epochMs();
    const F1::Session* next = F1::nextSession(*season, epochMs);

    const int countdown = _showCountdown && next ? 1 : 0;
    const F1::Circuit* circuit = _showTrack ? F1::nextTrack(*season, epochMs) : nullptr;
    const int track = circuit ? 1 : 0;
    const int drivers = _showDrivers ? pagesFor(season->drivers.rows.size(), places()) : 0;
    const int teams = _showTeams ? pagesFor(season->teams.rows.size(), places()) : 0;
    const int result = _showResult ? pagesFor(season->lastRace.rows.size(), places()) : 0;
    const int count = countdown + track + drivers + teams + result;
    if (count == 0) return false;

    if (!_betweenShown) {
        _betweenShown = true;
        _betweenSinceMs = nowMs;
    }
    int screen = screenAt(_betweenSinceMs, nowMs, count);
    if (screen < countdown) {
        F1::drawCountdown(display, *season, *next, epochMs);
        return true;
    }
    screen -= countdown;
    if (screen < track) {
        F1::drawTrack(display, *circuit, *season, epochMs);
        return true;
    }
    screen -= track;
    if (screen < drivers) {
        F1::drawStandings(display, "DRIVERS", season->drivers, screen, *season, epochMs);
        return true;
    }
    screen -= drivers;
    if (screen < teams) {
        F1::drawStandings(display, "TEAMS", season->teams, screen, *season, epochMs);
        return true;
    }
    F1::drawResult(display, screen - teams, *season, epochMs);
    return true;
}

bool F1App::renderEvent(IDisplay& display, const uint32_t nowMs) {
    if (_eventShown && nowMs - _eventSinceMs < EventMs) {
        F1::drawEvent(display, _event);
        return true;
    }
    _eventShown = false;
    F1::RaceEvent event;
    while (_watcher.take(event)) {
        // The answer may be a little newer than this frame, which makes the difference negative
        if (!_alerts || static_cast<int32_t>(nowMs - event.atMs) > static_cast<int32_t>(EventExpiresMs)) continue;
        _event = std::move(event);
        _eventShown = true;
        _eventSinceMs = nowMs;
        F1::drawEvent(display, _event);
        return true;
    }
    return false;
}

void F1App::renderLive(IDisplay& display, const uint32_t nowMs) {
    using F1::Flag;
    using F1::SessionKind;

    const Flag flag = F1::currentFlag(_state);
    if (!_flagKnown) {
        // Whatever is out when the app starts showing isn't a change: no full screen, and a
        // green flag's strip is already over. Data from before the app was left doesn't tell what is
        // out now, so this waits for an answer
        _flagKnown = _answered;
        _flag = flag;
        _flagChangedMs = nowMs - FinishFullScreenMs - GreenBandMs;
    } else if (flag != _flag) {
        _flag = flag;
        _flagChangedMs = nowMs;
    }

    const uint32_t flagAge = nowMs - _flagChangedMs;
    const uint32_t fullScreenMs = flag == Flag::Chequered ? FinishFullScreenMs : FlagFullScreenMs;
    if (hasFullScreen(flag, _state) && flagAge < fullScreenMs) {
        // A flag matters more than what happened just before it
        _eventShown = false;
        if (flag == Flag::Chequered) F1::drawFinish(display, _state);
        else F1::drawFlagAlert(display, flag, _state);
        return;
    }
    if (renderEvent(display, nowMs)) return;

    const int page = screenAt(0, nowMs, pagesFor(_state.drivers.size(), places()));
    switch (_state.kind) {
        case SessionKind::Race:
        case SessionKind::Sprint:
            F1::drawRaceTable(display, _state, page, _gaps == "leader");
            break;
        case SessionKind::Practice:
        case SessionKind::Qualifying:
        case SessionKind::SprintQualifying:
            F1::drawTimesTable(display, _state, page, nowMs);
            break;
        case SessionKind::Unknown:
            F1::drawPlainSession(display, _state, nowMs);
            break;
    }

    const bool flagStrip = flag != Flag::None && (flag != Flag::Green || flagAge < FlagFullScreenMs + GreenBandMs);
    const F1::PitLane pit = F1::pitLane(_state);
    const bool pitStrip = pit != F1::PitLane::Open;
    if (flagStrip && (!pitStrip || nowMs / BandAlternateMs % 2 == 0)) {
        F1::drawFlagStrip(display, flag);
    } else if (pitStrip) {
        F1::drawPitStrip(display, pit);
    } else if (const F1::RaceEvent* battle = _watcher.battle()) {
        F1::drawBattleStrip(display, *battle);
    }
}
