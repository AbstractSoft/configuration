# configuration — AGENTS.md

Header-only C++23 configuration library with compile-time reflection. CMake,
CLion workflow.

## Version

v1.0.4 — `main` branch, pushed to GitHub. Releases v1.0.3 and v1.0.4 are
published; v1.0.3 is the end state of the LeanPub course, v1.0.4 only fixes
where `save()` writes for a default-constructed object.

## Build

```bash
cmake -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-debug
```

Output lands in `out/Debug/` or `out/Release/`.

## Sanitizers

Pass `-DENABLE_SANITIZERS=ON` to enable AddressSanitizer +
UndefinedBehaviorSanitizer (Debug only):

```bash
cmake -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON
cmake --build cmake-build-debug
```

## Tests

Build with tests enabled:

```bash
cmake -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build cmake-build-debug
cd cmake-build-debug && ctest --output-on-failure
```

25 tests covering primitives, nested keys, typed objects, partial JSON, optional
access, nested reflectables, arrays, `set`/`save`/`save_as`, and error handling.

## Structure

- `include/configuration.hpp` — `configuration::configuration`: typed lookups
  by dot-separated key (`get`, `try_get`, `has`), writes (`set`, `save`,
  `save_as`), private `convert`, `find_key` and `load` helpers
- `include/field_reflection.hpp` — `reflectable` CRTP base, `field` descriptor
  and the `has_fields` concept
- `tests/configuration_test.cpp` — unit tests (synthetic JSON, temp files)
- `CMakeLists.txt` — CMake 3.5+, FetchContent for nlohmann/json v3.11.3 +
  GoogleTest v1.14.0
- `.clang-tidy` — minimal check set (defaults cleared)

## Clang-tidy

`.clang-tidy` applies only to `include/` files. Checks:
`cppcoreguidelines-init-variables`, `llvm-include-order`,
`readability-braces-around-statements`, `readability-identifier-length` (min 2
chars for variables, parameters, loop counters, exceptions, bindings). Default
checks are cleared — only listed rules apply.

Known debt: `from_json` and `to_json` name their JSON parameter `j`, which trips
`readability-identifier-length`. It is left alone on purpose — `j` is the
nlohmann/json convention and the course text uses it.

## Coding Conventions

- Public API names use `snake_case`: `configuration`, `reflectable`, `field`,
  `has_fields`, `default_config_path`. The API was PascalCase up to v1.0.2.
- Member variables use `snake_case_` with a trailing underscore; template
  parameters and test fixture classes use `snake_case`.

## Gotchas

- `compile_commands.json` is gitignored — copy from
  `cmake-build-debug/compile_commands.json` after regenerating CMake.
- The library is header-only — no `src/` directory needed.
- `field`, `reflectable` and `has_fields` live at global scope, not inside
  `namespace configuration`.
- `configuration(path)` loads and parses eagerly in the constructor — there is
  no lazy loading. `configuration()` reads nothing and starts with an empty
  object.
- `save()` writes to `config_path_`, which defaults to
  `configuration::default_config_path` (`"./config.json"`), so even a
  default-constructed object has a destination.
- Typed structs must inherit `reflectable<T>` and define `static constexpr auto
  fields()` returning a tuple of `field{...}` descriptors.
- Field names must be string literals (static storage duration) — passing a
  temporary `std::string` will cause a dangling `std::string_view`.
- `std::filesystem::unique_path()` is not implemented in Apple libc++ — use
  `std::atomic<int>` counter for test directory uniqueness instead.
- `nlohmann::json::find()` does not accept `std::string_view` directly —
  construct `std::string` for lookup.
- Use unified brace initialization `{}` — avoid parentheses `()`.
- SSH pushes from this machine fail with `Permission denied (publickey)`. Push
  over HTTPS instead: `git -c credential.helper='!gh auth git-credential' push
  https://github.com/AbstractSoft/configuration.git main`.
