/*
 * Configuration library
 *
 * Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Fuzz target for the two surfaces that eat untrusted input: the JSON parser
// behind configuration(path), and the dot-separated key traversal in get(),
// has() and set(). It is an EXCLUDE_FROM_ALL target, so it is never part of the
// default build and never a ctest case, but it is in compile_commands.json and
// therefore visible to clang-tidy. Build and run it with:
//
//   cmake --build build/debug --target fuzz_configuration
//   DYLD_LIBRARY_PATH=out/Debug out/Debug/fuzz_configuration -max_total_time=60
//
// Configure a build directory with -DENABLE_SANITIZERS=ON to instrument the
// library as well; the harness alone leaves the parser, which lives in the
// shared library, unsanitized.

import configuration;

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>

namespace
{
    struct endpoint
    {
        std::string host;
        int port = 0;
        std::vector<int> ports;
        std::vector<endpoint> children;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{"host", &endpoint::host},
                configuration::field{"port", &endpoint::port},
                configuration::field{"ports", &endpoint::ports},
                configuration::field{"children", &endpoint::children}
            };
        }
    };

    std::filesystem::path scratch_path()
    {
        static const auto path = std::filesystem::temp_directory_path() / "configuration_fuzz.json";
        return path;
    }

    // Key characters that matter for the traversal: the separator, an empty
    // segment, a leading and a trailing dot, plus ordinary letters.
    [[nodiscard]] char key_char(const std::uint8_t byte)
    {
        static constexpr char alphabet[] = "ab..c";
        return alphabet[byte % (sizeof(alphabet) - 1)];
    }

    [[nodiscard]] std::string make_key(const std::uint8_t* data, const std::size_t size)
    {
        const auto length = (size == 0) ? 0u : (data[0] % 8u) + 1u;
        std::string key;
        for (std::size_t index = 0; index < length; ++index)
        {
            key += key_char(data[index % (size == 0 ? 1 : size)]);
        }
        return key;
    }

    void read_everything(const configuration::configuration& config, const std::string& key)
    {
        (void)config.has(key);
        (void)config.get<int>(key, -1);
        (void)config.get<bool>(key, false);
        (void)config.get<double>(key, 0.0);
        (void)config.get<std::string>(key, std::string{});
        (void)config.try_get<std::int64_t>(key);

        // The shapes the binding rejects by throwing, and the ones it fills in.
        (void)config.get<std::vector<int>>(key);
        (void)config.get<std::vector<std::string>>(key);
        (void)config.get<std::vector<bool>>(key);
        (void)config.get<endpoint>(key);
        (void)config.get<std::vector<endpoint>>(key);
    }

    void fuzz_document(const std::uint8_t* data, std::size_t size)
    {
        std::ofstream file{scratch_path(), std::ios::binary};
        // uint8_t is unsigned char, so reaching the bytes as chars is defined.
        file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        file.close();

        try {
            const configuration::configuration config{scratch_path().string()};
            read_everything(config, make_key(data, size));
            read_everything(config, "");
            read_everything(config, ".");
            read_everything(config, "a.b.c.d.e.f");
        } catch (const configuration::error&) {
            // Malformed input is the expected outcome of most iterations.
        }
    }

    void fuzz_writer(const std::uint8_t* data, std::size_t size)
    {
        configuration::configuration config;
        const auto key = make_key(data, size);

        try {
            if (size > 1) { config.set(key, static_cast<int>(data[1])); }
            if (size > 2) { config.set(key, data[2] != 0); }
            if (size > 3) { config.set(key, std::string{key}); }
            if (size > 4) { config.set(key, std::vector<int>{}); }
            if (size > 5) { config.set(key, std::vector<std::string>{std::string{key}, {}}); }
            // One brace, not two: endpoint{{...}} is a single initializer
            // clause, and clang accepts it as a value-initialized object, so
            // every member stayed empty and this line fed nothing.
            if (size > 6) { config.set(key, endpoint{std::string{key}, 1, {}, {}}); }

            // Raw bytes as a string member: dump() rejects anything that is not
            // valid UTF-8, and that rejection has to arrive as error rather than
            // as a json exception escaping the module. uint8_t is unsigned char,
            // so reading the bytes as chars is defined.
            if (size > 7)
            {
                config.set("blob", std::string(reinterpret_cast<const char*>(data),
                                               (size < 24) ? size : 24));
            }

            read_everything(config, key);
            config.save_as(scratch_path().string());

            const configuration::configuration reloaded{scratch_path().string()};
            read_everything(reloaded, key);
        } catch (const configuration::error&) {
            // A path that runs into a scalar is a legitimate rejection.
        }
    }
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, const std::size_t size)
{
    if (size < 3)
    {
        return 0;
    }

    // Half of the runs feed the parser, the other half the writer.
    if (data[0] & 1)
    {
        fuzz_document(data + 1, size - 1);
    }
    else
    {
        fuzz_writer(data + 1, size - 1);
    }

    return 0;
}
