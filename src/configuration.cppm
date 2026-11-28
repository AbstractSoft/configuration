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

// Module interface unit. Nothing from nlohmann/json may appear here: the JSON
// implementation lives behind detail::json_view and detail::json_writer, and is
// compiled once, inside the library. See src/configuration_impl.cpp.

module;

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

export module configuration;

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

        // True when T::fields() exists and every element of the tuple it returns
        // is a field.
        template <typename T>
        consteval bool fields_are_well_formed()
        {
            if constexpr (!requires { T::fields(); })
            {
                return false;
            }
            else
            {
                return []<std::size_t... Is>(std::index_sequence<Is...>)
                {
                    using fields_tuple = decltype(T::fields());
                    return (is_field<std::tuple_element_t<Is, fields_tuple>>::value && ...);
                }(std::make_index_sequence<std::tuple_size_v<decltype(T::fields())>>{});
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

    namespace detail
    {
        template <typename T>
        concept scalar = std::same_as<std::remove_cvref_t<T>, bool>
            || std::integral<std::remove_cvref_t<T>>
            || std::floating_point<std::remove_cvref_t<T>>
            || std::same_as<std::remove_cvref_t<T>, std::string>;

        // Writable as a JSON string: std::string, std::string_view, const char*,
        // and the string literals set() sees when it is called with "text".
        template <typename T>
        concept text_like = requires (std::remove_reference_t<T>& value)
        {
            std::string_view{value};
        };

        template <typename T>
        concept vector_like = is_vector<std::remove_cvref_t<T>>::value;

        // The types get<T>() and set() accept: bool, integers, floating point
        // numbers, std::string and anything writable as a string, std::vector of
        // any of these, and any type that satisfies has_fields.
        template <typename T>
        concept bindable = scalar<T> || text_like<T> || vector_like<T> || has_fields<T>;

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

        // A JSON document nested deeper than this is rejected rather than
        // bound. bind() recurses once per hop, and an object inside an array is
        // two hops, so 128 allows roughly 64 levels of alternating shape.
        // Without a limit, 12 000 levels overflowed the 8 MB default stack and
        // killed the process with SIGSEGV. Real configuration files nest a
        // handful of levels.
        inline constexpr std::size_t max_bind_depth = 128;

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

        // Writes value into target, the mirror image of bind().
        template <typename T>
        void store(json_writer target, const T& value);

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
        void bind_element(element_t& target, json_view node, const std::size_t index, const std::size_t depth)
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
        void store_member(json_writer target, const T& value, const member_t& member)
        {
            store(target.member(member.name), value.*(member.ptr));
        }

        template <typename T>
        void bind(T& target, json_view node, const std::size_t depth)
        {
            using value_t = std::remove_cvref_t<T>;

            if (depth > max_bind_depth)
            {
                throw error{"configuration: JSON nests deeper than the binding limit of "
                    + std::to_string(max_bind_depth) + " hops"};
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
                target = static_cast<value_t>(node.as_int64());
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
        void store(json_writer target, const T& value)
        {
            using value_t = std::remove_cvref_t<T>;

            if constexpr (std::same_as<value_t, bool>)
            {
                target.write(value);
            }
            else if constexpr (std::integral<value_t>)
            {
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

                for (const auto& element: value)
                {
                    // A proxy reference (std::vector<bool>) is not bindable, so
                    // it is materialised into its value_type first. Everything
                    // else is passed on by reference, without a copy.
                    if constexpr (bindable<std::remove_cvref_t<decltype(element)>>)
                    {
                        store(target.element(), element);
                    }
                    else
                    {
                        store(target.element(), typename value_t::value_type{element});
                    }
                }
            }
            else if constexpr (has_fields<value_t>)
            {
                std::apply([&target, &value](const auto&... member)
                {
                    (store_member(target, value, member), ...);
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
    } // namespace detail

    // A JSON document plus the file it came from. The document is held by value:
    // copying a configuration copies the parsed JSON and nothing else.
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

        configuration(const configuration& other);
        configuration(configuration&& source) noexcept;
        configuration& operator=(const configuration& other);
        configuration& operator=(configuration&& source) noexcept;

        // Value at key, or default_value when the key is absent. Throws error
        // when the key exists but cannot be converted to T.
        template <detail::bindable T>
        [[nodiscard]] T get(std::string_view key, T default_value = {}) const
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
        // absent. Throws error when the key exists but cannot be converted to T.
        template <detail::bindable T>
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
        // key is never present.
        [[nodiscard]] bool has(std::string_view key) const;

        // Writes value at key, creating the intermediate objects the path needs.
        // Throws error when a path segment exists and is not an object.
        template <detail::bindable T>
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
