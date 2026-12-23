#!/usr/bin/env python3
"""Run the tests of the reports with many seeds, with the reported defect and without it.

The F Prime checkout needs its history, because before.sh takes old code from there. It
is not changed: all work is done in a clone below the new directory. Other SIM_*
settings than the seed and the cores come from the environment.
"""

import argparse
import concurrent.futures
import os
import pathlib
import platform
import re
import shutil
import subprocess
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
LIBRARY = HERE.parents[1]


def run(program, script, expected, seed, cores):
    """Run a test once in an empty directory. Return how it ended and its trace"""
    settings = dict(os.environ, SIM_SEED=str(seed), SIM_CORES=str(cores))
    if script.exists():
        settings["SIM_SCRIPT"] = str(script)
    with tempfile.TemporaryDirectory() as directory:
        try:
            done = subprocess.run(
                [program],
                cwd=directory,
                env=settings,
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                timeout=60,
                check=False,
            )
        except subprocess.TimeoutExpired:
            return "other", None
    output = done.stdout.decode(errors="replace")
    trace = re.search(r" trace=(\w+)", output)
    if done.returncode == 0:
        ending = "passed"
    else:
        ending = "reported" if re.search(expected, output) else "other"
    return ending, trace and trace[1]


def measure(test, options):
    """Run a test with all seeds and print the counts"""
    seeds = range(1, options.seeds + 1)
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for cores in [0] if options.real_threads else options.cores:
            repeat = [cores] * len(seeds)
            results = list(pool.map(lambda *run_as: run(*test, *run_as), seeds, repeat))
            failed = [s for s, result in zip(seeds, results) if result[0] == "reported"]
            others = sum(result[0] == "other" for result in results)
            line = f"{len(failed)} of {len(seeds)} fail as reported"
            line += f", {others} in another way" if others else ""
            if failed and not options.real_threads:
                again = pool.map(lambda *run_as: run(*test, *run_as), failed[:20], repeat)
                same = [results[s - 1] == result for s, result in zip(failed, again)]
                line += f", first seeds {' '.join(map(str, failed[:3]))}"
                line += f", {sum(same)} of {len(same)} repeated with the same trace"
            print(f"  {f'cores {cores}' if cores else 'real threads'}: {line}", flush=True)


def main():
    """Entry point"""
    reports = sorted(path.parent.name for path in HERE.glob("*/*.cpp"))
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("fprime", type=pathlib.Path, help="F Prime checkout")
    parser.add_argument("work", type=pathlib.Path, help="new directory")
    parser.add_argument("report", nargs="+", choices=["all", *reports])
    parser.add_argument("--seeds", type=int, default=2000)
    parser.add_argument("--cores", type=int, nargs="+", default=[1, 2, 3])
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument(
        "--real-threads", action="store_true", help="build without the simulated Os"
    )
    options = parser.parse_args()
    if options.work.exists():
        parser.error(f"{options.work} exists already")
    options.work.mkdir()
    work = options.work.resolve()
    clone, build = work / "fprime", work / "build"

    def call(*command, cwd=clone):
        with open(work / "log", "ab") as log:
            done = subprocess.run(command, cwd=cwd, stdout=log, stderr=log, check=False)
        if done.returncode != 0:
            raise SystemExit(f"{command[0]} failed, see {work / 'log'}")

    call("git", "clone", "--shared", options.fprime.resolve(), clone, cwd=work)
    call(
        "cmake",
        "-GNinja",
        f"-S{clone}",
        f"-B{build}",
        "-DCMAKE_BUILD_TYPE=Debug",
        "-DCMAKE_CXX_FLAGS=-DFW_DIRECT_PORT_CALLS=0",  # tests connect ports at run time
        f"-DFPRIME_LIBRARY_LOCATIONS={LIBRARY};{HERE}",
        f"-DFPRIME_USE_SIMULATED_OS={'OFF' if options.real_threads else 'ON'}",
        f"-DCARGO={HERE}/5906/cargo",
        "-DRUST_TARGET_TRIPLE=none",
    )
    for report in reports if "all" in options.report else options.report:
        source = next((HERE / report).glob("*.cpp"))
        expected = re.search(r"^// Reported failure: (.*)$", source.read_text(), re.M)[1]
        # A fixed defect is in the code of before.sh, an open one in the checkout
        before = HERE / report / "before.sh"
        fixes = sorted(before.parent.glob("*.patch"))
        for change in [before, None] if before.exists() else [None, *fixes]:
            call("git", "reset", "--hard")
            if change:
                call(*(["sh", "-e"] if change == before else ["git", "apply"]), change)
            call("ninja", "-C", build, "-j", str(options.jobs), source.stem)
            program = work / f"{report}-{change.stem if change else 'checkout'}"
            shutil.copy(build / "bin" / platform.system() / source.stem, program)
            print(f"{program}:", flush=True)
            measure((program, before.with_name("ground.script"), expected), options)


if __name__ == "__main__":
    main()
