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

// Module partition :document of the configuration module.
// The class callers use: the document itself.

module;

#include <memory>
#include <optional>
#include <string>
#include <string_view>

export module configuration:document;

import :error;
import :field;
import :json;
import :bind;

export namespace configuration
{
    // A JSON document plus the file it came from. The document is owned through
    // a handle: copying a configuration copies the parsed JSON and nothing else.
    //
    // Keys are dot-separated paths. A segment may not be empty, so "a.", ".a"
    // and "a..b" are rejected rather than read as "a" or written with an empty
    // member name.
    //
    // Not synchronized. Concurrent access to one object, even a read next to a
    // write, is a data race; guard it with a mutex. Distinct objects share
    // nothing, so they can be used from different threads.
    //
    // The only exception thrown for bad input or I/O is error. An allocation
    // failure propagates std::bad_alloc, as it does from any standard container.
    class configuration
    {
    public:
        // Reads nothing. The document starts as an empty object and save()
        // writes to default_config_path.
        configuration();

        // Reads and parses config_path immediately: there is no lazy loading.
        // Throws error when the file cannot be opened or is not valid JSON.
        explicit configuration(std::string_view config_path);

        ~configuration();

        // Copying a moved-from object yields another empty one: the source
        // holds no document, and the copy must not dereference that.
        configuration(const configuration& other);
        configuration(configuration&& source) noexcept;
        configuration& operator=(const configuration& other);
        configuration& operator=(configuration&& source) noexcept;

        // Value at key, or default_value when the key is absent. Throws error
        // when the key is malformed or exists but cannot be converted to T.
        // The default is taken by reference, so an existing value costs no copy
        // of it.
        template <detail::readable T>
        [[nodiscard]] T get(std::string_view key, const T& default_value = {}) const
        {
            const auto node = find(key);
            if (!node.is_valid())
            {
                return default_value;
            }

            T result{};
            detail::bind_named(result, node, key);
            return result;
        }

        // Value at key as std::optional<T>, or std::nullopt when the key is
        // absent. Throws error when the key is malformed or exists but cannot
        // be converted to T.
        template <detail::readable T>
        [[nodiscard]] std::optional<T> try_get(std::string_view key) const
        {
            const auto node = find(key);
            if (!node.is_valid())
            {
                return std::nullopt;
            }

            T result{};
            detail::bind_named(result, node, key);
            return result;
        }

        // True when key exists, as a leaf or as an intermediate node. An empty
        // key is never present. Throws error when the key has an empty segment.
        [[nodiscard]] bool has(std::string_view key) const;

        // Writes value at key, creating the intermediate objects the path needs.
        // Throws error when the key is malformed, a path segment exists and is
        // not an object, or value cannot be represented in JSON. The basic
        // exception guarantee applies: a throw may leave the document partially
        // updated. Apply a group of writes to a copy and assign it back to make
        // the group atomic.
        template <detail::storable T>
        void set(std::string_view key, const T& value)
        {
            detail::store(find_for_write(key), value);
        }

        // Writes the document to the path it was loaded from, or to
        // default_config_path when the object was default-constructed.
        void save() const;

        // Writes the document to path, indented by four spaces. Throws error
        // when the path cannot be opened for writing.
        void save_as(std::string_view path) const;

    private:
        // Owns the parsed JSON. Defined in the implementation unit, where the
        // JSON library is visible.
        struct document;

        [[nodiscard]] detail::json_view find(std::string_view key) const;
        [[nodiscard]] detail::json_writer find_for_write(std::string_view key);

        std::unique_ptr<document> document_;
        std::string config_path_{default_config_path};
    };
} // namespace configuration
