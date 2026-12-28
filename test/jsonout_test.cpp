#include "fast-json/json.h"
#include "fast-json/jsonout.h"
#include "mls-unit-test/unittest.h"
#include <sstream>
#include <string>

namespace {
// Writes with `write` and parses the result, so a missing comma throws.
template <typename F>
std::string written(F write, int indent_width = 2) {
    auto ss = std::stringstream{};
    {
        auto out = json::JsonOut{ss, indent_width};
        write(out);
    }
    return ss.str();
}
} // namespace

TEST_SUIT_BEGIN(json_JsonOutCommas)

TEST_CASE("CommaAfterNestedObject") {
    for (int width : {2, -1}) {
        auto text = written(
            [](json::JsonOut &out) {
                {
                    auto a = out["a"];
                    a["x"] = 1;
                }
                out["b"] = 2;
            },
            width);
        auto root = json::parse_json(text);
        EXPECT_EQ(root["a"]["x"].number<int>(), 1);
        EXPECT_EQ(root["b"].number<int>(), 2);
    }
}

TEST_CASE("CommaAfterNestedArrayAndObjectsInArrays") {
    for (int width : {2, -1}) {
        auto text = written(
            [](json::JsonOut &out) {
                out["list"].push_back(1);
                {
                    auto objects = out["objects"];
                    {
                        auto first = objects.push_back();
                        first["k"] = "v";
                    }
                    {
                        auto second = objects.push_back();
                        second["inner"]["deep"] = true;
                    }
                    objects.push_back(3);
                }
                {
                    auto nested = out["nested"];
                    nested.push_back().push_back(1);
                    nested.push_back().push_back(2);
                }
                out["last"] = nullptr;
            },
            width);
        auto root = json::parse_json(text);
        EXPECT_EQ(root["list"].begin()->number<int>(), 1);
        auto it = root["objects"].begin();
        EXPECT_EQ(it->at("k").str(), "v");
        ++it;
        EXPECT_EQ(it->at("inner").at("deep").boolean(), true);
        ++it;
        EXPECT_EQ(it->number<int>(), 3);
        int count = 0;
        for (const auto &item : root["nested"]) {
            EXPECT_EQ(item.begin()->number<int>(), ++count);
        }
        EXPECT_EQ(count, 2);
        EXPECT(root["last"].value().type == json::TokenType::NULL_VALUE);
    }
}

TEST_CASE("ExactPrettyOutput") {
    auto text = written([](json::JsonOut &out) {
        {
            auto a = out["a"];
            a["x"] = 1;
        }
        out["b"] = 2;
    });
    EXPECT_EQ(text, "{\n  \"a\": {\n    \"x\": 1\n  },\n  \"b\": 2\n}");
}

TEST_CASE("KeysAndControlCharactersAreEscaped") {
    auto text = written([](json::JsonOut &out) {
        out["a\"b"] = std::string{"\x01\x1f\n"};
    });
    EXPECT_NE(text.find("\\u0001\\u001f\\n"), std::string::npos);
    auto root = json::parse_json(text);
    EXPECT_EQ(root["a\\\"b"].str(), std::string{"\x01\x1f\n"});
}

TEST_SUIT_END
