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

// Module partition :field of the configuration module.
// The field descriptor, the deduction guide and the has_fields concept.

module;

#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

export module configuration:field;

import :error;

export namespace configuration
{
    // Describes one member: its JSON key and a pointer-to-member.
    // name must refer to a string with static storage duration, such as a string
    // literal, because it is held as a std::string_view. A temporary
    // std::string would dangle.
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

        // True when std::tuple_size is complete for T. Spelled as a
        // default-constructed object on purpose: std::tuple_size_v is satisfied
        // even for a non-tuple, because only the declaration of the variable
        // template gets instantiated, and the hard error this test exists to
        // avoid would come back at the point of use.
        template <typename T>
        concept tuple_like = requires { std::tuple_size<T>{}; };

        // True when T::fields() exists and returns a tuple-like type. Both
        // halves live in one constraint so that a type without fields() fails
        // substitution here instead of instantiating decltype(T::fields()).
        template <typename T>
        concept fields_return_a_tuple = requires { T::fields(); }
            && tuple_like<std::remove_cvref_t<decltype(T::fields())>>;

        // True when T::fields() exists and every element of the tuple it returns
        // is a field. A fields() that exists but does not return a tuple reads
        // as "not bindable" rather than failing inside std::tuple_size, so a
        // typo in a struct surfaces as a missing binding, not a library error.
        template <typename T>
        consteval bool fields_are_well_formed()
        {
            if constexpr (!fields_return_a_tuple<T>)
            {
                return false;
            }
            else
            {
                using fields_tuple = std::remove_cvref_t<decltype(T::fields())>;
                return []<std::size_t... Is>(std::index_sequence<Is...>)
                {
                    return (is_field<std::tuple_element_t<Is, fields_tuple>>::value && ...);
                }(std::make_index_sequence<std::tuple_size_v<fields_tuple>>{});
            }
        }

        template <typename>
        struct is_vector : std::false_type
        {
        };

        template <typename element_t, typename allocator_t>
        struct is_vector<std::vector<element_t, allocator_t>> : std::true_type
        {
        };
    } // namespace detail

    // T carries a JSON binding if it exposes static constexpr auto fields()
    // returning a tuple of field descriptors.
    template <typename T>
    concept has_fields = detail::fields_are_well_formed<std::remove_cvref_t<T>>();
} // namespace configuration
