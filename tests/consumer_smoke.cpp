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

// The encapsulation check. This target links nothing but the configuration
// library: no nlohmann include path, no header of ours. If a JSON type creeps
// back into the module interface, or the library starts exporting its
// dependency, this file stops compiling — which is the point of the test.

#include <cstdio>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

import configuration;

namespace
{
    struct endpoint
    {
        std::string host = "127.0.0.1";
        int port = 8080;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{"host", &endpoint::host},
                configuration::field{"port", &endpoint::port}
            };
        }
    };

    // Plain C stdio, on purpose. This runs on the failure path, sometimes while
    // an exception is already being handled, and the formatting and allocation
    // std::println needs can throw — a throw from a handler is std::terminate,
    // which would hide the very failure this target reports.
    [[nodiscard]] int fail(std::string_view what)
    {
        std::fputs("FAIL: ", stderr);
        std::fwrite(what.data(), 1, what.size(), stderr);
        std::fputc('\n', stderr);
        return 1;
    }

    // The checks themselves. Any exception escaping here is a library fault
    // this target exists to surface, so main turns it into a reported failure
    // rather than letting it leave main.
    [[nodiscard]] int verify()
    {
        configuration::configuration config;

        config.set("api.host", "0.0.0.0");
        config.set("api.port", 3000);
        config.set("ports", std::vector<int>{8080, 9090});
        config.set("flags", std::vector<bool>{true, false});
        config.set("primary", endpoint{"10.0.0.1", 80});

        if (config.get<std::string>("api.host") != "0.0.0.0") { return fail("string read"); }
        if (config.get<int>("api.port") != 3000) { return fail("integer read"); }
        if (!config.has("api")) { return fail("has() on an intermediate node"); }
        if (config.has("nope")) { return fail("has() on an absent key"); }

        const auto primary = config.get<endpoint>("primary");
        if (primary.host != "10.0.0.1" || primary.port != 80) { return fail("typed read"); }

        const auto ports = config.get<std::vector<int>>("ports");
        if (ports.size() != 2 || ports[1] != 9090) { return fail("array read"); }

        // std::vector<bool> is the proxy-reference case the binding has to sidestep.
        const auto flags = config.get<std::vector<bool>>("flags");
        if (flags.size() != 2 || !flags[0] || flags[1]) { return fail("bool array read"); }

        const auto port = config.try_get<int>("api.port");
        if (!port || *port != 3000) { return fail("try_get() read"); }
        if (config.try_get<int>("api.missing").has_value()) { return fail("try_get() on absent key"); }

        // A consumer catches the library's own error type without naming anything
        // from the JSON implementation.
        try {
            (void)config.get<int>("api.host");
            return fail("reading a string as an integer should throw");
        } catch (const configuration::error& rejection) {
            if (!std::string_view{rejection.what()}.contains("number")) {
                return fail("error message does not name the expected type");
            }
        }

        if (configuration::default_config_path != "./config.json") { return fail("default path"); }

        std::puts("consumer smoke ok");
        return 0;
    }
} // namespace

int main()
{
    try
    {
        return verify();
    }
    catch (const std::exception& failure)
    {
        return fail(failure.what());
    }
}
