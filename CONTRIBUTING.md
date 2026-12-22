# Contributing

`src/judge.*` decides what is wrong, and `src/dock.*` is the panel. Both work without OBS. `src/plugin.cpp` connects them to OBS.

Tests without OBS, for which Qt 6 is optional:

```bash
cmake -S tests -B build_tests
cmake --build build_tests
ctest --test-dir build_tests --output-on-failure
```

The plugin itself, with CMake 3.28 or newer:

```bash
cmake --preset windows-x64     # or ubuntu-x86_64
cmake --build --preset windows-x64
```

On Windows this downloads what is needed. On Ubuntu install `obs-studio` from `ppa:obsproject/obs-studio`, `qt6-base-dev` and `libsimde-dev` first. `tests/obs.sh` records with the real OBS on Linux.

A new language is a file in `data/locale` with the same keys as `en-US.ini`.

A new rule needs a test in `tests/judge_test.cpp`, including one in which it must stay quiet.
