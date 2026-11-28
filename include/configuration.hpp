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

#ifndef CONFIGURATION_HPP
#define CONFIGURATION_HPP

#include <fstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace configuration
{
    inline constexpr auto default_config_path = "./config.json";

    class configuration
    {
    public:
        // Empty document. Writes to default_config_path unless save_as() says
        // otherwise; no file is read.
        configuration() = default;

        explicit configuration(const std::string_view config_path)
            : config_path_{config_path}
        {
            load();
        }

        // Returns the value at `key` (dot-separated for nesting), or `default_value.`
        // if the key is absent. Throws std::runtime_error if the key exists but
        // cannot be converted to T.
        //
        // For struct types: T must either inherit reflectable<T> or be supported
        // by nlohmann directly (e.g. via NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE).
        template <typename T>
        [[nodiscard]] T get(const std::string_view key, T default_value = {}) const
        {
            nlohmann::json const* node = find_key(key);
            if (!node)
            {
                return default_value;
            }
            return convert<T>(key, *node);
        }

        // Returns the value at `key` as std::optional<T>, or std::nullopt if absent.
        // Throws std::runtime_error if the key exists but cannot be converted to T.
        template <typename T>
        [[nodiscard]] auto try_get(const std::string_view key) const -> std::optional<T>
        {
            nlohmann::json const* node = find_key(key);
            if (!node)
            {
                return std::nullopt;
            }
            return convert<T>(key, *node);
        }

        // Returns true if the key exists (leaf or intermediate node).
        [[nodiscard]] bool has(const std::string_view key) const
        {
            return find_key(key) != nullptr;
        }

        // Sets the value at `key` (dot-separated for nesting), creating
        // intermediate objects as needed. Throws std::runtime_error if a
        // non-object node is encountered mid-path.
        template <typename T>
        void set(const std::string_view key, T const& value)
        {
            nlohmann::json* current = &json_;
            std::size_t pos = 0;

            while (pos < key.size())
            {
                const auto dot = key.find('.', pos);
                auto part = (dot == std::string_view::npos)
                                ? key.substr(pos)
                                : key.substr(pos, dot - pos);

                if (!current->is_object())
                {
                    throw std::runtime_error{
                        "Configuration: cannot set key '" + std::string(key) +
                        "' — path segment '" + std::string(part) +
                        "' is not an object"
                    };
                }

                if (dot == std::string_view::npos)
                {
                    current->operator[](std::string(part)) = value;
                    return;
                }

                if (!current->contains(std::string(part)))
                {
                    (*current)[std::string(part)] = nlohmann::json::object();
                }

                current = &(*current)[std::string(part)];
                pos = dot + 1;
            }
        }

        // Saves the current JSON state to the config file it was loaded from,
        // or to default_config_path when the object was default-constructed.
        void save() const
        {
            save_as(config_path_);
        }

        // Saves the current JSON state to a different path.
        void save_as(const std::string_view path) const
        {
            std::ofstream file{std::string(path)};
            if (!file.is_open())
            {
                throw std::runtime_error{"Cannot open configuration file for writing: " + std::string(path)};
            }
            file << json_.dump(4);
        }

    private:
        template <typename T>
        [[nodiscard]] static T convert(const std::string_view key, nlohmann::json const& node)
        {
            try
            {
                return node.get<T>();
            }
            catch (nlohmann::json::exception const& e)
            {
                throw std::runtime_error{
                    "Configuration: cannot convert key '" + std::string(key) +
                    "' to the requested type: " + e.what()
                };
            }
        }

        // Traverses dot-separated key segments. Returns nullptr if any segment
        // is missing, or if a non-object node is encountered mid-path.
        // An empty key returns nullptr.
        [[nodiscard]] nlohmann::json const* find_key(const std::string_view key) const
        {
            if (key.empty())
            {
                return nullptr;
            }

            nlohmann::json const* current = &json_;
            std::size_t pos = 0;

            while (pos < key.size())
            {
                const auto dot = key.find('.', pos);
                auto part = (dot == std::string_view::npos)
                                ? key.substr(pos)
                                : key.substr(pos, dot - pos);

                if (!current->is_object())
                {
                    return nullptr;
                }

                // nlohmann::find does not accept string_view directly;
                // The string construction here is intentional.
                auto it = current->find(std::string(part));
                if (it == current->end())
                {
                    return nullptr;
                }

                current = &*it;
                pos = (dot == std::string_view::npos) ? key.size() : dot + 1;
            }

            return current;
        }

        void load()
        {
            std::ifstream file{config_path_};
            if (!file.is_open())
            {
                throw std::runtime_error{"Cannot open configuration file: " + config_path_};
            }
            try
            {
                json_ = nlohmann::json::parse(file);
            }
            catch (nlohmann::json::parse_error const& e)
            {
                throw std::runtime_error{
                    "JSON parse error in '" + config_path_ + "': " + e.what()
                };
            }
        }

        std::string config_path_ = default_config_path;
        nlohmann::json json_ = nlohmann::json::object();
    };
} // namespace configuration

#endif // CONFIGURATION_HPP
