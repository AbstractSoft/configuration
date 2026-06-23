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

#ifndef FIELD_REFLECTION_HPP
#define FIELD_REFLECTION_HPP

#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <type_traits>

// Describes one field: its JSON key and a pointer-to-member.
// name must point to a string with static storage duration (e.g., a string literal).
// Passing a temporary std::string will cause a dangling std::string_view.
template <typename T, typename member_t>
struct field
{
    std::string_view name;
    member_t T::* ptr;
};

// Deduction guide so field{"name", &Struct::member} just works.
template <typename T, typename member_t>
field(std::string_view, member_t T::*) -> field<T, member_t>;

namespace detail
{
    template <typename>
    struct is_field : std::false_type
    {
    };

    template <typename T, typename member_t>
    struct is_field<field<T, member_t>> : std::true_type
    {
    };

    // Checks that fields() returns a tuple whose every element is a field.
    template <typename T>
    constexpr bool has_valid_fields()
    {
        if constexpr (!requires { T::fields(); })
        {
            return false;
        }
        else
        {
            return []<std::size_t... Is>(std::index_sequence<Is...>)
            {
                using Tuple = decltype(T::fields());
                return (is_field<std::tuple_element_t<Is, Tuple>>::value && ...);
            }(std::make_index_sequence<std::tuple_size_v<decltype(T::fields())>>{});
        }
    }
} // namespace detail

template <typename T>
concept has_fields = detail::has_valid_fields<T>();

// CRTP base: injects ADL-visible from_json/to_json as friend functions,
// scoped to the derived type. Derived must define static constexpr fields().
template <typename Derived>
struct reflectable
{
    friend void from_json(nlohmann::json const& j, Derived& obj)
    {
        static_assert(has_fields<Derived>,
            "Derived must define static constexpr auto fields() returning a tuple of field descriptors");

        std::apply([&](auto const&... field)
        {
            ([&]
            {
                auto it = j.find(std::string{field.name});
                if (it != j.end())
                {
                    try
                    {
                        it->get_to(obj.*field.ptr);
                    }
                    catch (nlohmann::json::exception const& e)
                    {
                        throw std::runtime_error{
                            std::string{"field '"} +
                            std::string{field.name} + "': " + e.what()
                        };
                    }
                }
                // absent keys keep their C++ default value
            }(), ...);
        }, Derived::fields());
    }

    friend void to_json(nlohmann::json& j, Derived const& obj)
    {
        std::apply([&](auto const&... field)
        {
            ([&] { j[std::string(field.name)] = obj.*field.ptr; }(), ...);
        }, Derived::fields());
    }
};

#endif // FIELD_REFLECTION_HPP
