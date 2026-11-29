# configuration

A C++23 configuration library with compile-time reflection, built on named
modules. JSON parsing lives inside a shared library, so consumers import one
module and never see the JSON implementation.

## Releases

The first release, v1.0.3, covers the complete LeanPub course [How to Build a
Typed JSON Configuration Library in Modern
C++](https://leanpub.com/c/modern_cpp23_config_lib) — dot-notation traversal,
typed objects through compile-time reflection, partial JSON handling, error
reporting, CMake integration and the test suite, all as a header-only library.
v1.0.4 fixed where `save()` writes for a default-constructed object.

**v2.0.0 was the modules migration, and it deliberately diverges from the
course code.** It is no longer header-only, it links dynamically, and it hides
the JSON library behind an opaque interface. Stay on the 1.x line for code that
matches the book. v2.0.1 changes no API: it turns the fuzz target into a CMake
target and fixes the struct branch of that target, which had been feeding an
empty object instead of the fuzz data. v2.0.2 fixes two crash paths and three
silent integer conversions found in review: copying a moved-from object, a
`double` outside the `int64_t` range, narrowing on read, an unsigned value above
`INT64_MAX` on write, and an uncapped recursion in `store()`. v2.0.3 tightens
the contract: malformed keys throw, character types are rejected, `get` takes
its default by reference, and reading and writing have separate concepts.

## Why modules here

A module cannot re-export a third-party header on current tooling: including
`json.hpp` in the module purview collides with SDK declarations, and entities
brought in through the global module fragment stay invisible to importers. The
JSON types therefore do not appear in the interface at all. Reads go through an
opaque `json_view`, writes through an opaque `json_writer`, and `json.hpp` is
compiled once, in one translation unit, inside the library.

What that buys, measured on Apple silicon, upstream LLVM 23.1.6, `-fsyntax-only`
per translation unit, minimum of 7 warm runs on an idle machine. The saving
depends on how much of the interface a file actually uses:

| Consumer translation unit | Front-end time |
| --- | --- |
| 1.x, includes `<nlohmann/json.hpp>` | 446 ms |
| 2.0, single interface unit, trivial `get`/`set` | 28 ms |
| 2.0, single interface unit, binding a struct | 132 ms |
| 2.0, partitioned interface, trivial `get`/`set` | 36 ms |
| 2.0, partitioned interface, binding a struct | 184 ms |

So a real consumer that binds its own types compiles about 2.4x faster than the
header version, not the 16x a trivial file shows. Splitting the interface into
partitions, one type per file, costs the consumer roughly 40% of that back,
because importing loads six interface files instead of one.

This does **not** make the repository's own build faster — there are two
consumers here — and the JSON templates are no longer instantiated into every
binary that uses the library.

The symbol tables agree. A consumer binary built against the module contains no
nlohmann symbols and no undefined reference to one — `nm` reports 0 of each —
while `libconfiguration.2.dylib` holds 1466 of them. What crosses the boundary
are calls on the opaque handles: `json_writer::write`, `json_writer::member`,
`json_view::as_int64`. The JSON code is compiled once, into the shared library.
Check it yourself with:

```bash
nm -C out/Debug/configuration_consumer_smoke | grep -c nlohmann
```

Three more things fall out of the boundary: ODR violations surface at compile
time rather than link time, macros from the JSON library cannot leak into a
consumer, and a consumer that tries to name `nlohmann::json` without asking for
it gets `use of undeclared identifier` — the encapsulation is enforced by the
build, guarded by the `configuration_consumer_smoke` target.

## Requirements

- Upstream LLVM/Clang. Verified on 23.1.6 (Homebrew `llvm`); that is the only
  version this build has been run with here, so treat anything older as
  untested rather than supported.
  **Apple clang does not work**: it has no named-module support. On macOS the
  build picks upstream LLVM by itself and prints which compiler it chose; see
  Build and test below.
- CMake 3.30 or newer, with Ninja. Verified on CMake 4.5.1, CLion's bundled
  CMake 4.3.1, and Ninja 1.13.2.
- A JSON library for the build of the library itself: nlohmann/json v3.11.3,
  fetched by CMake and kept a private dependency.

`import std;` is not used. The libc++ in this Homebrew bottle ships a module
map but no standard-library module, so `import std;` fails with `module 'std'
not found`. The standard headers this library exposes come from the global
module fragment instead, which is the supported path for a toolchain without a
prebuilt `std`.

## Usage

```cpp
import configuration;

#include <iostream>
#include <string>
#include <tuple>
#include <vector>

struct Server
{
    std::string host = "127.0.0.1";
    int port = 8080;

    static constexpr auto fields()
    {
        return std::tuple{
            configuration::field{"host", &Server::host},
            configuration::field{"port", &Server::port}
        };
    }
};

int main()
{
    configuration::configuration config{"config.json"};

    int port = config.get<int>("server.port", 8080);
    auto path = config.try_get<std::string>("cache.path");
    bool present = config.has("server.host");

    Server server = config.get<Server>("server");   // absent keys keep defaults
    auto servers = config.get<std::vector<Server>>("servers");
}
```

`reflectable<T>` is gone: it existed only to inject the hooks the old JSON
mapping needed. A type is bindable when it has a `fields()` function, and the
`has_fields` concept checks it.

### Writing and saving

```cpp
configuration::configuration config;              // empty document

config.set("server.host", "0.0.0.0");             // creates intermediate objects
config.set("server.port", 3000);
config.set("servers", std::vector<Server>{{"0.0.0.0", 80}});

config.save();                  // to the loaded path, or ./config.json
config.save_as("staging.json"); // anywhere else
```

Supported element types for `get<T>()`, `try_get<T>()` and `set()`: `bool`,
integers, floating point numbers, `std::string`, `std::vector` of those, and any
type with `fields()`. `set()` additionally accepts `std::string_view`,
`const char*` and string literals, because they are copied into the document;
they cannot be read back, since the document owns no string for a view to point
at. Character types are rejected on both sides: `set("k", 'c')` would otherwise
store 97. The constraint is a concept on the public entry points, so an
unsupported type is reported at the call site.

### Errors

Every failure — a file that cannot be opened, malformed JSON, a value that will
not convert, a write path that hits a non-object — throws
`configuration::error`, which derives from `std::runtime_error`. Messages name
the key that was asked for, and nested types and array elements chain their
names. These are the strings the library actually prints:

```text
key 'server.port': configuration: expected a number, found a string
key 'ports': element 1: configuration: expected a number, found a string
key 'app': field 'server': field 'port': configuration: ...
```

Allocation failure is the one exception to that rule: `std::bad_alloc` escapes,
as it does from any standard container.

A `configuration` is not synchronized. Concurrent access to one object, even a
read next to a write, is a data race and needs external locking. Distinct
objects share nothing and can be used from different threads.

`set()` provides the basic exception guarantee: when it throws, the document may
be partially updated. To make a group of writes atomic, apply them to a copy and
assign it back.

## Integrate it

```cmake
add_subdirectory(configuration)
target_link_libraries(your_target PRIVATE configuration::configuration)
```

Then write `import configuration;` in the translation units that use it. The
dependency is linked `PRIVATE` on purpose: consumers get no nlohmann include
directory. The module is split into interface partitions, one type per file, but
that is an implementation detail of the library: the import is unchanged.

## Build and test this repository

Two presets, `debug` and `release`:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

On macOS the configure step selects upstream LLVM by itself when the compiler
CMake would otherwise pick is an Apple one, and says so:

<!-- The line below is verbatim configure output, so it exceeds the usual
     width; markdownlint is off for the block rather than the text shortened. -->
<!-- markdownlint-disable MD013 -->
```text
-- CMAKE_CXX_COMPILER: /usr/bin/c++ has no named modules; using upstream LLVM at /opt/homebrew/opt/llvm
```
<!-- markdownlint-enable MD013 -->

That is why CLion reloads cleanly without a toolchain setting. Pass
`-DCONFIGURATION_PREFER_LLVM=OFF` to opt out, though this library cannot build
with Apple clang.

58 unit tests cover primitives, number widening, nested keys, typed objects,
partial JSON, arrays including `std::vector<bool>`, error messages, nesting
depth, integer range limits, copy and move semantics including the moved-from
state, the write APIs and saving. `ctest` also runs
the `encapsulation` test, which is the consumer smoke target described above.

Add `-DENABLE_SANITIZERS=ON` to a Debug configure for AddressSanitizer and
UndefinedBehaviorSanitizer. The build passes `-fno-sanitize-recover=all`, so
undefined behaviour aborts the run instead of printing a line and carrying on.
There is also a fuzz target over the parser, the key traversal and the writer.
It is an `EXCLUDE_FROM_ALL` target, so it never builds by default and is not a
ctest case; `AGENTS.md` has the command.

## JSON format

```json
{
    "enabled": true,
    "port": 8080,
    "server": {
        "host": "0.0.0.0",
        "port": 3000
    },
    "cache": {
        "enabled": false,
        "path": "/var/cache/app"
    }
}
```

## API Reference

| Name | Description |
| --- | --- |
| `configuration()` | Empty document; reads nothing, saves to `./config.json`. |
| `configuration(path)` | Reads and parses `path` immediately. |
| `get<T>(key, default_value)` | Value at `key`, else default. Bad keys throw. |
| `try_get<T>(key)` | `std::optional<T>` — `nullopt` if the key is absent. |
| `has(key)` | `true` if `key` exists as a leaf or node; bad keys throw. |
| `set(key, value)` | Writes `value` at `key`. Basic exception guarantee. |
| `save()` | Writes to the loaded path, falling back to `./config.json`. |
| `save_as(path)` | Writes to `path`, indented by 4 spaces. |
| `field` | A name and a pointer-to-member, one entry of `fields()`. |
| `has_fields` | Concept: `T::fields()` returns a tuple of `field`. |
| `error` | Only exception for bad input or I/O; `std::bad_alloc` escapes. |
| `default_config_path` | `"./config.json"`. |

Keys are dot-separated; a segment may not be empty, so `"a."`, `".a"` and
`"a..b"` throw instead of reading as `"a"`. An empty key is never present on
read, and `set("", value)` throws. A document nested deeper than 128 binding
hops — about 64 levels of alternating objects and arrays — is rejected with
`configuration::error`; before that limit existed, such a file overflowed the
stack and killed the process.

## Migrating from 1.x

- `#include "configuration.hpp"` becomes `import configuration;`.
- `configuration::configuration` is unchanged; it now lives in a compiled
  library, so you link `configuration::configuration` instead of adding an
  include directory.
- `reflectable<T>` is removed. Delete the base class; `fields()` is enough.
- `field` and `has_fields` moved from the global namespace into
  `namespace configuration`.
- `nlohmann::json` no longer appears anywhere in the interface. Code that read
  JSON through the library is unaffected; code that reached for
  `nlohmann::json` itself now needs its own dependency on it.
- The `from_json`/`to_json` hooks `reflectable<T>` injected are gone with it.
  Serialising a bound struct into a `nlohmann::json` of your own now takes
  `NLOHMANN_DEFINE_TYPE_*` or your own serializer — the library writes structs
  into documents through `set()`.
- `std::runtime_error` becomes `configuration::error`, which derives from it,
  so existing catch handlers keep working.

## License

Copyright (C) 2026 Eduard Ghergu, PhD

Licensed under the Apache License, Version 2.0.
