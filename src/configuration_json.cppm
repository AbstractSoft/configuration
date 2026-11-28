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

// Module partition :json of the configuration module.
// The opaque JSON handles. Nothing here names a type from the JSON library.

module;

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

export module configuration:json;

import :error;

export namespace configuration
{
    namespace detail
    {
        enum class kind : unsigned char
        {
            invalid,
            null_value,
            boolean,
            integer,
            real,
            string,
            array,
            object
        };

        // Read-only, non-owning view of one node inside a parsed document.
        // A view is valid while the document that produced it is alive and
        // unmodified; any set(), load or destruction invalidates it. An invalid
        // view is what an absent key looks like.
        class json_view
        {
        public:
            [[nodiscard]] bool is_valid() const noexcept
            {
                return node_ != nullptr;
            }

            [[nodiscard]] kind type() const noexcept;
            [[nodiscard]] std::size_t size() const noexcept;

            // Object member by name, or array element by index. Invalid when the
            // node has the wrong shape, the name is absent or the index is out of
            // range.
            [[nodiscard]] json_view at(std::string_view name) const;
            [[nodiscard]] json_view at(std::size_t index) const;

            // Each throws error when the node cannot be read as that type.
            [[nodiscard]] bool as_bool() const;
            [[nodiscard]] std::int64_t as_int64() const;
            [[nodiscard]] double as_double() const;
            [[nodiscard]] std::string as_string() const;

            // Throws error unless the node holds a value of the given kind, with
            // both the expected and the actual kind named in the message. Used by
            // the binding helpers, so a wrongly shaped node is reported once at
            // the depth where it was found.
            void require(kind expected) const;

        private:
            friend class ::configuration::configuration;

            json_view() noexcept = default;

            explicit json_view(const void* node) noexcept
                : node_(node)
            {
            }

            const void* node_ = nullptr;
        };

        // A created-or-found node ready to receive a value. Members and elements
        // are created on demand, and a node holding the wrong kind of value is
        // replaced rather than merged into.
        class json_writer
        {
        public:
            void write(bool value);
            void write(std::int64_t value);
            void write(double value);
            void write(std::string_view value);

            [[nodiscard]] json_writer member(std::string_view name);
            [[nodiscard]] json_writer element();

            // Replaces the node with an empty array. Needed before writing a
            // container, so that an empty one stores [] and not the {} that
            // find_for_write created as a placeholder.
            void as_array();

        private:
            friend class ::configuration::configuration;

            // Writers always come from a real node. A default-constructed writer
            // would have nothing to write into, so it stays out of the interface.
            json_writer() noexcept = default;

            explicit json_writer(void* node) noexcept
                : node_(node)
            {
            }

            void* node_ = nullptr;
        };
    } // namespace detail
} // namespace configuration
