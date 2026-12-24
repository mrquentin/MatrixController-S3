"""Test the recorder against a fake MultiViewer on this computer."""
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from unittest import mock
import io
import json
import re
import threading
import unittest

import record


def session(kind, lap=1):
    return {"data": {"f1LiveTimingState": {"SessionInfo": {"Type": kind, "Name": kind}, "LapCount": {"CurrentLap": lap}}}}


class RecorderTest(unittest.TestCase):
    def record(self, *answers):
        """Records one poll per answer. Returns the written lines and the queries received."""
        queries = []
        remaining = list(answers)

        class MultiViewer(BaseHTTPRequestHandler):
            def do_POST(self):
                body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                queries.append((self.path, self.headers["Content-Type"], body["query"]))
                answer = remaining.pop(0)
                self.send_response(500 if answer is None else 200)
                self.end_headers()
                self.wfile.write(answer if isinstance(answer, bytes) else json.dumps(answer).encode())

            def log_message(self, *_):
                pass

        server = HTTPServer(("127.0.0.1", 0), MultiViewer)
        threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.01}, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        output = io.StringIO()
        waits = [None] * (len(answers) - 1) + [KeyboardInterrupt]
        with mock.patch("record.time.sleep", side_effect=waits), mock.patch("builtins.print"):
            with self.assertRaises(KeyboardInterrupt):
                record.record(f"http://127.0.0.1:{server.server_port}/api/graphql", output)
        return [json.loads(line) for line in output.getvalue().splitlines()], queries

    def test_writes_each_changed_reply_as_it_came(self):
        first, second = session("Race"), session("Race", 2)
        lines, _ = self.record(first, first, second)
        self.assertEqual([line["response"] for line in lines], [first, second])
        self.assertLessEqual(lines[0]["t"], lines[1]["t"])
        self.assertGreater(lines[0]["t"], 1_700_000_000_000)

    def test_carries_on_after_a_failed_poll(self):
        reply = session("Race")
        lines, _ = self.record(None, b"<html>", b"[]", {"data": {"f1LiveTimingState": None}}, reply)
        self.assertEqual([line["response"] for line in lines], [{"data": {"f1LiveTimingState": None}}, reply])

    def test_asks_for_the_top_drivers_like_the_firmware(self):
        _, queries = self.record(session("Race"), session("Practice"), session("Qualifying"), session("Race"))
        self.assertEqual([("TimingData" in query) for _, _, query in queries], [False, False, True, True])
        self.assertEqual({(path, kind) for path, kind, _ in queries}, {("/api/graphql", "application/json")})

    def test_query_is_the_firmwares(self):
        source = (Path(__file__).parents[1] / "src/apps/F1Timing.cpp").read_text(encoding="utf-8")
        function = source[source.index("std::string buildQuery("):source.index("void buildResponseFilter(")]
        self.assertEqual(re.findall(r'"(.*?)"', function), [record.TOPICS, record.TOP_DRIVERS, record.MESSAGES, *record.QUERY])


if __name__ == "__main__":
    unittest.main()
