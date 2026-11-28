# configuration — AGENTS.md

C++23 configuration library built on named modules. One compiled shared
library, compile-time reflection, JSON implementation hidden behind an opaque
interface. CMake plus Ninja, CLion workflow.

## Version

v2.0.0 — the modules migration. It is not header-only and it diverges from the
LeanPub course code on purpose. The 1.x line (tag v1.0.4) is the release that
matches the book; do not backport module changes into it.

## Toolchain

Named modules need a compiler that has them, so the compiler is part of the
configuration, not an implementation detail.

- Verified: upstream LLVM 23.1.6 (Homebrew `llvm`), CMake 4.5.1 and CLion's
  bundled CMake 4.3.1, Ninja 1.13.2, arm64 macOS.
- Apple clang has no named-module support. `CMakeLists.txt` replaces it with
  Homebrew LLVM before `project()` runs, so a plain CLion reload recovers on
  its own and prints which compiler it chose. Override with
  `-DCONFIGURATION_PREFER_LLVM=OFF`.
- A compiler set explicitly on the command line, in a preset or already in a
  cache is never replaced, so a non-Apple compiler that CMake picked on its own
  (one that is not under `/usr/bin`, Xcode or the Command Line Tools) is not
  switched either. The Apple-toolchain pattern lives in `_apple_pattern` in
  `CMakeLists.txt` and is what to widen if a new Apple path appears.
- GCC support is wired (`-fmodules-ts`) but unverified: no GCC on this machine.

## Build

Two configure presets, `debug` and `release`, plus matching build and test
presets:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

Run `ctest --preset` from the source directory, or pass `--test-dir`. From
inside a build directory it fails with `Could not read presets`, because the
presets file lives at the project root.

Output lands in `out/Debug/` or `out/Release/` at the repository root.

## Sanitizers

Pass `-DENABLE_SANITIZERS=ON` to a Debug configure to enable AddressSanitizer +
UndefinedBehaviorSanitizer:

```bash
cmake --preset debug -DENABLE_SANITIZERS=ON -B build/asan
cmake --build build/asan
ctest --test-dir build/asan --output-on-failure
```

## Tests

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

45 GoogleTest cases cover primitives, number widening, nested keys, typed
objects, partial JSON, arrays including `std::vector<bool>`, error messages,
copy and move semantics, the write APIs and saving. CTest case `encapsulation`
runs `tests/consumer_smoke.cpp`.

## Structure

- `src/configuration.cppm` — module interface unit: `configuration`, `field`,
  `has_fields`, `error`, `default_config_path`, and the `detail` machinery the
  public templates instantiate
- `src/configuration_impl.cpp` — module implementation unit. The only file in
  the project that includes `nlohmann/json.hpp`, in its global module fragment
- `tests/configuration_test.cpp` — unit tests (synthetic JSON, temp files)
- `tests/consumer_smoke.cpp` — the firewall guard, see below
- `CMakeLists.txt` — CMake 3.30+, FetchContent for nlohmann/json v3.11.3
  (private) + GoogleTest v1.14.0 (tests only)
- `.clang-tidy` — minimal check set, defaults cleared
- `CMakePresets.json` — `debug` and `release`, and matching build and test
  presets. Keep it to those two.

## The firewall — keep it intact

The interface must never name a nlohmann type. Reads go through
`detail::json_view`, writes through `detail::json_writer`, and both are opaque
handles over the parsed tree.

- `nlohmann_json` is linked `PRIVATE`. Making it `PUBLIC` hands consumers an
  include directory and quietly undoes the design.
- `tests/consumer_smoke.cpp` links only `configuration` and has no nlohmann
  include path. If JSON types leak into the interface, that target stops
  building. Treat a failure there as a design regression, not a test bug.
- Verified re-runnable probes: a TU doing `import configuration;` cannot name
  `nlohmann::json` (`use of undeclared identifier`), cannot call the private
  `json_view` constructor, and cannot reach `configuration::document`.
- Measured payoff: a consumer translation unit costs 27 ms to parse when it
  imports the module, against 452 ms when it includes `json.hpp`. This
  repository's own build is not faster — there is one consumer — the saving is
  per additional translation unit.

## Modules facts measured on this toolchain

- Named module inside a `SHARED` library, consumer links the dylib: works, via
  `FILE_SET CXX_MODULES`.
- `import std;`: fails with `module 'std' not found`. libc++ ships a module map
  but no prebuilt std module, so standard headers come from the global module
  fragment instead.
- `export { #include <nlohmann/json.hpp> }` in the purview: fails with
  `declaration of 'timespec' in the global module follows declaration in
  module ...`.
- GMF include plus `export namespace` alias: the module builds and importers
  get `no member named 'json'`. GMF entities stay invisible.
- `import <nlohmann/json.hpp>;` as a header unit: fails, `not known to be a
  header unit`.
- `export namespace` nested inside an exported namespace: ill-formed, `export
  declaration appears within another export declaration`.
- Plain `namespace detail` inside an exported namespace: visible to importers,
  templates and types included.

## Coding Conventions

- Public API names use `snake_case`: `configuration`, `field`, `has_fields`,
  `error`, `default_config_path`.
- Machinery that must be exported so public templates can instantiate it goes
  in `configuration::detail`, and is not a supported user interface.
- Member variables use `snake_case_` with a trailing underscore; template
  parameters and test fixture classes use `snake_case`.
- One error type: `configuration::error`, deriving from `std::runtime_error` so
  existing handlers keep working.

## Clang-tidy

`.clang-tidy` filters headers to `src/`. Checks:
`cppcoreguidelines-init-variables`, `llvm-include-order`,
`readability-braces-around-statements`, `readability-identifier-length` (min 2
chars for variables, parameters, loop counters, exceptions, bindings). Default
checks are cleared — only listed rules apply.

## Gotchas

- GoogleTest 1.14 trips clang 23's `-Wcharacter-conversion` inside
  `gtest-printers.h`, and it shows up in the IDE log on every clean build. The
  warning comes from compiling `gtest-all.cc` and `gmock-all.cc`, not from our
  sources. `CMakeLists.txt` passes `-Wno-character-conversion` to the four
  gtest/gmock targets and to nothing else — verified that our own targets still
  report their warnings under the full `-Wall -Wextra -Wpedantic`. Do not widen
  that suppression.

- A `condition` with `hostSystemName` silently disables every preset that
  inherits it on this toolchain: CMake 4.3.1 and 4.5.1 list no preset for
  `equals Darwin`, `equals macOS`, `equals darwin` or `equals ""`, and report
  `Could not use disabled preset` when you name one. Presets here therefore
  carry no conditions, and the platform logic lives in `CMakeLists.txt`.
- `nlohmann::json` brace-init trap: `json_t{std::string{...}}` selects the
  `initializer_list` constructor and stores a **one-element array**, not a
  string. Assign the `std::string` instead. This produced
  `expected a string, found an array` in `set()` during the migration.
- A `friend class configuration;` inside `configuration::detail` names
  `detail::configuration`. Use `friend class ::configuration::configuration;`
  and forward-declare the class at the top of the namespace before the `detail`
  block.
- `set(key, "text")` deduces `char[N]`, which satisfies no arithmetic concept.
  `detail::text_like` is what makes string literals work — do not replace it
  with a `std::string` check.
- Moving a document leaves the source holding no handle at all. Reads on it
  report every key as absent, and `set`, `save` and `save_as` throw
  `configuration: this object was moved from and holds no document`. Keep any
  new accessor on that pattern: dereferencing `document_` without a check is a
  null pointer read, which the header-only version could not produce.
- `json_view` and `json_writer` do not own anything. They are invalidated by
  `set()`, by a reload and by document destruction, and their constructors are
  private so a consumer cannot fabricate one.
- CMake's module response file (`...cpp.o.modmap`) holds relative `.pcm` paths.
  Run hand-written clang commands from the build directory, or they fail with
  `module file not found` — which silently looks like a pass in probes that
  expect a compile error. Check for that message explicitly.
- Do not list `src/configuration.cppm` in both `add_library()` and
  `target_sources(... FILE_SET CXX_MODULES ...)`: CMake warns that the source
  already belongs to the file set.
- zsh does not word-split unquoted variables, so a shell variable holding two
  `-D` flags reaches CMake as one broken argument. Write such loops as bash
  scripts.
- gtest matchers such as `HasSubstr` need `<gmock/gmock.h>`, not just
  `gtest/gtest.h`.
- `compile_commands.json` is gitignored — copy from
  `cmake-build-debug/compile_commands.json` after regenerating CMake.
- Field names must be string literals with static storage duration: they are
  held as `std::string_view`, so a temporary `std::string` would dangle.
- `configuration(path)` loads and parses eagerly. `configuration()` reads
  nothing, and `save()` falls back to `default_config_path`.
- The test `DefaultConstructorSavesToDefaultPath` changes the process working
  directory and restores it; keep new tests on absolute paths.
- `std::filesystem::unique_path()` is not implemented in Apple libc++ — the
  fixture uses a `std::atomic<int>` counter for directory uniqueness.
- `nlohmann::json::find()` does not accept `std::string_view` — construct a
  `std::string` for the lookup.
- Use unified brace initialization `{}` — avoid parentheses `()`.
- SSH pushes from this machine fail with `Permission denied (publickey)`. Push
  over HTTPS: `git -c credential.helper='!gh auth git-credential' push
  https://github.com/AbstractSoft/configuration.git main`.

## Not yet done

- `install()` and package export for a module library: consumers integrate by
  `add_subdirectory` or FetchContent today. Packaged `find_package` consumption
  is unverified, so do not claim it works.
- GCC and MSVC builds, and `import std;` once a libc++ with a standard-library
  module is available.
