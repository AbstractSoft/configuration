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

// Module partition :bind of the configuration module.
// The concepts and the recursive bind/store machinery that a consumer's
// instantiation needs, reached through detail.

module;

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

export module configuration:bind;

import :error;
import :field;
import :json;

export namespace configuration::detail
{
    template <typename T>
    concept scalar = std::same_as<std::remove_cvref_t<T>, bool>
        || std::integral<std::remove_cvref_t<T>>
        || std::floating_point<std::remove_cvref_t<T>>
        || std::same_as<std::remove_cvref_t<T>, std::string>;

    // Writable as a JSON string: std::string, std::string_view, const char*,
    // and the string literals set() sees when it is called with "text".
    template <typename T>
    concept text_like = requires(std::remove_reference_t<T>& value)
    {
        std::string_view{value};
    };

    // char and its wide relatives are integral, so without this they would be
    // stored as their numeric code point: set("k", 'c') wrote 97. A character
    // is not a number here; std::string is the text type.
    template <typename T>
    concept character = std::same_as<std::remove_cvref_t<T>, char>
        || std::same_as<std::remove_cvref_t<T>, wchar_t>
        || std::same_as<std::remove_cvref_t<T>, char8_t>
        || std::same_as<std::remove_cvref_t<T>, char16_t>
        || std::same_as<std::remove_cvref_t<T>, char32_t>;

    template <typename T>
    concept vector_like = is_vector<std::remove_cvref_t<T>>::value;

    // What get<T>() and try_get<T>() can produce: bool, integers, floating
    // point numbers, std::string, a vector of those, or a type with fields().
    // Text that is only writable, such as std::string_view, is deliberately
    // absent: there is no string inside the document for a view to point at.
    template <typename T>
    struct is_readable
        : std::bool_constant<!character<T> && (scalar<T> || has_fields<T>)>
    {
    };

    template <typename element_t, typename allocator_t>
    struct is_readable<std::vector<element_t, allocator_t>> : is_readable<element_t>
    {
    };

    template <typename T>
    concept readable = is_readable<std::remove_cvref_t<T>>::value;

    // What set() accepts: everything readable, plus the string-like types that
    // can be copied into the document, and a vector of those. A vector of
    // std::string_view stores fine, because each element is copied.
    template <typename T>
    struct is_storable
        : std::bool_constant<!character<T> && (scalar<T> || text_like<T> || has_fields<T>)>
    {
    };

    template <typename element_t, typename allocator_t>
    struct is_storable<std::vector<element_t, allocator_t>> : is_storable<element_t>
    {
    };

    template <typename T>
    concept storable = is_storable<std::remove_cvref_t<T>>::value;

    // A JSON document nested deeper than this is rejected rather than
    // bound. bind() and store() recurse once per hop, and an object inside an
    // array is two hops, so 128 allows roughly 64 levels of alternating shape.
    // Without a limit, 12 000 levels overflowed the 8 MB default stack and
    // killed the process with SIGSEGV. Real configuration files nest a
    // handful of levels.
    inline constexpr std::size_t max_bind_depth = 128;

    // True when value fits the integer type T. The unsigned branch compares
    // through std::uint64_t on purpose: casting T's maximum to std::int64_t is
    // wrong for std::uint64_t, whose maximum does not fit. Without this check a
    // 3000000000 read into a short landed on 24064 with no diagnostic.
    template <std::integral T>
    [[nodiscard]] constexpr bool fits_integer(const std::int64_t value) noexcept
    {
        if constexpr (std::is_signed_v<T>)
        {
            return value >= static_cast<std::int64_t>(std::numeric_limits<T>::min())
                && value <= static_cast<std::int64_t>(std::numeric_limits<T>::max());
        }
        else
        {
            return value >= 0
                && static_cast<std::uint64_t>(value)
                    <= static_cast<std::uint64_t>(std::numeric_limits<T>::max());
        }
    }

    // Reads node into target, throwing error on the first member that cannot
    // be converted. The message names the failing member, and nested types
    // chain their names, so "field 'server': field 'port': ..." pinpoints the
    // exact key.
    //
    // These recursing helpers are deliberately unconstrained: the user-facing
    // entry points carry the bindable constraint, and an unsupported member
    // type inside a fields() list is reported by the static_assert at the end
    // of bind() rather than as a wall of substitution failures.
    template <typename T>
    void bind(T& target, json_view node, std::size_t depth = 0);

    // Writes value into target, the mirror image of bind(). depth is threaded
    // through the recursion and capped for the same reason: a self-referential
    // type built in memory can nest further than the stack allows.
    template <typename T>
    void store(json_writer target, const T& value, std::size_t depth = 0);

    template <typename T, typename member_t>
    void bind_member(T& target, json_view node, const member_t& member, const std::size_t depth)
    {
        const auto value = node.at(member.name);
        if (!value.is_valid())
        {
            return; // an absent key keeps the C++ default
        }

        try
        {
            bind(target.*(member.ptr), value, depth + 1);
        }
        catch (const error& nested)
        {
            throw error{std::string{"field '"} + std::string{member.name} + "': " + nested.what()};
        }
    }

    template <typename element_t>
    void bind_element(element_t& target, const json_view node, const std::size_t index, const std::size_t depth)
    {
        try
        {
            bind(target, node.at(index), depth + 1);
        }
        catch (const error& nested)
        {
            throw error{"element " + std::to_string(index) + ": " + nested.what()};
        }
    }

    template <typename T, typename member_t>
    void store_member(json_writer target, const T& value, const member_t& member, const std::size_t depth)
    {
        store(target.member(member.name), value.*(member.ptr), depth + 1);
    }

    template <typename T>
    void bind(T& target, json_view node, const std::size_t depth)
    {
        using value_t = std::remove_cvref_t<T>;

        static_assert(!character<value_t>,
                      "configuration: character types are not numbers; use std::string");

        if (depth > max_bind_depth)
        {
            throw error{
                "configuration: JSON nests deeper than the binding limit of "
                + std::to_string(max_bind_depth) + " hops"
            };
        }

        if constexpr (std::same_as<value_t, bool>)
        {
            target = node.as_bool();
        }
        else if constexpr (std::same_as<value_t, std::string>)
        {
            target = node.as_string();
        }
        else if constexpr (std::integral<value_t>)
        {
            const auto value = node.as_int64();
            if (!fits_integer<value_t>(value))
            {
                throw error{
                    "configuration: " + std::to_string(value)
                    + " does not fit the target integer type"
                };
            }
            target = static_cast<value_t>(value);
        }
        else if constexpr (std::floating_point<value_t>)
        {
            target = static_cast<value_t>(node.as_double());
        }
        else if constexpr (vector_like<value_t>)
        {
            node.require(kind::array);

            // Bind through a value_type local rather than target.back():
            // std::vector<bool> hands out a proxy, not a bool&, and the
            // proxy satisfies none of the branches above.
            using element_type = typename value_t::value_type;

            const auto count = node.size();
            target.clear();
            target.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                element_type element{};
                bind_element(element, node, index, depth);
                target.push_back(std::move(element));
            }
        }
        else if constexpr (has_fields<value_t>)
        {
            node.require(kind::object);

            std::apply([&node, &target, &depth](const auto&... member)
            {
                (bind_member(target, node, member, depth), ...);
            }, value_t::fields());
        }
        else
        {
            static_assert(sizeof(value_t) == 0,
                          "configuration: get<T>() and set() support bool, integers, floating point "
                          "numbers, std::string, std::vector of those, and types with fields()");
        }
    }

    template <typename T>
    void store(json_writer target, const T& value, const std::size_t depth)
    {
        using value_t = std::remove_cvref_t<T>;

        static_assert(!character<value_t>,
                      "configuration: character types are not numbers; use std::string");

        if (depth > max_bind_depth)
        {
            throw error{
                "configuration: value nests deeper than the storage limit of "
                + std::to_string(max_bind_depth) + " hops"
            };
        }

        if constexpr (std::same_as<value_t, bool>)
        {
            target.write(value);
        }
        else if constexpr (std::integral<value_t>)
        {
            // A JSON integer is signed 64-bit, so an unsigned value above
            // std::int64_t's maximum would wrap to a negative number in the
            // file. It is reported instead of silently changing sign.
            if constexpr (std::is_unsigned_v<value_t>)
            {
                if (value > static_cast<value_t>(std::numeric_limits<std::int64_t>::max()))
                {
                    throw error{
                        "configuration: " + std::to_string(value)
                        + " does not fit a signed 64-bit JSON integer"
                    };
                }
            }
            target.write(static_cast<std::int64_t>(value));
        }
        else if constexpr (std::floating_point<value_t>)
        {
            target.write(static_cast<double>(value));
        }
        else if constexpr (text_like<value_t>)
        {
            target.write(std::string_view{value});
        }
        else if constexpr (vector_like<value_t>)
        {
            target.as_array();

            for (const auto& element : value)
            {
                // A proxy reference (std::vector<bool>) is not storable, so
                // it is materialised into its value_type first. Everything
                // else is passed on by reference, without a copy.
                if constexpr (storable<std::remove_cvref_t<decltype(element)>>)
                {
                    store(target.element(), element, depth + 1);
                }
                else
                {
                    store(target.element(), typename value_t::value_type{element}, depth + 1);
                }
            }
        }
        else if constexpr (has_fields<value_t>)
        {
            std::apply([&target, &value, &depth](const auto&... member)
            {
                (store_member(target, value, member, depth), ...);
            }, value_t::fields());
        }
        else
        {
            static_assert(sizeof(value_t) == 0,
                          "configuration: get<T>() and set() support bool, integers, floating point "
                          "numbers, std::string, std::vector of those, and types with fields()");
        }
    }

    // Adds the looked-up key to a conversion failure so a top-level read
    // reports "key 'port': ..." instead of a bare type complaint. Nested
    // members already name themselves via bind_member.
    template <typename T>
    void bind_named(T& target, json_view node, const std::string_view key)
    {
        try
        {
            bind(target, node);
        }
        catch (const error& nested)
        {
            throw error{"key '" + std::string{key} + "': " + nested.what()};
        }
    }
} // namespace configuration::detail
