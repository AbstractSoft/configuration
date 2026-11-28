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

// Module partition :error of the configuration module.
// The exception type and the default file path. The foundation: no imports.

module;

#include <stdexcept>
#include <string_view>

export module configuration:error;

export namespace configuration
{
    // Forward declaration so the opaque handles below can befriend it: a friend
    // declaration naming an unqualified class resolves in the innermost
    // enclosing namespace, which here would be configuration::detail.
    class configuration;

    // The file a default-constructed document writes to when nothing else is given.
    inline constexpr std::string_view default_config_path = "./config.json";

    // Every failure this library reports is an error: a file that cannot be
    // opened or parsed, a key whose value cannot be converted, and a write path
    // that runs into a node that is not an object.
    class error : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };
} // namespace configuration
