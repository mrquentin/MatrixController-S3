"""Turn a past race into a recording for the browser simulator, with data from OpenF1 (https://openf1.org).

    python simulator/openf1.py 11436 race.jsonl

The number is OpenF1's session_key; https://api.openf1.org/v1/sessions?year=2026&session_type=Race lists them.
The recording has what MultiViewer would have sent, as far as the firmware reads it and OpenF1 knows it: the
order, gaps, laps, pit stops, tyres and race control messages. See "F1 recordings" in README.md.
"""
import argparse
import bisect
import datetime
import json
import time
import urllib.error
import urllib.request

API = "https://api.openf1.org/v1/"
STEP_MS = 2000
# From shortly before the start until the last cars are in
BEFORE_MS = 60_000
AFTER_MS = 180_000
# How long the timing marks a car as just out of the pits. A guess, OpenF1 doesn't tell
PIT_OUT_MS = 5000
MESSAGE_FIELDS = {"Flag": "flag", "Scope": "scope", "Sector": "sector", "Message": "message", "Lap": "lap_number"}


def fetch(endpoint, **query):
    parameters = "&".join(f"{key}={value}" for key, value in query.items())
    for attempt in range(4):
        try:
            with urllib.request.urlopen(f"{API}{endpoint}?{parameters}", timeout=60) as answer:
                return json.load(answer)
        except urllib.error.HTTPError as error:
            if error.code != 429 or attempt == 3:
                raise
            time.sleep(2 ** attempt)  # it only takes a few requests per second


def ms(text):
    return round(datetime.datetime.fromisoformat(text).timestamp() * 1000)


class Timeline:
    """The latest of some dated values at a given time."""

    def __init__(self, entries):
        entries = sorted(entries, key=lambda entry: entry[0])
        self.times = [when for when, _ in entries]
        self.values = [value for _, value in entries]

    def at(self, when, default=None):
        index = bisect.bisect_right(self.times, when)
        return self.values[index - 1] if index else default


def gap(value):
    """As in F1's timing: "+1.234", "1L" for a lap, "" for none."""
    if value is None:
        return ""
    if isinstance(value, str):
        return value.strip("+").split()[0] + "L"
    return f"+{value:.3f}"


def convert(session_key):
    session = fetch("sessions", session_key=session_key)[0]
    meeting = fetch("meetings", meeting_key=session["meeting_key"])[0]
    query = {"session_key": session_key}
    drivers = {d["driver_number"]: d for d in fetch("drivers", **query)}
    laps = fetch("laps", **query)
    pits = fetch("pit", **query)
    stints = fetch("stints", **query)
    messages = sorted(fetch("race_control", **query), key=lambda m: m["date"])
    positions, intervals = fetch("position", **query), fetch("intervals", **query)
    retired = {r["driver_number"] for r in fetch("session_result", **query) if r["dnf"]}
    # The grid belongs to the qualifying session before it
    grids = [g for g in fetch("starting_grid", meeting_key=session["meeting_key"]) if g["session_key"] < session_key]
    latest = max((g["session_key"] for g in grids), default=None)
    grid = {g["driver_number"]: g["position"] for g in grids if g["session_key"] == latest}

    def of(entries, number):
        return [entry for entry in entries if entry["driver_number"] == number and entry.get("date", True)]

    def status_at(part, default):
        return next((ms(m["date"]) for m in messages if part in m["message"]), default)

    start = status_at("SESSION STARTED", ms(session["date_start"]))
    finish = status_at("SESSION FINISHED", ms(session["date_end"]))
    position = {n: Timeline((ms(p["date"]), p["position"]) for p in of(positions, n)) for n in drivers}
    interval = {n: Timeline((ms(i["date"]), i) for i in of(intervals, n)) for n in drivers}
    lap_starts = {n: sorted((ms(lap["date_start"]), lap["lap_number"]) for lap in laps
                            if lap["driver_number"] == n and lap["date_start"]) for n in drivers}
    lap = {n: Timeline(starts) for n, starts in lap_starts.items()}
    leader_laps = {}
    for starts in lap_starts.values():
        for when, number in starts:
            leader_laps[number] = min(when, leader_laps.get(number, when))
    leader_lap = Timeline((when, number) for number, when in leader_laps.items())
    visits = {n: [(ms(p["date"]) - round((p["lane_duration"] or 0) * 1000), ms(p["date"])) for p in of(pits, n)] for n in drivers}
    # A car that is out counts as stopped from two minutes after it began its last lap
    out = {n: lap_starts[n][-1][0] + 120_000 for n in retired if n in drivers and lap_starts[n]}

    def track_status(when):
        status = "1"
        for message in messages:
            if ms(message["date"]) > when:
                break
            text = message["message"]
            if "VIRTUAL SAFETY CAR DEPLOYED" in text: status = "6"
            elif "VIRTUAL SAFETY CAR ENDING" in text: status = "7"
            elif "SAFETY CAR DEPLOYED" in text: status = "4"
            elif message["flag"] == "RED": status = "5"
            elif message["flag"] in ("GREEN", "CLEAR") and message["scope"] == "Track": status = "1"
        return status

    def line(number, when):
        gaps = interval[number].at(when, {})
        seen = visits[number]
        return {
            "Position": str(position[number].at(when, 0)),
            "GapToLeader": gap(gaps.get("gap_to_leader")), "IntervalToPositionAhead": {"Value": gap(gaps.get("interval"))},
            "InPit": any(entry <= when < leave for entry, leave in seen),
            "PitOut": any(leave <= when < leave + PIT_OUT_MS for _, leave in seen),
            "NumberOfPitStops": sum(entry <= when for entry, _ in seen),
            "Retired": when >= out.get(number, float("inf")), "Stopped": False,
        }

    def tyres(number, when):
        on = lap[number].at(when, 1)
        # A stint starts with the lap out of the pits, but the new tyres are on before that lap is counted
        used = [s for s in sorted(of(stints, number), key=lambda s: s["stint_number"]) if (s["lap_start"] or 0) <= on]
        return {"GridPos": str(grid.get(number, "")), "Stints": [
            {"Compound": s["compound"] or "UNKNOWN",
             "TotalLaps": (s["tyre_age_at_start"] or 0) + max(0, min(on - 1, s["lap_end"] or on) - s["lap_start"] + 1)}
            for s in used]}

    names = {str(n): {"Tla": d["name_acronym"], "LastName": d["last_name"], "CountryCode": d["country_code"] or "",
                      "TeamColour": d["team_colour"]} for n, d in drivers.items()}
    total = max(leader_laps)
    for when in range(start - BEFORE_MS, finish + AFTER_MS, STEP_MS):
        yield {"t": when, "response": {"data": {
            "f1LiveTimingState": {
                "SessionInfo": {"Meeting": {"Name": meeting["meeting_name"], "Country": {"Code": meeting["country_code"]}},
                                "Type": "Race", "Name": session["session_name"]},
                "SessionStatus": {"Status": "Inactive" if when < start else "Started" if when < finish else "Finished"},
                "TrackStatus": {"Status": track_status(when)},
                "LapCount": {"CurrentLap": leader_lap.at(when, 1), "TotalLaps": total},
                "TimingData": {"Lines": {str(n): line(n, when) for n in drivers}},
                "TimingAppData": {"Lines": {str(n): tyres(n, when) for n in drivers}},
                "DriverList": names,
                "RaceControlMessages": {"Messages": [
                    {name: m[key] for name, key in MESSAGE_FIELDS.items() if m[key] is not None}
                    for m in messages if ms(m["date"]) <= when]},
            },
            "f1LiveTimingClock": {"paused": False, "trackTime": str(when), "systemTime": str(when)},
        }}}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("session_key", type=int)
    parser.add_argument("output")
    arguments = parser.parse_args()
    count = 0
    with open(arguments.output, "w", encoding="utf-8", newline="\n") as output:
        for reply in convert(arguments.session_key):
            output.write(json.dumps(reply, ensure_ascii=False, separators=(",", ":")) + "\n")
            count += 1
    print(f"{count} replies in {arguments.output}")
