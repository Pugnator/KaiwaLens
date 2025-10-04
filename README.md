[![Linux CI](https://github.com/Pugnator/libwaka/actions/workflows/linux_build.yml/badge.svg)](https://github.com/Pugnator/libwaka/actions/workflows/linux_build.yml)
[![Windows CI](https://github.com/Pugnator/libwaka/actions/workflows/windows_build.yml/badge.svg)](https://github.com/Pugnator/libwaka/actions/workflows/windows_build.yml)

## What is it

An attempt to learn NLP (Natural Language Processing) via hacking.  
It's not intended to be used in something more than just to learn NLP and Japanese language nuances.  

## Targets:

- [x] Japanese language dictionaries compiler.
- [x] Cross-search for the resulting unified database.
- [x] Imgui-based GUI for the above.
- [x] Morphological inflection generation.
- [x] Basic grammar manipulations like stemming, conjugation back and forth.
- [ ] Analytical string tokenizer
- [x] Lua bindings


## Build

KaiwaLens uses CMake for building. The basic steps to build are:

 * Navigate into the source directory, create build folder and run CMake:
 ```Shell
 cmake -B build -G Ninja
 ```

 * Build: 
 ```Shell
 cmake --build build
 ```

## Integration tests

Run both Lua regressions and C++ integration tests with the unified script:

```Shell
python scripts/run_integration_tests.py
```

### Useful flags

- `--skip-lua` or `--skip-cpp` – run only one side of the suite.
- `--lua-test test_ichidan` – target specific Lua tests (name or path).
- `--skip-build` – assume artifacts are already built.
- `--build-dir <dir>` / `--config <cfg>` – point to custom build trees.
- `--fresh-dict` – drop and rebuild dictionaries before running the suites (equivalent to `KAIWA_FORCE_DICT_RESET=1`).

On first Lua run the script refreshes JMdict; expect a short download and
database rebuild. The tool respects the existing Ninja build (default `build/`)
and will recompile `LuaBytecode` and `KaiwaCPP_tests` unless `--skip-build`
is provided.

By default the runner now preserves downloaded dictionaries between invocations
to avoid redundant rebuilds. Set the environment variable
`KAIWA_FORCE_DICT_RESET=1` (or use `--fresh-dict`) when a clean corpus is
required.
