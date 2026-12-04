#!/usr/bin/env python3
"""Build and run optional Steam Audio 4.8.1 verification outside CMake/Make."""

import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


CAPACITY = 64 * 1024 * 1024
ALIGNMENTS = tuple(2**i for i in range(4, 13))
SOURCE = Path(__file__).with_name("steam_audio_sdk.c").resolve()
ALLOC = re.compile(r"^alloc (.+)$", re.M)
FREE = re.compile(r"^free (.+)$", re.M)


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def fields(line):
    return dict(word.split("=", 1) for word in line.split())


def rows(pattern, text):
    return [fields(line) for line in pattern.findall(text)]


def line(key, text):
    hits = re.findall(rf"^{key} (.+)$", text, re.M)
    require(len(hits) == 1, f"expected one {key} line")
    return hits[0]


def capture(command, **kwargs):
    return subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          encoding="utf-8", errors="replace", timeout=60, **kwargs)


def verify(expected, outcome, log):
    log.write_text(f"{outcome.stdout}\nexit={outcome.returncode:#x}\n", encoding="utf-8")
    require(outcome.returncode == expected,
            f"{log}: exit {outcome.returncode:#x}, expected {expected:#x}")
    return outcome.stdout


def audit(text):
    header = re.search(r"^owner=(\d+) sdk=40801$", text, re.M)
    if header is None:
        raise RuntimeError("missing owner or unexpected Steam Audio header version")
    owner = header[1]
    allocations, frees = rows(ALLOC, text), rows(FREE, text)
    summary = {k: int(v) for k, v in fields(line("teardown", text)).items()}
    tids = {entry["tid"] for entry in allocations + frees}
    require(summary["cleared"] == 1 and summary["live"] == 0, "unclean teardown")
    require(len(allocations) == summary["alloc"] == summary["free"], "unbalanced counts")
    require(len(frees) == summary["free"] + summary["null_frees"], "incorrect free trace")
    require(summary["spills"] == summary["spill_frees"] == summary["misses"], "unbalanced spill")
    require(tids == {owner}, f"unexpected callback thread(s): owner={owner}, observed={tids}")
    return allocations, frees, summary


def exercise(run, android):
    for cap in (CAPACITY - 1, 0):
        alloc, _, data = audit(run(f"synthetic-{cap}", "alignment", cap))
        require({int(row["req"]) for row in alloc} == set(ALIGNMENTS), "incomplete alignment sweep")
        require(data["zeros"] == 18 and data["spills"] == (0 if cap else 27), "synthetic sweep mismatch")

    for rate in (44100, 48000):
        for frames in (256, 512, 1024):
            for voices in (1, 16, 32, 64):
                name = f"binaural-{rate}-{frames}-{voices}"
                alloc, freed, data = audit(run(name, "effects", rate, frames, voices, 0, 1, CAPACITY))
                require(data["spills"] == 0, f"{name} exhausted the measurement arena")
                require({int(row["req"]) for row in alloc} == {64}, f"{name}: unexpected SDK alignment")
                require(not any(row["phase"] == "binaural_apply" for row in alloc + freed),
                        f"{name}: callback during Apply")
                print(f"{name} used={data['used']} live_peak={data['peak_payload']} alloc={data['alloc']}", flush=True)

    normal_pcm = None
    for alignment in (1, *ALIGNMENTS):
        for cap in (CAPACITY, 0):
            trace = run(f"apply-{alignment}-{cap}", "effects", 48000, 512, 1, 1, alignment, cap)
            pcm = line("pcm", trace)
            if normal_pcm is None:
                normal_pcm = pcm
            require(normal_pcm == pcm, "gain/binaural PCM changed with alignment or heap backing")
            alloc, freed, data = audit(trace)
            require(data["spills"] == (0 if cap else data["alloc"]), "unexpected spill routing")
            require({int(row["req"]) for row in alloc} == {64}, "SDK requested different alignment")
            require({int(row["align"]) for row in alloc} == {max(64, alignment)}, "incorrect effective alignment")
            require(not any(row["phase"].endswith("_apply") for row in alloc + freed), "callback during Apply")
    print("Alignment/Apply: identical PCM, zero Apply callbacks, arena and all-spill", flush=True)

    control = run("simulator-control", "simulator", CAPACITY, "spill")
    requests, freed, data = audit(control)
    require(data["spills"] == 0, "simulator control exhausted its arena")
    first = next(row for row in requests if row["phase"] == "reflections_first")
    # Offset includes padding. Cutting at the pre-call cursor guarantees that the
    # first reflection request, not some earlier creation request, hits the cap.
    cap = int(re.findall(r"^phase reflections_first used=(\d+)$", control, re.M)[0])
    require(not any(row["phase"] in {"reflections_repeat", "direct_repeat"}
                    for row in requests + freed), "steady-state simulation made callbacks")
    require({int(row["req"]) for row in requests} == {64}, "unexpected simulator alignment")
    outputs = re.findall(r"^output .+$", control, re.M)
    require(len(outputs) == 5, "missing control outputs")
    print(f"Simulator control: {data} first_reflection={first} cap={cap}", flush=True)

    overflow = run("simulator-spill", "simulator", cap, "spill")
    req, _, data = audit(overflow)
    spill = next(row for row in req if row["origin"] == "spill")
    key = ("seq", "phase", "bytes", "req", "offset")
    require(all(spill[k] == first[k] for k in key) and int(spill["used"]) == cap,
            "first spill was not the calibrated reflection request")
    require(re.findall(r"^output .+$", overflow, re.M) == outputs and data["spills"] > 0,
            "spill did not preserve simulation results")
    print(f"Simulator spill: {data}", flush=True)

    denied = run("simulator-null", "simulator", cap, "null", expected=134 if android else 0xE06D7363)
    nulls = [row for row in rows(ALLOC, denied) if row["origin"] == "null"]
    require(len(nulls) == 1 and all(nulls[0][k] == spill[k] for k in (*key, "used")),
            "wrong NULL injection seam")
    if android:
        require("ipl::Exception" in denied, "SIGABRT lacks uncaught SDK exception evidence")
    require("phase get_outputs" not in denied and "teardown " not in denied, "NULL child continued")
    print(f"Simulator NULL: expected termination at callback #{spill['seq']}", flush=True)

    failed = run("simulator-malloc-fail", "simulator", cap, "malloc-fail", expected=134 if android else 3)
    require(f"phase reflections_first used={cap}" in failed and
            "Steam Audio spill allocation failed." in failed.splitlines() and
            "phase get_outputs" not in failed and "teardown " not in failed and
            "origin=null" not in failed, "heap failure did not abort at the reflection spill")

    context = [row for row in requests if row["phase"] == "context_create"]
    for i, init_cap in enumerate((0, int(context[0]["used"]))):
        trace = run(f"init-null-{i}", "init-null", init_cap)
        status = fields(line("init", trace))
        refusals = [row for row in rows(ALLOC, trace) if row["origin"] == "null"]
        require(status["status"] == "2" and status["handle"] == "0" and len(refusals) == 1
                and refusals[0]["seq"] == context[i]["seq"], "bad context refusal result")
        print(f"Context NULL at callback {refusals[0]['seq']}: {status}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=("windows", "android"))
    parser.add_argument("--sdk", type=Path, required=True, help="extracted Steam Audio SDK root")
    parser.add_argument("--scratch", type=Path, required=True, help="existing local scratch directory")
    parser.add_argument("--cc", required=True, help="UCRT64 GCC or NDK Clang executable")
    parser.add_argument("--adb", help="ADB executable (Android only)")
    parser.add_argument("--serial", help="authorized device serial (Android only)")
    args = parser.parse_args()
    android = args.target == "android"
    if android and not (args.adb and args.serial):
        parser.error("Android requires --adb and --serial")
    sdk = args.sdk.resolve()
    work = Path(tempfile.mkdtemp(prefix=f"steam-audio-{args.target}-", dir=args.scratch.resolve()))
    print(f"Logs: {work}", flush=True)
    lib = sdk / "lib" / ("android-armv8/libphonon.so" if android else "windows-x64/phonon.dll")
    with lib.open("rb") as stream:
        print(f"SDK binary SHA-256: {hashlib.file_digest(stream, 'sha256').hexdigest()}", flush=True)
    exe = work / ("steam_audio_sdk" if android else "steam_audio_sdk.exe")
    cmd = [args.cc, "-std=c17", "-O2", "-g", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
           "-I", str(sdk / "include"), str(SOURCE)]
    if android:
        cmd += ["--target=aarch64-linux-android33", "-pthread", str(lib)]
    else:
        cmd += ["-L", str(lib.parent), "-lphonon"]
    cmd += ["-lm", "-o", str(exe)]
    verify(0, capture(cmd), work / "build.log")

    if not android:
        shutil.copyfile(lib, work / lib.name)

        def run(name, *probe_args, expected=0):
            return verify(expected, capture([str(exe), *map(str, probe_args)], cwd=work), work / f"{name}.log")

        exercise(run, android)
        return

    def adb(*command):
        return capture([args.adb, "-s", args.serial, *command])

    verify(0, adb("shell", "getprop ro.product.model; getprop ro.product.cpu.abilist; getprop ro.build.version.sdk"),
           work / "device.log")
    remote = verify(0, adb("shell", "mktemp -d /data/local/tmp/aq-sol-sdk.XXXXXXXX"),
                    work / "device-mktemp.log").strip()
    require(re.fullmatch(r"/data/local/tmp/aq-sol-sdk\.[a-zA-Z0-9]{8}", remote), "unrecognized scratch path")
    try:
        verify(0, adb("push", str(exe), str(lib), f"{remote}/"), work / "device-push.log")
        verify(0, adb("shell", f"chmod 700 {remote}/{exe.name}"), work / "device-chmod.log")

        def run(name, *probe_args, expected=0):
            command = " ".join(map(str, probe_args))  # internal literals/integers only
            return verify(expected, adb("shell", f"cd {remote} && ulimit -c 0 && "
                          f"LD_LIBRARY_PATH=. ./{exe.name} {command}"), work / f"{name}.log")

        exercise(run, android)
    finally:
        verify(0, adb("shell", f"rm -f {remote}/{exe.name} {remote}/{lib.name} && "
                      f"rmdir {remote} && test ! -e {remote}"), work / "device-cleanup.log")


if __name__ == "__main__":
    main()
