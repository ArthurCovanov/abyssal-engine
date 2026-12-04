# Steam Audio 4.8.1 headers (vendored, Apache-2.0)

`phonon.h` and `phonon_version.h` are copied unmodified (line endings normalised to LF) from the
Steam Audio 4.8.1 release archive (`steamaudio_4.8.1.zip`, GitHub release v4.8.1, `include/`;
`phonon.h` sha256 `cfab6768...29e7` before normalisation). Copyright 2017-2023 Valve Corporation,
licensed under the Apache License, Version 2.0: full text in `LICENSE-Apache-2.0.txt` (the release
archive ships no LICENSE file; the per-file headers name the license). `THIRDPARTY.md` is the
release archive's notice inventory of the code bundled INSIDE the prebuilt library (Intel IPP terms,
FFTS, PFFFT, MySOFA, Embree, spherical harmonics, Radeon Rays / TrueAudio Next, CIPIC HRTF): it must
ship with any build that distributes `phonon.dll` / `libphonon.so`.

Only the headers are vendored: the engine never links the library. The optional backend
(`audio/steam/audio_steam.c`, CMake `ABYSSAL_AUDIO_STEAM=ON`, Makefile `AUDIO_STEAM=1`, default OFF)
loads it at run time (`LoadLibrary` / `dlopen`) and resolves the few `ipl*` entry points it uses; a
missing library is reported as `ABYSSAL_AUDIO_REASON_LIBRARY_MISSING` and the engine renders LOW.
The library itself (about 50 MB on Windows x64, 21 MB on Android arm64) is an optional component
supplied by the application next to its executable (or in its APK), never committed here.

The headers are compiled as system headers (`-isystem`) so the engine's warning set applies only to
our code. Not graphed, not documented by Doxygen (vendored third-party code, AGENTS.md).
