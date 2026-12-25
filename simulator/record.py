"""Record a MultiViewer instance's live timing for the browser simulator, until Ctrl+C.

    python simulator/record.py 192.168.1.20 session.jsonl

Polls every second with the query of F1::buildQuery (src/apps/F1Timing.cpp) and writes one line per
changed reply: {"t": <Unix time in ms>, "response": <GraphQL reply>}. Run it on the PC MultiViewer
runs on, or one with a correct clock: t is compared with MultiViewer's systemTime.
"""
import argparse
import http.client
import json
import time
import urllib.error
import urllib.request

TOPICS = "SessionInfo SessionStatus TrackStatus LapCount ExtrapolatedClock"
DRIVERS = " TimingData DriverList TimingAppData"
MESSAGES = " RaceControlMessages"
QUERY = "{ f1LiveTimingState { ", " } f1LiveTimingClock { paused trackTime systemTime } }"

# The simulator refuses larger files and lines, see ui/simulator/recording.ts
MAX_SIZE = 512 * 1024 * 1024
MAX_LINE_SIZE = 8 * 1024 * 1024

# Ask MultiViewer directly, like the board, even when the system has a proxy
opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def shows_drivers(reply):
    """Whether the firmware asks for the drivers after this reply. They are too large to always record."""
    info = reply
    for key in ("data", "f1LiveTimingState", "SessionInfo"):
        info = info.get(key) if isinstance(info, dict) else None
    if not isinstance(info, dict):
        return False
    kind, name = (info[key] if isinstance(info.get(key), str) else "" for key in ("Type", "Name"))
    return any(part in kind for part in ("Practice", "Qualifying", "Race")) or "Qualifying" in name or "Shootout" in name


def fetch(url, drivers):
    query = QUERY[0] + TOPICS + (DRIVERS if drivers else "") + MESSAGES + QUERY[1]
    request = urllib.request.Request(url, json.dumps({"query": query}).encode(), {"Content-Type": "application/json"})
    with opener.open(request, timeout=3) as answer:
        reply = json.load(answer)
    if not isinstance(reply, dict) or not ("data" in reply or "errors" in reply):
        raise ValueError("not a GraphQL reply")
    return reply


def record(url, output):
    last = None
    drivers = False
    count = 0
    size = 0
    # This PC's clock is only read once: it may go back when it is corrected, which the simulator refuses
    first_ms = time.time_ns() // 1_000_000
    first = time.monotonic()
    while True:
        started = time.monotonic()
        try:
            reply = fetch(url, drivers)
            now = first_ms + round((time.monotonic() - first) * 1000)
            # Python also reads and writes NaN and infinity, which aren't JSON
            response = json.dumps(reply, separators=(",", ":"), allow_nan=False)
            line = f'{{"t":{now},"response":{response}}}\n'
            if len(line) > MAX_LINE_SIZE:  # json.dumps only writes ASCII
                raise ValueError("it is over 8 MB, the most the simulator can open")
        except (OSError, http.client.HTTPException, ValueError, RecursionError) as error:
            print(f"\nNo usable reply from {url}: {error}")
        else:
            drivers = shows_drivers(reply)
            if response != last:
                size += len(line)
                if size > MAX_SIZE:
                    print("\nStopped: this recording is as large as the simulator can open (512 MB).")
                    return
                output.write(line)
                output.flush()
                last = response
                count += 1
                print(f"\r{count} replies recorded", end="", flush=True)
        time.sleep(max(0, 1 - (time.monotonic() - started)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Record MultiViewer's live timing for the browser simulator.")
    parser.add_argument("host", help="address of the PC running MultiViewer, with :port if it isn't 10101")
    parser.add_argument("output", help="new .jsonl file to write")
    args = parser.parse_args()
    host = args.host if ":" in args.host else args.host + ":10101"
    try:
        # "x" never overwrites an earlier recording
        with open(args.output, "x", encoding="utf-8", newline="\n") as file:
            record(f"http://{host}/api/graphql", file)
    except FileExistsError:
        raise SystemExit(f"{args.output} already exists.")
    except KeyboardInterrupt:
        print()
