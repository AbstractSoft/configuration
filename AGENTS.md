# configuration — AGENTS.md

C++23 configuration library built on named modules. One compiled shared
library, compile-time reflection, JSON implementation hidden behind an opaque
interface. CMake plus Ninja, CLion workflow.

## Version

v2.0.4 — the modules migration, plus the review fixes. It is not header-only
and it diverges from the LeanPub course code on purpose. The 1.x line (tag
v1.0.4) is the release that matches the book; do not backport module changes
into it.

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

58 GoogleTest cases cover primitives, number widening, nested keys, typed
objects, partial JSON, arrays including `std::vector<bool>`, error messages,
nesting depth, integer range limits, copy and move semantics including the
moved-from state, the write APIs and saving. CTest case
`encapsulation` runs `tests/consumer_smoke.cpp`. Run with
`--gtest_shuffle --gtest_repeat=3` to confirm order independence.

## Structure

- `src/configuration.cppm` — primary module interface unit. It contains no
  declarations of its own, only the `export import` of the five partitions, so
  a consumer writes one `import configuration;` and sees the whole surface
- `src/configuration_error.cppm` — partition `:error`: `error`,
  `default_config_path`, and the forward declaration of `configuration`. The
  foundation, it imports nothing
- `src/configuration_field.cppm` — partition `:field`: `field`, its deduction
  guide, `detail::is_field`, `detail::is_vector` and the `has_fields` concept
- `src/configuration_json.cppm` — partition `:json`: `detail::kind`,
  `detail::json_view`, `detail::json_writer`. No type from the JSON library
  appears in it
- `src/configuration_bind.cppm` — partition `:bind`: the `detail` concepts and
  the recursive `bind`/`store` machinery, plus `max_bind_depth`
- `src/configuration_document.cppm` — partition `:document`: the
  `configuration` class itself
- `src/configuration_impl.cpp` — module implementation unit. The only file in
  the project that includes `nlohmann/json.hpp`, in its global module fragment

- `tests/configuration_test.cpp` — unit tests (synthetic JSON, temp files). Its
  bound structs, helper functions and the fixture live in one anonymous
  namespace: nothing there needs external linkage, and internal linkage keeps
  the names out of any other translation unit
- `tests/consumer_smoke.cpp` — the firewall guard, see below
- `CMakeLists.txt` — CMake 3.30+, FetchContent for nlohmann/json v3.11.3
  (private) + GoogleTest v1.14.0 (tests only)
- `.clang-tidy` — curated check set, defaults cleared, see Clang-tidy
- `CMakePresets.json` — `debug` and `release`, and matching build and test
  presets. Keep it to those two.

## Module partitions

Dependency order, which must stay acyclic:
`:error` ← `:field`, `:json` ← `:bind` ← `:document`. The primary unit imports
nothing itself; it only re-exports.

Adding a type means adding a partition file, listing it in the
`FILE_SET CXX_MODULES` block, and re-exporting it from the primary interface.

Splitting one module across files is organisation, not build speed. Measured
rebuild of all targets, best of 3, Apple silicon, clang 23.1.6, Ninja:

| Touched file | Partitions | Single interface |
| --- | --- | --- |
| a module interface unit | 3045 ms | 2493 ms |
| the implementation unit | 1607 ms | 1557 ms |

Any partition change rebuilds the module BMI and every importer, so the split
costs about half a second per interface edit and buys nothing in build time.

It also costs the consumer. Parsing a translation unit that binds its own
structs went from 132 ms with one interface file to 184 ms with six, and a
trivial consumer from 28 ms to 36 ms, because importing loads six interface
files instead of one. Both numbers were taken against the same compiler with
`-fsyntax-only`, minimum of 7 warm runs, idle machine. If a future change needs
the import cost back, merging the partitions is the lever.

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
- Measured payoff: a consumer translation unit that includes `json.hpp` takes
  446 ms to parse; importing the module takes 28 ms for a trivial file and
  132 ms when it binds its own structs. The saving scales with how little of
  the interface the file uses, and this repository's own build is not faster,
  because there are only two consumers here.

## Modules facts measured on this toolchain

- Named module inside a `SHARED` library, consumer links the dylib: works, via
  `FILE_SET CXX_MODULES`.
- `import std;`: fails with `module 'std' not found`. libc++ ships a module map
  but no prebuilt std module, so standard headers come from the global module
  fragment instead.
- `import <cstdint>;`, or any standard header as a header unit: fails with
  `cannot be imported because it is not known to be a header unit`. A header
  unit needs a BMI of its own plus a matching
  `-fmodule-file='<cstdint>=…'` on the library and on every consumer, which
  CMake's `CXX_MODULES` file set does not manage for standard headers. The same
  failure was recorded earlier for `import <nlohmann/json.hpp>;`.
- A GMF include is not a delivery mechanism, so every partition includes what it
  names. A consumer TU that writes `import configuration;` with no includes of
  its own cannot name `std::int64_t`: `declaration here is not visible`.
- Removing one GMF include usually still compiles, because libc++ headers chain
  to each other: `:json` builds without `<cstdint>`, and still without
  `<cstdint>` and `<string>` together, and only fails once `<string_view>` goes
  too. That is libc++ internals, not a promise — the direct includes stay.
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

- Comments are plain `// text`. Never a banner or rule line: no
  `// ---------- Section ----------`, no `// =====`, and in `CMakeLists.txt` no
  `# ── Section ──`. A section heading is one comment line of its own, and a
  multi-line heading just wraps as plain `//` lines.
- Public API names use `snake_case`: `configuration`, `field`, `has_fields`,
  `error`, `default_config_path`.
- Machinery that must be exported so public templates can instantiate it goes
  in `configuration::detail`, and is not a supported user interface.
- Member variables use `snake_case_` with a trailing underscore; template
  parameters and test fixture classes use `snake_case`.
- `json_writer` is a non-owning handle, so its mutators are `const`: the handle
  is not modified, the node it points at is, the same shallow const
  `std::span::operator[]` uses. `find_for_write` is not const, so a `const
  configuration` cannot obtain a writer. Do not "fix" either one in isolation;
  the declarations and the definitions in `configuration_impl.cpp` have to
  agree, or the build fails with `out-of-line definition ... does not match`.
- One error type: `configuration::error`, deriving from `std::runtime_error` so
  existing handlers keep working.

## Clang-tidy

`.clang-tidy` filters headers to `src/` and clears the default checks, so only
the listed rules apply: `bugprone-branch-clone`, `bugprone-exception-escape`,
`bugprone-unchecked-optional-access`, `bugprone-use-after-move`,
`cppcoreguidelines-init-variables`, `cppcoreguidelines-pro-type-vararg`,
`llvm-include-order`, `misc-use-internal-linkage`, `modernize-type-traits`,
`modernize-use-nodiscard`, `performance-faster-string-find`,
`readability-braces-around-statements`,
`readability-container-contains`, `readability-convert-member-functions-to-static`,
`readability-identifier-length` (min 2 chars for variables, parameters, loop
counters, exceptions, bindings), `readability-make-member-function-const`,
`readability-redundant-typename`, `readability-simplify-boolean-expr`. Every
unit is clean under it, including `tests/`.

Three rules are deliberately not enabled, because the code is right and the
check is not: `cppcoreguidelines-non-private-member-variables-in-classes`
(a GoogleTest fixture keeps its members `protected`), `misc-include-cleaner`
(it asks for a header that another module partition is supposed to provide), and
`modernize-use-std-print` (the smoke target's reporting path must not throw; see
`fail()`). Two findings carry a `NOLINT` with the reason in the comment above:
`find_for_write` stays non-const on purpose, and the `int64_t` range guard in
`as_int64()` has to keep its negated form or NaN gets through.

Run it from the repository root with `-p build/debug`. If it reports something
impossible — a name that exists reported as missing, an initialized variable
reported as uninitialized — rebuild first and run again. Stale module PCMs in the
build tree or in the IDE's clangd cache produce exactly that, and the second run
after a rebuild is clean. Do not write down a "tool bug" before checking this.

## Gotchas

- A partition that exports only `detail` names — `:json` and `:bind` — opens
  `export namespace configuration::detail { ... }` directly. A partition that
  exports public names as well — `:field` — opens `export namespace
  configuration { ... }` and re-opens a plain `namespace detail` inside it,
  because `export namespace` cannot nest. Either way a declaration that lands in
  `configuration` instead of `configuration::detail` silently changes the
  interface, and the implementation unit then fails with `out-of-line
  definition does not match any declaration`. That failure is how this was
  found, twice.

- Catch `json_t::exception`, never `json_t::parse_error`, in `parse_into`. A
  number that overflows a double comes out as
  `json.exception.out_of_range.406`, which derives from `std::exception` and not
  from `std::runtime_error`, so the narrow catch let it escape and called
  `std::terminate`. The test `NumberOverflowOnLoadThrowsConfigurationError`
  guards it; 1.x had the same hole.
- `save_as()` must serialise into a `std::string` before opening the file.
  Opening truncates, and `dump()` throws
  `json.exception.type_error.316` on a string member holding bytes that are not
  valid UTF-8 — so dumping after opening would destroy the existing file and
  leave an empty one. The test `InvalidUtf8OnSaveThrowsAndKeepsTheOldFile`
  guards the order.
- The contract is that `configuration::error` is the only type that escapes.
  That holds for malformed input, not for allocation failure: a `std::bad_alloc`
  still escapes, as it does from any standard container.
- `detail::bind()` and `detail::store()` both recurse once per object or array
  hop. Both are capped by `detail::max_bind_depth`, because an uncapped
  12 000-level document overflowed the 8 MB stack and killed the process with
  SIGSEGV, and a 100 000-level object built in memory did the same through
  `store()` before that side was capped too. Do not raise the limit without
  thinking about the caller's stack, and do not remove either check.
- Integer conversions are range-checked in both directions. Reading checks
  `detail::fits_integer` before narrowing, because 3000000000 into a `short`
  used to land on 24064 silently. `json_view::as_int64()` range-checks a float
  before casting, because converting a `double` outside the `int64_t` range is
  undefined behaviour and `1e300` is valid JSON. Writing rejects an unsigned
  value above `INT64_MAX` instead of storing it as a negative number. The
  float-to-int truncation (`2.75` reads as `2`) is deliberate and tested.
- Copying a moved-from `configuration` yields another empty one. It used to
  dereference the null `document_` handle and crash; the copy constructor and
  copy assignment both test the handle first. Any new special member has to do
  the same, because move leaves the source holding no document at all.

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
- `compile_commands.json` at the repository root is the file clangd and
  clang-tidy find first, because they search the source's own directory and then
  its parents. It is gitignored, and a stale copy is worse than none: the one
  that sat here from the header-only era had five entries and no entry for any
  `src/*.cppm` or `configuration_impl.cpp`, so the IDE analysed those files with
  fallback flags — C++20 and no module map — and reported impossible things:
  `Variable 'current' is not initialized` on an initialized pointer, "member
  function can be made const", "no type named 'readable'". The C++20 fallback
  also breaks on the C++23 standard library, e.g. `std::string_view::contains`,
  which makes the whole enclosing function fail to parse.
  Refresh it after every configure:
  `cp build/debug/compile_commands.json .`
  It must stay out of git — the paths are absolute and machine-specific. It was
  tracked once, in `21b89cf`, which is how a stale copy reached every clone; the
  `.gitignore` rule in `632536c` came too late to apply to a tracked file, so it
  was removed from the index later.
- After refreshing it, delete the IDE's module PCMs or it keeps analysing with
  the old ones: `find ~/Library/Caches/JetBrains -type d -name cpp20 -path
  "*clangd_modules*"`. A `cpp20` directory holding `configuration-*.pcm` means
  the project was analysed at the wrong standard. The cache rebuilds on next
  open. Do the same for clang-tidy inside the build tree: if it reports a name
  that exists, rebuild and run again before believing it.
- Field names must be string literals with static storage duration: they are
  held as `std::string_view`, so a temporary `std::string` would dangle.
- `configuration(path)` loads and parses eagerly. `configuration()` reads
  nothing, and `save()` falls back to `default_config_path`.
- The test `DefaultConstructorSavesToDefaultPath` changes the process working
  directory and restores it; keep new tests on absolute paths.
- `std::filesystem::unique_path()` is not implemented in Apple libc++ — the
  fixture uses a `std::atomic<int>` counter for directory uniqueness.
- nlohmann's default object comparator is `std::less<>`, so `find`, `contains`
  and `operator[]` take a `std::string_view` key directly. Constructing a
  `std::string` for every path segment only allocates; the traversal passes the
  view through.
- Character types are rejected on purpose. `char` is integral, so without the
  `detail::character` guard `set("k", 'c')` stored 97. `readable` and `storable`
  both exclude `char`, `wchar_t`, `char8_t`, `char16_t` and `char32_t`, and
  `bind` and `store` carry a static_assert for a character member inside a bound
  struct.
- Every dot-separated key segment must be non-empty. `"a."`, `".a"` and
  `"a..b"` throw `configuration::error`; before that check `find("a.")` returned
  the node for `"a"` and `set("a.", v)` wrote a member named `""`. An empty key
  is still absent on read, as documented, and rejected on write.
- `get` takes its default by `const T&`, so an existing value does not copy it.
  A default argument of `{}` binds a temporary to the reference, which is why
  `get<int>("k")` still works.
- A `configuration` is not synchronized. One object touched by two threads, even
  a read next to a write, is a data race; distinct objects share nothing. The
  class comment and the README both state it.
- `set()` gives the basic exception guarantee: a throw may leave the document
  partially updated, because staging the value would copy the document per
  write. The class comment says so and points at copy-and-assign for atomic
  groups.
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
