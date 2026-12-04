#!/usr/bin/env bash
# run_audio_stress.sh - ancillary test script for audio stress test and rule 7 gate check.
set -euo pipefail

export TEMP="C:/Users/Abyssal/AppData/Local/hermes/profiles/dev-junior-gemini/cache/scratch"
export TMP="C:/Users/Abyssal/AppData/Local/hermes/profiles/dev-junior-gemini/cache/scratch"
export TMPDIR="C:/Users/Abyssal/AppData/Local/hermes/profiles/dev-junior-gemini/cache/scratch"

here="$(cd "$(dirname "$0")" && pwd)"
engine_dir="$(cd "$here/.." && pwd)"

echo "== Running check_frame_alloc.sh (Rule 7 gate hardening + negative-control self-test) =="
bash "$here/check_frame_alloc.sh" "$engine_dir"

echo "== Compiling and running 064_test_audio_stress =="
cd "$engine_dir"
mkdir -p bin obj/tst obj/tst/fixture

echo "== Building engine library via CMake =="
cd "$engine_dir"
mkdir -p build bin obj/tst obj/tst/fixture
cd build
cmake -G Ninja ..
cmake --build . --target abyssal_engine
cd "$engine_dir"

echo "== Compiling and running 064_test_audio_stress =="
gcc -o obj/tst/fixture/raw_audio_codec.o -c tst/fixture/raw_audio_codec.c -I src -I tst -O2 -Wall -Wextra
gcc -o obj/tst/fixture/fake_renderer.o -c tst/fixture/fake_renderer.c -I src -I tst -O2 -Wall -Wextra
gcc -o obj/tst/064_test_audio_stress.o -c tst/064_test_audio_stress.c -I src -I tst -O2 -Wall -Wextra

gcc -o bin/audio_stress_tests obj/tst/064_test_audio_stress.o \
    obj/tst/fixture/raw_audio_codec.o obj/tst/fixture/fake_renderer.o \
    build/libabyssal_engine.a -pthread

# Run test binary
./bin/audio_stress_tests

echo "All audio stress & gate hardening checks PASSED successfully."
