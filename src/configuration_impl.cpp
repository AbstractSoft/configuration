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

// Module implementation unit. The global module fragment is the one place in
// this project that includes the JSON library, so every nlohmann entity is
// attached to the global module and stays inside this translation unit: an
// importer of the configuration module compiles without the JSON headers and
// instantiates no JSON templates.

module;

#include <nlohmann/json.hpp>

#include <fstream>
#include <memory>
#include <string>
#include <utility>

module configuration;

namespace configuration
{
    namespace
    {
        using json_t = nlohmann::json;

        [[nodiscard]] const json_t* readonly(const void* node) noexcept
        {
            return static_cast<const json_t*>(node);
        }

        [[nodiscard]] json_t* writable(void* node) noexcept
        {
            return static_cast<json_t*>(node);
        }

        // Names a node's actual type, for the conversion error messages.
        [[nodiscard]] std::string describe(const json_t* node)
        {
            if (node == nullptr)
            {
                return "no value";
            }
            if (node->is_null())
            {
                return "null";
            }
            if (node->is_boolean())
            {
                return "a boolean";
            }
            if (node->is_number())
            {
                return "a number";
            }
            if (node->is_string())
            {
                return "a string";
            }
            if (node->is_array())
            {
                return "an array";
            }
            return "an object";
        }

        // Names a kind a caller expected, so a message reads "expected an object,
        // found an array" rather than repeating one word for both sides.
        [[nodiscard]] std::string describe(const detail::kind expected)
        {
            switch (expected)
            {
            case detail::kind::invalid:
                return "no value";
            case detail::kind::null_value:
                return "null";
            case detail::kind::boolean:
                return "a boolean";
            case detail::kind::integer:
                return "an integer";
            case detail::kind::real:
                return "a real number";
            case detail::kind::string:
                return "a string";
            case detail::kind::array:
                return "an array";
            case detail::kind::object:
                return "an object";
            }
            return "a value";
        }
    } // namespace
} // namespace configuration

namespace configuration
{
    struct configuration::document
    {
        json_t root = json_t::object();
    };

    // detail::json_view
    namespace detail
    {
        kind json_view::type() const noexcept
        {
            const json_t* node = readonly(node_);
            if (node == nullptr)
            {
                return kind::invalid;
            }
            if (node->is_null())
            {
                return kind::null_value;
            }
            if (node->is_boolean())
            {
                return kind::boolean;
            }
            if (node->is_number_integer())
            {
                return kind::integer;
            }
            if (node->is_number_float())
            {
                return kind::real;
            }
            if (node->is_string())
            {
                return kind::string;
            }
            if (node->is_array())
            {
                return kind::array;
            }
            return kind::object;
        }

        std::size_t json_view::size() const noexcept
        {
            const json_t* node = readonly(node_);
            if (node == nullptr || !(node->is_array() || node->is_object()))
            {
                return 0;
            }
            return node->size();
        }

        json_view json_view::at(const std::string_view name) const
        {
            const json_t* node = readonly(node_);
            if (node == nullptr || !node->is_object())
            {
                return {};
            }

            // The default object comparator is std::less<>, so a string_view
            // key is looked up without building a temporary std::string.
            const auto member = node->find(name);
            if (member == node->end())
            {
                return {};
            }
            return json_view{&*member};
        }

        json_view json_view::at(const std::size_t index) const
        {
            const json_t* node = readonly(node_);
            if (node == nullptr || !node->is_array() || index >= node->size())
            {
                return {};
            }
            return json_view{&(*node)[index]};
        }

        bool json_view::as_bool() const
        {
            const json_t* node = readonly(node_);
            if (node == nullptr || !node->is_boolean())
            {
                throw error{"configuration: expected a boolean, found " + describe(node)};
            }
            return node->get<bool>();
        }

        std::int64_t json_view::as_int64() const
        {
            const json_t* node = readonly(node_);
            if (node != nullptr && node->is_number_integer())
            {
                return node->get<std::int64_t>();
            }
            if (node != nullptr && node->is_number_float())
            {
                const double value = node->get<double>();

                // Converting a floating point value that does not fit the target
                // integer type is undefined behaviour, and 1e300 is a perfectly
                // legal JSON number. 2^63 is exactly representable as a double
                // and is the first value that does not fit, so the upper bound is
                // exclusive. The negated form is deliberate: DeMorgan's
                // equivalent, value < min || value >= max, is false for NaN and
                // would let it through to the cast.
                // NOLINTNEXTLINE(readability-simplify-boolean-expr)
                if (!(value >= -9223372036854775808.0 && value < 9223372036854775808.0))
                {
                    throw error{"configuration: number does not fit a 64-bit integer"};
                }
                return static_cast<std::int64_t>(value);
            }
            throw error{"configuration: expected a number, found " + describe(node)};
        }

        double json_view::as_double() const
        {
            const json_t* node = readonly(node_);
            if (node != nullptr && node->is_number())
            {
                return node->get<double>();
            }
            throw error{"configuration: expected a number, found " + describe(node)};
        }

        std::string json_view::as_string() const
        {
            const json_t* node = readonly(node_);
            if (node == nullptr || !node->is_string())
            {
                throw error{"configuration: expected a string, found " + describe(node)};
            }
            return node->get<std::string>();
        }

        void json_view::require(const kind expected) const
        {
            if (type() == expected)
            {
                return;
            }

            throw error{
                "configuration: expected " + describe(expected)
                + ", found " + describe(readonly(node_))
            };
        }

        // detail::json_writer
        void json_writer::write(const bool value) const
        {
            *writable(node_) = value;
        }

        void json_writer::write(const std::int64_t value) const
        {
            *writable(node_) = value;
        }

        void json_writer::write(const double value) const
        {
            *writable(node_) = value;
        }

        void json_writer::write(const std::string_view value) const
        {
            // Assign a std::string, do not brace-construct a json_t: json{a}
            // prefers the initializer_list constructor when a is convertible to
            // json, which would store a one-element array instead of a string.
            *writable(node_) = std::string{value};
        }

        json_writer json_writer::member(const std::string_view name) const
        {
            json_t* node = writable(node_);
            if (!node->is_object())
            {
                *node = json_t::object();
            }

            if (!node->contains(name))
            {
                (*node)[name] = json_t::object();
            }
            return json_writer{&(*node)[name]};
        }

        json_writer json_writer::element() const
        {
            json_t* node = writable(node_);
            if (!node->is_array())
            {
                *node = json_t::array();
            }

            node->push_back(json_t::object());
            return json_writer{&node->back()};
        }

        void json_writer::as_array() const
        {
            json_t* node = writable(node_);
            if (!node->is_array())
            {
                *node = json_t::array();
            }
        }
    } // namespace detail

    // configuration
    namespace
    {
        // A key is a dot-separated path. An empty segment is a typo, not a key:
        // "a." used to read as "a" and write an empty member name.
        void require_well_formed_key(const std::string_view key)
        {
            if (key.front() == '.' || key.back() == '.' || key.contains(".."))
            {
                throw error{
                    "configuration: key '" + std::string{key}
                    + "' has an empty path segment"
                };
            }
        }

        void parse_into(json_t& root, const std::string_view path)
        {
            std::ifstream file{std::string{path}};
            if (!file.is_open())
            {
                throw error{"Cannot open configuration file: " + std::string{path}};
            }

            try
            {
                root = json_t::parse(file);
            }
            // Catch the whole json::exception family, not just parse_error: a
            // number that overflows a double, such as 1E11111111, comes out as
            // json.exception.out_of_range.406, which derives from std::exception
            // and not from std::runtime_error. Letting it escape breaks the
            // promise that configuration::error is the only type thrown, and a
            // caller catching runtime_error terminates instead of recovering.
            catch (json_t::exception const& failure)
            {
                throw error{
                    "Failed to parse configuration file '" + std::string{path} + "': "
                    + failure.what()
                };
            }
        }
    } // namespace

    configuration::configuration()
        : document_{std::make_unique<document>()}
    {
    }

    configuration::configuration(const std::string_view config_path)
        : document_{std::make_unique<document>()},
          config_path_{config_path}
    {
        parse_into(document_->root, config_path_);
    }

    configuration::~configuration() = default;

    configuration::configuration(const configuration& other)
        : config_path_{other.config_path_}
    {
        // A moved-from source holds no document. Copying it must not dereference
        // that null handle, so the copy is empty in the same way.
        if (other.document_ != nullptr)
        {
            document_ = std::make_unique<document>(*other.document_);
        }
    }

    configuration::configuration(configuration&& source) noexcept = default;

    configuration& configuration::operator=(const configuration& other)
    {
        if (this != &other)
        {
            // Copy into a fresh handle first. If the allocation throws, this
            // object is left untouched instead of half-updated.
            std::unique_ptr<document> copy;
            if (other.document_ != nullptr)
            {
                copy = std::make_unique<document>(*other.document_);
            }
            document_ = std::move(copy);
            config_path_ = other.config_path_;
        }
        return *this;
    }

    configuration& configuration::operator=(configuration&& source) noexcept = default;

    detail::json_view configuration::find(const std::string_view key) const
    {
        // A moved-from object holds no document. Reading it reports every key as
        // absent rather than dereferencing a null handle.
        if (key.empty() || document_ == nullptr)
        {
            return {};
        }

        require_well_formed_key(key);

        const json_t* current = &document_->root;
        std::size_t pos = 0;

        while (pos < key.size())
        {
            const auto dot = key.find('.', pos);
            const auto part = (dot == std::string_view::npos)
                                  ? key.substr(pos)
                                  : key.substr(pos, dot - pos);

            if (!current->is_object())
            {
                return {};
            }

            const auto member = current->find(part);
            if (member == current->end())
            {
                return {};
            }

            current = &*member;
            pos = (dot == std::string_view::npos) ? key.size() : dot + 1;
        }

        return detail::json_view{current};
    }

    // Deliberately non-const. This hands back a handle that writes into the
    // document, so a const configuration must not be able to obtain one. The
    // suggestion is shallow constness: the member pointer is unchanged while
    // the node it points at is not.
    // NOLINTNEXTLINE(readability-make-member-function-const)
    detail::json_writer configuration::find_for_write(const std::string_view key)
    {
        if (document_ == nullptr)
        {
            throw error{"configuration: this object was moved from and holds no document"};
        }

        if (key.empty())
        {
            throw error{"configuration: cannot set a value under an empty key"};
        }

        require_well_formed_key(key);

        json_t* current = &document_->root;
        std::size_t pos = 0;

        while (pos < key.size())
        {
            const auto dot = key.find('.', pos);
            const auto part = (dot == std::string_view::npos)
                                  ? key.substr(pos)
                                  : key.substr(pos, dot - pos);

            if (!current->is_object())
            {
                throw error{
                    "configuration: cannot set key '" + std::string{key} +
                    "' — path segment '" + std::string{part} + "' is not an object"
                };
            }

            if (!current->contains(part))
            {
                // A placeholder node; store() replaces it with the real value.
                (*current)[part] = json_t::object();
            }

            json_t* next = &(*current)[part];
            if (dot == std::string_view::npos)
            {
                return detail::json_writer{next};
            }

            current = next;
            pos = dot + 1;
        }

        return detail::json_writer{current};
    }

    bool configuration::has(const std::string_view key) const
    {
        return find(key).is_valid();
    }

    void configuration::save() const
    {
        save_as(config_path_);
    }

    void configuration::save_as(const std::string_view path) const
    {
        if (document_ == nullptr)
        {
            throw error{"configuration: this object was moved from and holds no document"};
        }

        // Serialise before opening the file. Opening truncates it, and dump()
        // throws json.exception.type_error.316 when a string member holds bytes
        // that are not valid UTF-8: writing first would destroy the file that
        // was there and leave an empty one behind.
        std::string text;
        try
        {
            text = document_->root.dump(4);
        }
        catch (json_t::exception const& failure)
        {
            throw error{
                "Failed to serialise configuration to '" + std::string{path} + "': "
                + failure.what()
            };
        }

        std::ofstream file{std::string{path}};
        if (!file.is_open())
        {
            throw error{"Cannot open configuration file for writing: " + std::string{path}};
        }

        file << text;

        // Close explicitly and test the stream. A full disk or a lost mount
        // surfaces as a flush failure during close, which the destructor would
        // swallow: without this the caller is told the file was written when the
        // contents never landed.
        file.close();
        if (!file)
        {
            throw error{"Failed to write configuration file: " + std::string{path}};
        }
    }
} // namespace configuration
