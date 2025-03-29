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
