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

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

import configuration;

namespace fs = std::filesystem;

using configuration::field;

namespace
{

    // Bound structs — fields() is the whole obligation
    struct Cache
    {
        bool enabled = true;
        std::string path = "./cache.db";
        int64_t default_ttl_seconds = 300;

        [[maybe_unused]] static constexpr auto fields()
        {
            return std::tuple{
                field{"enabled", &Cache::enabled},
                field{"path", &Cache::path},
                field{"default_ttl_seconds", &Cache::default_ttl_seconds}
            };
        }
    };

    struct Server
    {
        std::string host = "127.0.0.1";
        int port = 8080;

        [[maybe_unused]] static constexpr auto fields()
        {
            return std::tuple{
                field{"host", &Server::host},
                field{"port", &Server::port}
            };
        }
    };

    struct Account
    {
        std::string name;
        std::string imap_server;
        int port = 0;
        std::string username;
        std::string password;
        std::string save_folder;

        [[maybe_unused]] static constexpr auto fields()
        {
            return std::tuple{
                field{"name", &Account::name},
                field{"imap_server", &Account::imap_server},
                field{"port", &Account::port},
                field{"username", &Account::username},
                field{"password", &Account::password},
                field{"save_folder", &Account::save_folder}
            };
        }
    };

    struct Application
    {
        Server server;
        Cache cache;

        [[maybe_unused]] static constexpr auto fields()
        {
            return std::tuple{
                field{"server", &Application::server},
                field{"cache", &Application::cache}
            };
        }
    };

    // A self-referential bound type, to drive bind() to an arbitrary depth.
    struct tree_node
    {
        int value = 0;
        std::vector<tree_node> children;

        [[maybe_unused]] static constexpr auto fields()
        {
            return std::tuple{
                field{"value", &tree_node::value},
                field{"children", &tree_node::children}
            };
        }
    };

    // fields() that exists but does not return a tuple is not a binding: it has to
    // read as "not bindable", not fail inside std::tuple_size.
    struct malformed_fields
    {
        [[maybe_unused]] static int fields()
        {
            return 42;
        }
    };

    // The read and write surfaces differ on purpose: a string_view can be stored
    // but not read, because the document owns no string for a view to point at.
    // Character types are rejected on both sides: 'c' is not the number 99.
    static_assert(configuration::detail::readable<std::string>);
    static_assert(!configuration::detail::readable<std::string_view>);
    static_assert(!configuration::detail::readable<const char*>);
    static_assert(!configuration::detail::readable<char>);
    static_assert(configuration::detail::readable<std::vector<bool>>);
    static_assert(!configuration::detail::readable<std::vector<std::string_view>>);
    static_assert(configuration::detail::storable<std::string_view>);
    static_assert(configuration::detail::storable<const char*>);
    static_assert(configuration::detail::storable<std::vector<std::string_view>>);
    static_assert(!configuration::detail::storable<char>);
    static_assert(!configuration::detail::storable<std::vector<char>>);
    static_assert(!configuration::has_fields<malformed_fields>);

    // {"root": {"value":1,"children":[{"value":1,"children":[ ...] }]}} nested the
    // given number of levels deep.
    [[nodiscard]] std::string deep_document(const int depth)
    {
        std::string text = R"({"root": )";
        for (int index = 0; index < depth; ++index)
        {
            text += R"({"value":1,"children":[)";
        }
        text += R"({"value":2})";
        for (int index = 0; index < depth; ++index)
        {
            text += "]}";
        }
        text += '}';
        return text;
    }

    // Fixture
    class configuration_test : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            static std::atomic<int> counter{0};
            const auto unique = std::to_string(counter.fetch_add(1));
            test_dir = fs::temp_directory_path() / ("config_test_" + unique);
            fs::create_directories(test_dir);
            config_path = test_dir / "configuration.json";
        }

        void TearDown() override
        {
            if (fs::exists(test_dir))
            {
                fs::remove_all(test_dir);
            }
        }

        void write_json(nlohmann::json const& json_document) const
        {
            std::ofstream file{config_path};
            file << json_document.dump(4);
        }

        [[nodiscard]] static nlohmann::json read_saved(const fs::path& path)
        {
            std::ifstream file{path};
            return nlohmann::json::parse(file);
        }

        fs::path test_dir;
        fs::path config_path;
    };

} // namespace

// Reading primitives
TEST_F(configuration_test, GetPrimitiveTypes)
{
    write_json({
        {"enabled", false}, {"port", 8080}, {"timeout", 3.14},
        {"path", "/tmp/test.db"}, {"count", 42}
    });

    configuration::configuration config{config_path.string()};

    EXPECT_FALSE(config.get<bool>("enabled"));
    EXPECT_EQ(config.get<int>("port"), 8080);
    EXPECT_DOUBLE_EQ(config.get<double>("timeout"), 3.14);
    EXPECT_EQ(config.get<std::string>("path"), "/tmp/test.db");
    EXPECT_EQ(config.get<int>("count"), 42);
}

TEST_F(configuration_test, GetWidensAndNarrowsNumberTypes)
{
    write_json({{"count", 42}, {"ratio", 2.75}});

    configuration::configuration config{config_path.string()};

    EXPECT_EQ(config.get<std::int64_t>("count"), 42);
    EXPECT_EQ(config.get<unsigned>("count"), 42u);
    EXPECT_EQ(config.get<float>("ratio"), 2.75f);
    // A real number truncates towards zero, as nlohmann did before.
    EXPECT_EQ(config.get<int>("ratio"), 2);
}

TEST_F(configuration_test, GetWithDefault)
{
    write_json({{"enabled", true}});

    const configuration::configuration config{config_path.string()};

    EXPECT_TRUE(config.get<bool>("enabled", false));
    EXPECT_TRUE(config.get<bool>("missing", true));
    EXPECT_EQ(config.get<int>("port", 9090), 9090);
    EXPECT_EQ(config.get<std::string>("path", "./default.db"), "./default.db");
}

TEST_F(configuration_test, GetNestedKeys)
{
    nlohmann::json json_document;
    json_document["cache"]["enabled"] = false;
    json_document["cache"]["ttl"] = 300;
    json_document["server"]["port"] = 9090;
    write_json(json_document);

    configuration::configuration config{config_path.string()};

    EXPECT_FALSE(config.get<bool>("cache.enabled", true));
    EXPECT_EQ(config.get<int>("cache.ttl", 60), 300);
    EXPECT_EQ(config.get<int>("server.port", 8080), 9090);
}

TEST_F(configuration_test, GetDeepNestedKeys)
{
    nlohmann::json json_document;
    json_document["a"]["b"]["c"]["d"] = 42;
    json_document["a"]["b"]["c"]["e"] = "deep";
    write_json(json_document);

    const configuration::configuration config{config_path.string()};

    EXPECT_EQ(config.get<int>("a.b.c.d", 0), 42);
    EXPECT_EQ(config.get<std::string>("a.b.c.e", "default"), "deep");
    EXPECT_EQ(config.get<int>("a.b.c.missing", -1), -1);
}

TEST_F(configuration_test, HasMethod)
{
    nlohmann::json json_document;
    json_document["enabled"] = true;
    json_document["cache"]["enabled"] = false;
    write_json(json_document);

    configuration::configuration config{config_path.string()};

    EXPECT_TRUE(config.has("enabled"));
    EXPECT_TRUE(config.has("cache")); // intermediate node
    EXPECT_TRUE(config.has("cache.enabled")); // nested leaf
    EXPECT_FALSE(config.has("missing"));
    EXPECT_FALSE(config.has("cache.missing"));
    EXPECT_FALSE(config.has("")); // empty key guard
}

TEST_F(configuration_test, WrongTypeThrows)
{
    write_json({{"port", "not_a_number"}});

    configuration::configuration config{config_path.string()};

    EXPECT_THROW((void)config.get<int>("port"), std::runtime_error);
}

TEST_F(configuration_test, ReadingAStringAsNumberNamesTheKey)
{
    nlohmann::json json_document;
    json_document["port"] = "not_a_number";
    json_document["server"]["port"] = "not_a_number";
    write_json(json_document);

    configuration::configuration config{config_path.string()};

    try
    {
        (void)config.get<int>("port");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        const std::string message{failure.what()};
        EXPECT_THAT(message, ::testing::HasSubstr("key 'port'"));
        EXPECT_THAT(message, ::testing::HasSubstr("expected a number"));
        EXPECT_THAT(message, ::testing::HasSubstr("a string"));
    }

    // The dotted path is reported whole, so the failing key is copy-pasteable.
    try
    {
        (void)config.get<int>("server.port");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        EXPECT_THAT(std::string{failure.what()}, ::testing::HasSubstr("key 'server.port'"));
    }
}

// Typed objects
TEST_F(configuration_test, GetTypedObject)
{
    nlohmann::json json_document;
    json_document["cache"] = {{"enabled", false}, {"path", "/tmp/cache.db"}, {"default_ttl_seconds", 600}};
    write_json(json_document);

    configuration::configuration config{config_path.string()};
    const auto cache = config.get<Cache>("cache");

    EXPECT_FALSE(cache.enabled);
    EXPECT_EQ(cache.path, "/tmp/cache.db");
    EXPECT_EQ(cache.default_ttl_seconds, 600);
}

// Absent fields keep their C++ default values instead of throwing.
TEST_F(configuration_test, GetTypedObjectPartialJson)
{
    nlohmann::json json_document;
    json_document["cache"] = {{"enabled", false}}; // path and default_ttl_seconds absent
    write_json(json_document);

    configuration::configuration config{config_path.string()};
    const auto cache = config.get<Cache>("cache");

    EXPECT_FALSE(cache.enabled);
    EXPECT_EQ(cache.path, "./cache.db"); // C++ default preserved
    EXPECT_EQ(cache.default_ttl_seconds, 300); // C++ default preserved
}

TEST_F(configuration_test, GetTypedObjectWithDefault)
{
    write_json(nlohmann::json::object());

    configuration::configuration config{config_path.string()};
    const auto cache = config.get<Cache>("missing", Cache{});

    EXPECT_TRUE(cache.enabled);
    EXPECT_EQ(cache.path, "./cache.db");
    EXPECT_EQ(cache.default_ttl_seconds, 300);
}

TEST_F(configuration_test, GetNestedReflectableTypes)
{
    nlohmann::json json_document;
    json_document["app"]["server"]["host"] = "0.0.0.0";
    json_document["app"]["server"]["port"] = 3000;
    json_document["app"]["cache"]["enabled"] = false;
    json_document["app"]["cache"]["path"] = "/var/cache/app";
    write_json(json_document);

    configuration::configuration config{config_path.string()};
    const auto app = config.get<Application>("app");

    EXPECT_EQ(app.server.host, "0.0.0.0");
    EXPECT_EQ(app.server.port, 3000);
    EXPECT_FALSE(app.cache.enabled);
    EXPECT_EQ(app.cache.path, "/var/cache/app");
    EXPECT_EQ(app.cache.default_ttl_seconds, 300); // C++ default preserved
}

TEST_F(configuration_test, GetTypedArray)
{
    nlohmann::json json_document;
    json_document["accounts"] = {
        {
            {"name", "gmail.com"}, {"imap_server", "imap.gmail.com"}, {"port", 993},
            {"username", "professional@gmail.com"}, {"password", "pw1"}, {"save_folder", "work"}
        },
        {
            {"name", "gmail.com"}, {"imap_server", "imap.gmail.com"}, {"port", 993},
            {"username", "personal@gmail.com"}, {"password", "pw2"}, {"save_folder", "home"}
        }
    };
    write_json(json_document);

    const configuration::configuration config{config_path.string()};
    const auto accounts = config.get<std::vector<Account>>("accounts");

    ASSERT_EQ(accounts.size(), 2u);
    EXPECT_EQ(accounts[0].username, "professional@gmail.com");
    EXPECT_EQ(accounts[0].save_folder, "work");
    EXPECT_EQ(accounts[0].port, 993);
    EXPECT_EQ(accounts[1].username, "personal@gmail.com");
    EXPECT_EQ(accounts[1].save_folder, "home");
}

TEST_F(configuration_test, GetIntArray)
{
    nlohmann::json json_document;
    json_document["ports"] = {8080, 3000, 9090};
    write_json(json_document);

    configuration::configuration config{config_path.string()};
    const auto ports = config.get<std::vector<int>>("ports");

    EXPECT_EQ(ports, (std::vector<int>{8080, 3000, 9090}));
}

// std::vector<bool> hands out a proxy, not a bool&, so both directions need
// their own coverage.
TEST_F(configuration_test, BoolVectorRoundTrips)
{
    configuration::configuration config;
    config.set("flags", std::vector<bool>{true, false, true});

    const auto flags = config.get<std::vector<bool>>("flags");

    ASSERT_EQ(flags.size(), 3u);
    EXPECT_TRUE(flags[0]);
    EXPECT_FALSE(flags[1]);
    EXPECT_TRUE(flags[2]);
}

TEST_F(configuration_test, ReadingAScalarAsArrayThrows)
{
    write_json({{"port", 8080}, {"name", "someone"}});

    configuration::configuration config{config_path.string()};

    // 1.x threw here; silently handing back an empty vector hides a malformed
    // file, which is exactly what this library is meant to report.
    try
    {
        (void)config.get<std::vector<int>>("port");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        const std::string message{failure.what()};
        EXPECT_THAT(message, ::testing::HasSubstr("expected an array"));
        EXPECT_THAT(message, ::testing::HasSubstr("found a number"));
    }

    EXPECT_THROW((void)config.get<std::vector<std::string>>("name"), std::runtime_error);
}

TEST_F(configuration_test, DeeplyNestedDocumentIsRejectedNotFatal)
{
    // Before bind() carried a depth counter, a document nested this deep
    // overflowed the 8 MB stack and killed the process with SIGSEGV. The
    // limit is 128, so this must come back as an error, never a crash.
    write_json(nlohmann::json::parse(deep_document(400)));

    configuration::configuration config{config_path.string()};

    try
    {
        (void)config.get<tree_node>("root");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        EXPECT_THAT(std::string{failure.what()}, ::testing::HasSubstr("deeper than the binding limit"));
    }
}

TEST_F(configuration_test, NestingWithinTheLimitStillBinds)
{
    write_json(nlohmann::json::parse(deep_document(50)));

    configuration::configuration config{config_path.string()};
    const auto root = config.get<tree_node>("root");

    EXPECT_EQ(root.value, 1);
    ASSERT_EQ(root.children.size(), 1u);
    EXPECT_EQ(root.children[0].value, 1);
}

TEST_F(configuration_test, ReadingAScalarAsTypedObjectThrows)
{
    write_json({{"server", 5}});

    configuration::configuration config{config_path.string()};

    try
    {
        (void)config.get<Server>("server");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        const std::string message{failure.what()};
        EXPECT_THAT(message, ::testing::HasSubstr("expected an object"));
        EXPECT_THAT(message, ::testing::HasSubstr("found a number"));
    }
}

TEST_F(configuration_test, ReadingWronglyShapedArrayElementsThrows)
{
    nlohmann::json json_document;
    json_document["servers"] = {1, 2};
    write_json(json_document);

    configuration::configuration config{config_path.string()};

    try
    {
        (void)config.get<std::vector<Server>>("servers");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        const std::string message{failure.what()};
        EXPECT_THAT(message, ::testing::HasSubstr("element 0"));
        EXPECT_THAT(message, ::testing::HasSubstr("expected an object"));
    }
}

TEST_F(configuration_test, NestedFieldErrorNamesThePath)
{
    nlohmann::json json_document;
    json_document["app"]["server"]["port"] = "not_a_number";
    write_json(json_document);

    configuration::configuration config{config_path.string()};

    try
    {
        (void)config.get<Application>("app");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        const std::string message{failure.what()};
        EXPECT_THAT(message, ::testing::HasSubstr("field 'server'"));
        EXPECT_THAT(message, ::testing::HasSubstr("field 'port'"));
    }
}

TEST_F(configuration_test, ArrayElementErrorNamesTheIndex)
{
    nlohmann::json json_document;
    json_document["ports"] = {8080, "not_a_number"};
    write_json(json_document);

    configuration::configuration config{config_path.string()};

    try
    {
        (void)config.get<std::vector<int>>("ports");
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        EXPECT_THAT(std::string{failure.what()}, ::testing::HasSubstr("element 1"));
    }
}

TEST_F(configuration_test, TryGetReturnsNulloptForMissingKey)
{
    write_json({{"port", 8080}, {"path", "/tmp/test"}});

    configuration::configuration config{config_path.string()};

    EXPECT_FALSE(config.try_get<int>("missing"));

    const auto port = config.try_get<int>("port");
    ASSERT_TRUE(port.has_value());
    EXPECT_EQ(*port, 8080);

    EXPECT_FALSE(config.try_get<std::string>("nonexistent"));

    const auto path = config.try_get<std::string>("path");
    ASSERT_TRUE(path.has_value());
    EXPECT_EQ(*path, "/tmp/test");
}

TEST_F(configuration_test, TryGetOnTypedObject)
{
    nlohmann::json json_document;
    json_document["cache"] = {{"enabled", false}};
    write_json(json_document);

    configuration::configuration config{config_path.string()};

    const auto present = config.try_get<Cache>("cache");
    ASSERT_TRUE(present.has_value());
    EXPECT_FALSE(present->enabled);
    EXPECT_FALSE(config.try_get<Cache>("missing").has_value());
}

TEST_F(configuration_test, TryGetThrowsOnConversionError)
{
    write_json({{"port", "not_a_number"}});

    configuration::configuration config{config_path.string()};
    EXPECT_THROW((void)config.try_get<int>("port"), std::runtime_error);
}

// File handling
// A file whose entire content is a number that overflows a double. nlohmann
// reports this as
// json.exception.out_of_range.406, which derives from std::exception and NOT
// from std::runtime_error, so catching only parse_error let it escape the
// library and terminate the process. 1.x had the same hole.
TEST_F(configuration_test, NumberOverflowOnLoadThrowsConfigurationError)
{
    std::ofstream{config_path} << "111111111111111111111111111111111111111111E11111111";

    try
    {
        configuration::configuration config{config_path.string()};
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        EXPECT_THAT(std::string{failure.what()}, ::testing::HasSubstr("Failed to parse"));
    }
    catch (const std::exception& failure)
    {
        FAIL() << "a non-configuration exception escaped: " << failure.what();
    }
}

TEST_F(configuration_test, OverflowInsideAnObjectAlsoThrowsConfigurationError)
{
    std::ofstream{config_path} << R"({"n": 1E11111111})";

    EXPECT_THROW(configuration::configuration{config_path.string()}, std::runtime_error);
}

// dump() rejects bytes that are not valid UTF-8, and opening the file for
// writing truncates it: serialising first is what keeps the old file alive.
TEST_F(configuration_test, InvalidUtf8OnSaveThrowsAndKeepsTheOldFile)
{
    constexpr std::string_view original{R"({"keepme": 1})"};
    std::ofstream{config_path} << original;

    int attempts = 0;
    try
    {
        configuration::configuration config{config_path.string()};
        config.set("blob", std::string{"\xff\xfe", 2});
        config.save();
        FAIL() << "expected configuration::error";
    }
    catch (const configuration::error& failure)
    {
        ++attempts;
        EXPECT_THAT(std::string{failure.what()}, ::testing::HasSubstr("Failed to serialise"));
    }

    ASSERT_EQ(attempts, 1);

    std::ifstream in{config_path};
    const std::string after{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    EXPECT_EQ(after, original);
}

TEST_F(configuration_test, MalformedJsonThrows)
{
    std::ofstream{config_path} << "{ invalid json }";
    EXPECT_THROW(configuration::configuration{config_path.string()}, std::runtime_error);
}

TEST_F(configuration_test, MissingFileThrows)
{
    EXPECT_THROW(
        configuration::configuration{(test_dir / "nonexistent.json").string()},
        std::runtime_error);
}

// Value semantics: the document moved behind a handle, so copy and move need
// their own coverage.

TEST_F(configuration_test, DefaultConstructorCreatesEmptyJson)
{
    const configuration::configuration config;

    EXPECT_EQ(config.get<int>("missing", 42), 42);
    EXPECT_FALSE(config.has("anything"));
}

TEST_F(configuration_test, CopyIsIndependentOfTheOriginal)
{
    write_json({{"port", 8080}});

    const configuration::configuration original{config_path.string()};
    auto copy = original;

    copy.set("port", 9090);

    EXPECT_EQ(original.get<int>("port"), 8080);
    EXPECT_EQ(copy.get<int>("port"), 9090);
}

TEST_F(configuration_test, CopyAssignmentIsIndependent)
{
    write_json({{"port", 8080}});

    const configuration::configuration source{config_path.string()};

    configuration::configuration target = source;
    target.set("port", 9090);

    EXPECT_EQ(source.get<int>("port"), 8080);
    EXPECT_EQ(target.get<int>("port"), 9090);
}

TEST_F(configuration_test, MovePreservesTheDocument)
{
    write_json({{"port", 8080}, {"host", "0.0.0.0"}});

    configuration::configuration source{config_path.string()};
    const configuration::configuration moved{std::move(source)};

    EXPECT_EQ(moved.get<int>("port"), 8080);
    EXPECT_EQ(moved.get<std::string>("host"), "0.0.0.0");
}

TEST_F(configuration_test, MoveAssignmentPreservesTheDocument)
{
    write_json({{"port", 8080}});

    configuration::configuration source{config_path.string()};
    const configuration::configuration target = std::move(source);

    EXPECT_EQ(target.get<int>("port"), 8080);
}

// The header-only version left a moved-from object holding an empty document.
// Behind a handle that becomes a null pointer, so the safe behaviour is spelled
// out here instead.
TEST_F(configuration_test, MovedFromObjectReportsAbsentKeys)
{
    write_json({{"port", 8080}});

    configuration::configuration moved_from{config_path.string()};
    configuration::configuration destination{std::move(moved_from)};

    // The destination owns the document...
    EXPECT_EQ(destination.get<int>("port"), 8080);

    // ...and the husk reports every key as absent instead of dereferencing a
    // null handle, while anything that would write says so clearly. Reading a
    // moved-from object is the point of this test, not an oversight.
    EXPECT_FALSE(moved_from.has("port"));  // NOLINT(bugprone-use-after-move)
    EXPECT_EQ(moved_from.get<int>("port", -1), -1);
    EXPECT_THROW(moved_from.set("port", 1), std::runtime_error);
    EXPECT_THROW(moved_from.save(), std::runtime_error);
    EXPECT_THROW(moved_from.save_as(config_path.string()), std::runtime_error);
}

// Writing
TEST_F(configuration_test, DefaultConfigPathIsPublished)
{
    EXPECT_EQ(configuration::default_config_path, "./config.json");
}

TEST_F(configuration_test, DefaultConstructorSavesToDefaultPath)
{
    // save() on a default-constructed object uses default_config_path, which is
    // relative; run the save inside the fixture's temp directory and restore.
    const auto previous = fs::current_path();
    fs::current_path(test_dir);

    configuration::configuration config;
    config.set("value", 42);
    config.save();

    fs::current_path(previous);

    const auto saved = read_saved(test_dir / "config.json");
    EXPECT_EQ(saved["value"], 42);
}

TEST_F(configuration_test, LoadedPathTakesPrecedenceOverDefaultPath)
{
    write_json({{"port", 8080}});
    configuration::configuration config{config_path.string()};
    config.set("port", 9090);
    config.save();

    const auto saved = read_saved(config_path);
    EXPECT_EQ(saved["port"], 9090);
}

TEST_F(configuration_test, SetPrimitiveValue)
{
    configuration::configuration config;
    config.set("port", 8080);
    config.set("enabled", true);
    config.set("name", std::string{"test"});
    config.set("ratio", 2.5);

    EXPECT_EQ(config.get<int>("port"), 8080);
    EXPECT_TRUE(config.get<bool>("enabled"));
    EXPECT_EQ(config.get<std::string>("name"), "test");
    EXPECT_DOUBLE_EQ(config.get<double>("ratio"), 2.5);
}

TEST_F(configuration_test, SetNestedValue)
{
    configuration::configuration config;
    config.set("server.host", "0.0.0.0");
    config.set("server.port", 3000);
    config.set("cache.enabled", false);

    EXPECT_EQ(config.get<std::string>("server.host"), "0.0.0.0");
    EXPECT_EQ(config.get<int>("server.port"), 3000);
    EXPECT_FALSE(config.get<bool>("cache.enabled"));
}

TEST_F(configuration_test, SetOverwritesExistingValue)
{
    write_json({{"port", 8080}});
    configuration::configuration config{config_path.string()};

    config.set("port", 9090);
    EXPECT_EQ(config.get<int>("port"), 9090);
}

TEST_F(configuration_test, SetThrowsOnNonObjectPath)
{
    write_json({{"port", 8080}});
    configuration::configuration config{config_path.string()};

    EXPECT_THROW(config.set("port.host", "localhost"), std::runtime_error);
}

TEST_F(configuration_test, SetThrowsOnEmptyKey)
{
    configuration::configuration config;
    EXPECT_THROW(config.set("", 1), std::runtime_error);
    EXPECT_FALSE(config.has(""));
}

TEST_F(configuration_test, SetTypedObjectRoundTrips)
{
    configuration::configuration config;
    config.set("server", Server{"0.0.0.0", 3000});

    EXPECT_EQ(config.get<std::string>("server.host"), "0.0.0.0");
    EXPECT_EQ(config.get<int>("server.port"), 3000);

    const auto server = config.get<Server>("server");
    EXPECT_EQ(server.host, "0.0.0.0");
    EXPECT_EQ(server.port, 3000);
}

TEST_F(configuration_test, SetTypedArrayRoundTrips)
{
    const std::vector<Account> accounts{
        Account{"work", "imap.work.com", 993, "me@work.com", "pw1", "work"},
        Account{"home", "imap.home.com", 993, "me@home.com", "pw2", "home"}
    };

    configuration::configuration config;
    config.set("accounts", accounts);

    const auto restored = config.get<std::vector<Account>>("accounts");

    ASSERT_EQ(restored.size(), 2u);
    EXPECT_EQ(restored[0].username, "me@work.com");
    EXPECT_EQ(restored[1].save_folder, "home");
}

// An empty container has no elements to trigger element creation, so without
// as_array() the placeholder object survives and the file holds {} instead of
// []. 1.x wrote [] and a reload then threw.
TEST_F(configuration_test, EmptyVectorIsStoredAsAnArray)
{
    configuration::configuration config;
    config.set("ports", std::vector<int>{});
    config.save_as(config_path.string());

    const auto saved = read_saved(config_path);
    ASSERT_TRUE(saved["ports"].is_array());
    EXPECT_EQ(saved["ports"].size(), 0u);

    EXPECT_EQ(config.get<std::vector<int>>("ports").size(), 0u);
}

TEST_F(configuration_test, EmptyVectorReplacesAnObjectNode)
{
    configuration::configuration config;
    config.set("server", Server{"0.0.0.0", 3000});
    config.set("server", std::vector<int>{});

    EXPECT_EQ(config.get<std::vector<int>>("server").size(), 0u);

    config.save_as(config_path.string());
    ASSERT_TRUE(read_saved(config_path)["server"].is_array());
}

TEST_F(configuration_test, SetReplacesNodeOfTheWrongKind)
{
    configuration::configuration config;
    config.set("server", Server{"0.0.0.0", 3000});
    config.set("server", 5);

    EXPECT_EQ(config.get<int>("server"), 5);
}

TEST_F(configuration_test, SaveWritesNestedDocumentToDisk)
{
    configuration::configuration config;
    config.set("server.host", "0.0.0.0");
    config.set("server.port", 3000);
    config.set("accounts", std::vector<Account>{
                   Account{"work", "imap.work.com", 993, "me@work.com", "pw1", "work"}
               });
    config.save_as(config_path.string());

    const auto saved = read_saved(config_path);
    EXPECT_EQ(saved["server"]["host"], "0.0.0.0");
    EXPECT_EQ(saved["server"]["port"], 3000);
    ASSERT_TRUE(saved["accounts"].is_array());
    EXPECT_EQ(saved["accounts"][0]["username"], "me@work.com");
}

TEST_F(configuration_test, SaveAsWritesToDifferentPath)
{
    configuration::configuration config;
    config.set("value", 42);

    const auto save_path = test_dir / "output.json";
    config.save_as(save_path.string());

    EXPECT_EQ(read_saved(save_path)["value"], 42);
}

TEST_F(configuration_test, SaveAsThrowsOnInvalidPath)
{
    configuration::configuration config;
    config.set("value", 42);

    EXPECT_THROW(config.save_as("/nonexistent/directory/config.json"), std::runtime_error);
}

TEST_F(configuration_test, ReloadSeesWhatSaveWrote)
{
    {
        configuration::configuration config;
        config.set("server.port", 3000);
        config.save_as(config_path.string());
    }

    const configuration::configuration reloaded{config_path.string()};
    EXPECT_EQ(reloaded.get<int>("server.port"), 3000);
    EXPECT_EQ(reloaded.get<Server>("server").port, 3000);
}

// A number that does not fit the target integer used to be truncated in
// silence: 3000000000 read as a short landed on 24064, and a float beyond the
// int64 range reached a cast whose behaviour is undefined.
TEST_F(configuration_test, NumberOutsideTheTargetIntegerRangeThrows)
{
    write_json({{"big", 3000000000LL}, {"huge", 1e300}, {"negative", -5}});

    const configuration::configuration config{config_path.string()};

    EXPECT_EQ(config.get<std::int64_t>("big"), 3000000000LL);
    EXPECT_THROW((void)config.get<std::int32_t>("big"), configuration::error);
    EXPECT_THROW((void)config.get<std::int16_t>("big"), configuration::error);
    EXPECT_THROW((void)config.get<std::uint8_t>("big"), configuration::error);
    EXPECT_THROW((void)config.get<std::uint64_t>("negative"), configuration::error);
    EXPECT_THROW((void)config.get<std::int64_t>("huge"), configuration::error);

    // The boundary itself still converts.
    EXPECT_EQ(config.get<std::uint64_t>("big"), 3000000000ULL);
}

// An unsigned value above std::int64_t's maximum used to be written as a
// negative number, because a JSON integer is signed 64-bit.
TEST_F(configuration_test, StoringAnUnsignedValueBeyondTheJsonIntegerRangeThrows)
{
    configuration::configuration config;

    config.set("fits", std::uint64_t{9223372036854775807ULL});
    EXPECT_EQ(config.get<std::int64_t>("fits"), 9223372036854775807LL);

    EXPECT_THROW(config.set("too_big", std::uint64_t{18446744073709551615ULL}),
                 configuration::error);
}

// bind() has been depth-capped since a 12 000-level file killed the process.
// store() recurses through the same self-referential shapes and was not, so a
// deep object built in memory overflowed the stack instead of throwing.
TEST_F(configuration_test, StoringADeeplyNestedObjectIsRejectedNotFatal)
{
    tree_node root;
    tree_node* cursor = &root;
    for (int level = 0; level < 200; ++level)
    {
        cursor->children.resize(1);
        cursor = &cursor->children[0];
    }

    configuration::configuration config;
    EXPECT_THROW(config.set("root", root), configuration::error);
}

// Copying a moved-from object used to dereference its null document handle.
TEST_F(configuration_test, CopyingAMovedFromObjectYieldsAnEmptyOne)
{
    configuration::configuration source;
    source.set("port", 8080);

    const configuration::configuration moved{std::move(source)};

    // Copying the moved-from source is the behaviour under test, so the use
    // after the move above is deliberate.
    configuration::configuration copied{source};  // NOLINT(bugprone-use-after-move)
    EXPECT_FALSE(copied.has("port"));
    EXPECT_EQ(copied.get<int>("port", -1), -1);

    configuration::configuration assigned;
    assigned = source;
    EXPECT_FALSE(assigned.has("port"));
    EXPECT_THROW(assigned.set("port", 1), configuration::error);
}

// A key is a dot-separated path. An empty segment used to be dropped on read
// ("a." read as "a") and created an empty member name on write.
TEST_F(configuration_test, KeysWithAnEmptySegmentAreRejected)
{
    configuration::configuration config;
    config.set("a.b", 1);

    EXPECT_THROW((void)config.has("a."), configuration::error);
    EXPECT_THROW((void)config.has(".a"), configuration::error);
    EXPECT_THROW((void)config.has("a..b"), configuration::error);
    EXPECT_THROW((void)config.get<int>("a."), configuration::error);
    EXPECT_THROW((void)config.try_get<int>("a..b"), configuration::error);
    EXPECT_THROW(config.set("a.", 2), configuration::error);
    EXPECT_THROW(config.set(".a", 2), configuration::error);
    EXPECT_THROW(config.set("a..b", 2), configuration::error);

    // The rejected writes left the document alone.
    EXPECT_EQ(config.get<int>("a.b"), 1);

    // The empty key stays absent on read and is rejected on write, which is the
    // contract has() has always documented.
    EXPECT_FALSE(config.has(""));
    EXPECT_EQ(config.get<int>("", 7), 7);
    EXPECT_THROW(config.set("", 1), configuration::error);
}
