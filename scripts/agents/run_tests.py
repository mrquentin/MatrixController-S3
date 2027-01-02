"""Runs the tests and type checks when an AI agent wants to stop. Claude Code (.claude/settings.json) and Codex (.codex/hooks.json)
start it as their Stop hook, and it can be run by hand: python scripts/agents/run_tests.py --force

Exit codes:
  0  the tests pass, or nothing changed since they did
  2  tests fail. Both agents read stderr and keep working
  1  the agent can't solve it, so it may stop: a tool is missing here, or it gave up on the same failure

Nothing goes to stdout: Codex only accepts JSON there.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys

# Simulated firmware that never returns would otherwise keep the agent waiting. Less than the hooks' own timeout,
# which would let the agent stop
SUITE_TIMEOUT = 240
# How often the same failure is sent back while the agent changes nothing
MAX_REPEATS = 3
PYTHON = sys.executable


def say(text):
    print(text, file=sys.stderr, flush=True)


def git(root, *args):
    return subprocess.run(["git", *args], cwd=root, capture_output=True, text=True, encoding="utf-8")


def find_root(cwd):
    """The checkout the agent works in, which may be another worktree than the one it started in."""
    found = git(cwd, "rev-parse", "--show-toplevel").stdout.strip() if cwd and Path(cwd).is_dir() else ""
    if found and (Path(found) / "scripts/agents" / Path(__file__).name).exists():
        return Path(found)
    return Path(__file__).resolve().parents[2]


def paths(text):
    return [path for path in text.split("\0") if path and not path.endswith(".md")]


def changed_since_main(root):
    base = git(root, "merge-base", "HEAD", "origin/main")
    if base.returncode:
        return True
    return bool(paths(git(root, "diff", "--name-only", "-z", base.stdout.strip()).stdout)
                or paths(git(root, "ls-files", "-oz", "--exclude-standard").stdout))


def fingerprint(root):
    """Changes with the contents of any file that isn't ignored or documentation."""
    digest = hashlib.sha256()
    for path in sorted(set(paths(git(root, "ls-files", "-coz", "--exclude-standard").stdout))):
        file = root / path
        digest.update(path.encode() + b"\0")
        digest.update(hashlib.sha256(file.read_bytes()).digest() if file.is_file() else b"deleted")
    return digest.hexdigest()


def run(command, root, env, timeout=SUITE_TIMEOUT):
    """The exit code and output. A timeout also ends the programs the command started."""
    command = [shutil.which(command[0], path=env["PATH"]) or command[0], *command[1:]]
    process = subprocess.Popen(command, cwd=root, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                               start_new_session=os.name != "nt")
    try:
        output, _ = process.communicate(timeout=timeout)
        return process.returncode, output
    except subprocess.TimeoutExpired:
        if os.name == "nt":
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)], capture_output=True)
        else:
            os.killpg(process.pid, signal.SIGKILL)
        output, _ = process.communicate()
        return 1, f"{output}\nStopped: not done after {timeout} seconds"


def environment():
    env = {**os.environ, "NO_COLOR": "1", "PYTHONIOENCODING": "utf-8"}
    if os.name == "nt" and not shutil.which("g++"):
        # CLion brings a g++ that isn't on the PATH
        for base in (os.environ.get("LOCALAPPDATA", "") + "/Programs", os.environ.get("ProgramFiles", "") + "/JetBrains"):
            for compiler in Path(base).glob("CLion*/bin/mingw/bin/g++.exe"):
                env["PATH"] = f"{compiler.parent}{os.pathsep}{env['PATH']}"
                return env
    return env


def toolchain(root, env, name):
    code, output = run([PYTHON, "-c", f"import sys; sys.path.insert(0, 'sdk'); import toolchain; toolchain.{name}()"],
                       root, env)
    return None if code == 0 else output.strip()


def prepare(root, env):
    """Installs what the suites share, before they run at the same time. Returns {suite: why it can't run here}."""
    missing = {}
    if not shutil.which("npm", path=env["PATH"]):
        missing["ui"] = missing["types"] = missing["simulator"] = "npm is not installed"
    elif not (root / "ui/node_modules").is_dir():
        code, output = run(["npm", "ci", "--prefix", "ui"], root, env)
        if code:
            missing["ui"] = missing["types"] = missing["simulator"] = "npm ci --prefix ui failed:\n" + output[-1000:]

    if not shutil.which("pio", path=env["PATH"]):
        missing["firmware"] = missing["simulator"] = "PlatformIO (pio) is not installed"
        return missing
    library = toolchain(root, env, "arduino_json")
    if library:
        missing["firmware"] = missing["simulator"] = library
    elif not shutil.which("g++", path=env["PATH"]):
        missing["firmware"] = "g++ is not installed"
    else:
        code, output = run(["pio", "pkg", "install", "-e", "native"], root, env)
        if code:
            missing["firmware"] = "pio pkg install -e native failed:\n" + output[-1000:]
    if "simulator" not in missing:
        compiler = toolchain(root, env, "emscripten")
        if compiler:
            missing["simulator"] = compiler
    return missing


def test_firmware(root, env, work):
    """The tests in test/, in parts that each have a build folder: PlatformIO runs them one by one."""
    tests = sorted(path.name for path in (root / "test").glob("test_*") if path.is_dir())
    count = max(1, min(4, (os.cpu_count() or 1) // 4))

    def part(index):
        filters = [arg for test in tests[index::count] for arg in ("-f", test)]
        build = {**env, "PLATFORMIO_BUILD_DIR": str(work / f"build-{index}")}
        return run(["pio", "test", "-e", "native", *filters], root, build)

    with ThreadPoolExecutor(count) as pool:
        results = list(pool.map(part, range(count)))
    output = ""
    for code, text in results:
        if code:
            # Only the tests that failed
            blocks = re.split(r"^(?=Processing )", text, flags=re.M)
            failed = [block for block in blocks if re.search(r"\[(FAILED|ERRORED)\]", block)]
            output += re.split(r"^=+ SUMMARY =", "".join(failed), flags=re.M)[0] if failed else text
    return max(abs(code) for code, _ in results), output


def test_ui(root, env, work):
    return run(["npm", "test", "--prefix", "ui"], root, env)


def check_types(root, env, work):
    return run(["npm", "run", "check", "--prefix", "ui"], root, env)


def test_simulator(root, env, work):
    return run(["npm", "run", "simulator:test"], root, env)


def test_scripts(root, env, work):
    for script in ("sdk/test_catalog.py", "simulator/test_record.py"):
        code, output = run([PYTHON, script], root, env)
        if code:
            return code, output
    return 0, ""


SUITES = {"firmware": test_firmware, "ui": test_ui, "types": check_types, "simulator": test_simulator,
          "scripts": test_scripts}


def main():
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    force = "--force" in sys.argv[1:]
    event = {}
    if not force and not sys.stdin.isatty():
        try:
            event = json.loads(sys.stdin.read() or "{}")
        except ValueError:
            pass
    root = find_root(event.get("cwd"))
    # Ignored by git
    work = root / ".pio/agent-tests"
    work.mkdir(parents=True, exist_ok=True)
    state_file = work / "state.json"
    try:
        state = json.loads(state_file.read_text())
    except (OSError, ValueError):
        state = {}

    current = fingerprint(root)
    if not force and (state.get("passed") == current or not changed_since_main(root)):
        return 0

    env = environment()
    missing = prepare(root, env)
    suites = {name: test for name, test in SUITES.items() if name not in missing}
    with ThreadPoolExecutor(len(suites)) as pool:
        running = {name: pool.submit(test, root, env, work) for name, test in suites.items()}
        results = {name: result.result() for name, result in running.items()}

    failed = []
    for name, (code, output) in results.items():
        log = work / f"{name}.log"
        log.write_text(output, encoding="utf-8")
        if code:
            failed.append(name)
            tail = "\n".join(output.rstrip().splitlines()[-80:])[-4000:]
            say(f"=== {name} failed. Full output: {log}\n{tail}\n")
    for name, reason in missing.items():
        say(f"=== {name} did NOT run: {reason}")

    if failed:
        # Counts only while the agent is being kept from stopping, so a new request starts over
        again = state.get("failed") == current and event.get("stop_hook_active")
        repeats = state.get("repeats", 0) + 1 if again else 1
        state_file.write_text(json.dumps({"failed": current, "repeats": repeats}))
        if repeats > MAX_REPEATS:
            say(f"Still failing after {MAX_REPEATS} attempts without a change: {', '.join(failed)}. Letting the agent stop.")
            return 1
        say(f"Checks fail: {', '.join(failed)}. You are not done: fix the cause and continue. Don't weaken, skip or delete "
            "tests, or update reference frames, only to make them pass. If you can't fix it, tell the user why.")
        return 2
    if missing:
        return 1
    state_file.write_text(json.dumps({"passed": current}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
