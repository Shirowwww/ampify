"""Every test at once, on all the processor's cores: the C++ cases, the JavaScript ones, the Python ones.

    python tools/run_tests.py                 the build in build-msvc/release (or build/ elsewhere)
    python tools/run_tests.py --build <dir>   another build folder
    python tools/run_tests.py --repeat 5      the whole suite five times, to catch a test that fails now and then

Exits 0 when every test passed. A group that failed prints its whole output.
"""

import argparse
import ast
import concurrent.futures
import dataclasses
import os
import re
import shutil
import subprocess
import sys
import time

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
SUFFIX = ".exe" if os.name == "nt" else ""
SHARDS = 12
TIMEOUT_SECONDS = 600


@dataclasses.dataclass
class Group:
    name: str
    command: list
    environment: dict


@dataclasses.dataclass
class Result:
    group: Group
    code: int
    output: str
    seconds: float
    passed: int
    skipped: int


def default_build():
    folders = [os.path.join(ROOT, "build-msvc", "release"), os.path.join(ROOT, "build")]
    return next((folder for folder in folders if os.path.exists(os.path.join(folder, "ampify_tests" + SUFFIX))), folders[0])


def test_names(file):
    """`module.Class.test` for every test of `file`, without importing it."""
    module = os.path.basename(file)[:-3]
    with open(file, encoding="utf-8") as handle:
        tree = ast.parse(handle.read())
    return [f"{module}.{node.name}.{item.name}" for node in tree.body if isinstance(node, ast.ClassDef)
            for item in node.body if isinstance(item, ast.FunctionDef) and item.name.startswith("test")]


def groups(build):
    tests = os.path.join(build, "ampify_tests" + SUFFIX)
    ampify = os.path.join(build, "ampify" + SUFFIX)
    for program in (tests, ampify):
        if not os.path.exists(program):
            raise SystemExit(f"{program} is missing: build it first (docs/development/building.md)")
    node = shutil.which("node")
    if not node:
        raise SystemExit("node is missing: the example extensions cannot be tested")

    environment = {**os.environ, "AMPIFY_BIN": ampify}
    found = [Group(f"C++ {shard}/{SHARDS}", [tests, f"--shard={shard}/{SHARDS}"], environment)
             for shard in range(1, SHARDS + 1)]
    for file in sorted(os.listdir(TOOLS)):
        path = os.path.join(TOOLS, file)
        if re.fullmatch(r"test_\w+\.mjs", file):
            found.append(Group(file, [node, "--test", "--test-reporter=tap", path], environment))
        elif file == "test_cli.py":  # it runs ampify some 400 times: by far the longest file
            names = test_names(path)
            found += [Group(f"{file} {shard + 1}/{SHARDS}",
                            [sys.executable, "-m", "unittest", *names[shard::SHARDS]], environment)
                      for shard in range(SHARDS)]
        elif re.fullmatch(r"test_\w+\.py", file):
            found.append(Group(file, [sys.executable, "-m", "unittest", file[:-3]], environment))
    return found


def counts(output):
    """How many tests passed and were skipped, from the summary of ampify_tests, node or unittest."""
    cpp = re.search(r"^(\d+) / \d+ tests passed(?:, (\d+) skipped)?", output, re.M)
    if cpp:
        return int(cpp[1]), int(cpp[2] or 0)
    node = re.search(r"^# pass (\d+)$", output, re.M)
    if node:
        return int(node[1]), int(re.search(r"^# skipped (\d+)$", output, re.M)[1])
    python = re.search(r"^Ran (\d+) tests? in", output, re.M)
    if python:
        skipped = re.search(r"skipped=(\d+)", output)
        failed = sum(int(count) for count in re.findall(r"(?:failures|errors)=(\d+)", output))
        return int(python[1]) - int(skipped[1] if skipped else 0) - failed, int(skipped[1]) if skipped else 0
    return 0, 0


def run(group):
    start = time.perf_counter()
    try:
        done = subprocess.run(group.command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=TOOLS, text=True,
                              encoding="utf-8", errors="replace", env=group.environment, timeout=TIMEOUT_SECONDS)
        code, output = done.returncode, done.stdout
    except subprocess.TimeoutExpired as late:
        code, output = 1, (late.stdout or b"").decode("utf-8", "replace") + f"\nstill running after {TIMEOUT_SECONDS} s\n"
    passed, skipped = counts(output)
    if code == 0 and passed + skipped == 0:
        code, output = 1, output + "\nno test ran\n"
    return Result(group, code, output, time.perf_counter() - start, passed, skipped)


def run_all(found, jobs):
    start = time.perf_counter()
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        results = list(pool.map(run, found))
    for result in results:
        if result.code != 0:
            print(f"----- {result.group.name}\n{result.output}")
    for result in results:
        skipped = f", {result.skipped} skipped" if result.skipped else ""
        print(f"{'ok  ' if result.code == 0 else 'FAIL'} {result.seconds:6.2f} s  {result.group.name}: "
              f"{result.passed} passed{skipped}")
    failed = [result.group.name for result in results if result.code != 0]
    print(f"{sum(result.passed for result in results)} tests passed, {sum(result.skipped for result in results)} skipped, "
          f"in {time.perf_counter() - start:.1f} s" + (f"; FAILED: {', '.join(failed)}" if failed else ""))
    sys.stdout.flush()
    return not failed


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description="Runs every test of the repository.")
    parser.add_argument("--build", default=default_build(), help="the folder of ampify_tests and ampify")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="how many groups run at once")
    parser.add_argument("--repeat", type=int, default=1, help="how many times the whole suite runs")
    options = parser.parse_args()
    found = groups(os.path.abspath(options.build))
    return 0 if all([run_all(found, options.jobs) for _ in range(options.repeat)]) else 1


if __name__ == "__main__":
    sys.exit(main())
