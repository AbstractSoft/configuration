# configuration

A header-only C++23 configuration library with compile-time reflection.

## First release

The first release, v1.0.3, covers the complete LeanPub course [How to Build a
Typed JSON Configuration Library in Modern
C++](https://leanpub.com/c/modern_cpp23_config_lib). Every step described in
the course is implemented there: dot-notation traversal, typed objects through
compile-time reflection, partial JSON handling, error reporting, CMake
integration, and the test suite. The current release, v1.0.4, changes one
detail: `save()` now works on a default-constructed object.

## Features

- **Single read** — the JSON file is parsed once, in the constructor, then
  served from memory. Lookups never touch disk.
- **Dot-separated keys** — access nested JSON values with
  `config.get<int>("server.port")`.
- **Typed objects via reflection** — define structs with `reflectable<T>` and
  `fields()` to automatically map JSON to C++ types.
- **Partial JSON support** — missing fields keep their C++ default values
  instead of throwing.
- **Three query APIs** — `get<T>()` with a default, `try_get<T>()` returning
  `std::optional<T>`, and `has()` to check key existence.
- **Write support** — `set()` updates a value and creates intermediate objects
  on the way; `save()` and `save_as()` write the result back to disk.
- **Rich error messages** — field-level errors include the field name for easy
  debugging.
- **Header-only** — no build step required, just include the headers.

## Requirements

- C++23 compiler (Apple Clang 15+, GCC 12+, Clang 15+)
- CMake 3.5 or newer
- [nlohmann/json](https://github.com/nlohmann/json) v3.11+ (fetched
  automatically via CMake FetchContent)

## Usage

### Primitive types

```cpp
#include "configuration.hpp"

configuration::configuration config{"config.json"};

bool enabled   = config.get<bool>("enabled", false);
int port       = config.get<int>("port", 8080);
double timeout = config.get<double>("timeout");

// Optional access
if (const auto path = config.try_get<std::string>("cache.path")) {
    std::cout << *path << '\n';
}

// Key existence check
if (config.has("server.host")) { ... }
```

### Typed structs with reflection

```cpp
#include "field_reflection.hpp"

struct Server : reflectable<Server>
{
    std::string host = "127.0.0.1";
    int port = 8080;

    static constexpr auto fields()
    {
        return std::tuple{
            field{"host", &Server::host},
            field{"port", &Server::port}
        };
    }
};

// JSON: { "server": { "host": "0.0.0.0" } }
auto server = config.get<Server>("server");
// server.host == "0.0.0.0", server.port == 8080 (C++ default preserved)
```

`reflectable`, `field` and `has_fields` are declared at global scope, so they
need no namespace qualifier. Field names must be string literals: they are held
as `std::string_view`, so a temporary `std::string` would dangle.

### Nested reflectable types

```cpp
struct Application : reflectable<Application>
{
    Server server;
    Cache cache;

    static constexpr auto fields()
    {
        return std::tuple{
            field{"server", &Application::server},
            field{"cache", &Application::cache}
        };
    }
};

auto app = config.get<Application>("app");
// app.server.port, app.cache.enabled
```

A reflectable struct also works as an array element:

```cpp
auto accounts = config.get<std::vector<Account>>("accounts");
```

### Creating and saving a configuration

The default constructor starts with an empty document, which is what you want
when writing a file for the first time. `set()` accepts dotted keys and creates
the intermediate objects it needs.

```cpp
configuration::configuration config;

config.set("server.host", "0.0.0.0");
config.set("server.port", 3000);
config.set("cache.enabled", false);

config.save();                  // writes ./config.json
config.save_as("staging.json"); // or anywhere else
```

`save()` writes to the path the file was loaded from. A default-constructed
object has no loaded path, so it falls back to
`configuration::default_config_path`, which is `"./config.json"`.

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

## Build

### CMake

```bash
cmake -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build cmake-build-debug
cd cmake-build-debug && ctest --output-on-failure
```

### Sanitizers

```bash
cmake -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON \
    -DENABLE_SANITIZERS=ON
cmake --build cmake-build-debug
```

## API Reference

| Method | Description |
| --- | --- |
| `configuration()` | Empty document; no file read, saves to `./config.json`. |
| `configuration(path)` | Reads and parses `path` immediately. |
| `get<T>(key, default_value)` | Value at `key`, or `default_value` if absent. |
| `try_get<T>(key)` | `std::optional<T>` — `nullopt` if the key is absent. |
| `has(key)` | `true` if `key` exists, as a leaf or an intermediate node. |
| `set(key, value)` | Writes `value` at `key`, creating intermediate objects. |
| `save()` | Writes to the loaded path, falling back to `./config.json`. |
| `save_as(path)` | Writes the document to `path`, indented by 4 spaces. |

Every lookup takes a dotted `key`; an empty key is treated as absent. Methods
throw `std::runtime_error` when the file cannot be opened or parsed, when a key
exists but cannot be converted to `T`, when a `set()` path segment is not an
object, and field-level conversion failures name the offending field.

For struct types, `T` must either inherit `reflectable<T>` or be one nlohmann
knows how to convert — including containers of such types.

## Learn How This Was Built

If you want a step-by-step walkthrough of every design decision — CRTP
reflection, dot-notation traversal, CMake integration, and testing — the full
course is available on LeanPub:
[How to Build a Typed JSON Configuration Library in Modern
C++](https://leanpub.com/c/modern_cpp23_config_lib)

## License

Copyright (C) 2026 Eduard Ghergu, PhD

Licensed under the Apache License, Version 2.0.
