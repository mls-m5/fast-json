#pragma once

#include "token.h"
#include <charconv>
#include <cstddef>
#include <iomanip>
#include <ios>
#include <iterator>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace json {

namespace json_internal {

/// The value of the four hex digits at `pos`. Throws std::runtime_error if
/// there are not four hex digits there.
inline unsigned hex4(std::string_view text, size_t pos) {
    if (pos + 4 > text.size()) {
        throw std::runtime_error("Incomplete \\u escape");
    }
    unsigned value = 0;
    for (size_t i = pos; i < pos + 4; ++i) {
        char c = text[i];
        value <<= 4;
        if (c >= '0' && c <= '9') {
            value |= static_cast<unsigned>(c - '0');
        }
        else if (c >= 'a' && c <= 'f') {
            value |= static_cast<unsigned>(c - 'a' + 10);
        }
        else if (c >= 'A' && c <= 'F') {
            value |= static_cast<unsigned>(c - 'A' + 10);
        }
        else {
            throw std::runtime_error("Invalid \\u escape");
        }
    }
    return value;
}

inline void append_utf8(std::string &out, unsigned code) {
    if (code < 0x80) {
        out.push_back(static_cast<char>(code));
    }
    else if (code < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
    else if (code < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
    else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

} // namespace json_internal

class JsonNode;

template <typename T>
concept HasFromJsonFunction = requires(T &obj, const JsonNode &json) {
    { obj.from_json(json) };
};

/// Object containing parsed json information. Note that you need to use
/// json::parse_json() to get one of those objects
class JsonNode {
public:
    class const_iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = const JsonNode;
        using difference_type = std::ptrdiff_t;
        using pointer = const JsonNode *;
        using reference = const JsonNode &;

        const_iterator()
            : _node(nullptr) {}
        explicit const_iterator(const JsonNode *node)
            : _node(node) {}

        reference operator*() const {
            return *_node;
        }

        pointer operator->() const {
            return _node;
        }

        const_iterator &operator++() {
            if (_node) {
                _node = _node->next();
            }
            return *this;
        }

        const_iterator operator++(int) {
            const_iterator tmp(*this);
            operator++();
            return tmp;
        }

        bool operator==(const const_iterator &other) const {
            return _node == other._node;
        }

        bool operator!=(const const_iterator &other) const {
            return !operator==(other);
        }

    private:
        const JsonNode *_node;
    };

    JsonNode(const JsonNode &) = delete;
    JsonNode(JsonNode &&) = default;
    JsonNode &operator=(const JsonNode &) = delete;
    JsonNode &operator=(JsonNode &&) = default;
    JsonNode() = default;
    JsonNode(const Token &value)
        : _value(value) {}

    /// Return the raw token that represents the value
    const Token &value() const {
        return _value;
    }

    /// Set the token
    const Token &value(Token value) {
        return _value = value;
    }

    /// The first child
    const JsonNode &front() const {
        if (!_children) {
            throw std::out_of_range{"no children in node"};
        }
        return *_children;
    }

    const_iterator begin() const {
        return const_iterator(children());
    }

    const_iterator end() const {
        return const_iterator(nullptr);
    }

    /// Returns the first of the children. The next child is obtained by calling
    /// next() on the item
    const JsonNode *children() const {
        return _children;
    }

    void children(const JsonNode *children) {
        _children = children;
    }

    const JsonNode *next() const {
        return _next;
    }

    void next(const JsonNode *node) {
        _next = node;
    }

    /// Get child by name
    const JsonNode &at(std::string_view name) const {
        if (_value.type == TokenType::KEY) {
            return _children->at(name);
        }
        validate_object();
        for (auto &child : *this) {
            child.validate_key();
            if (child.value().value == name) {
                // Note that a key actually holds it's value as a child
                return *child.children();
            }
        }
        throw std::out_of_range{"element " + std::string{name} + " not found"};
    }

    /// Alias for at. Note that the function is const, so no element can be
    /// added with this function
    const JsonNode &operator[](std::string_view name) const {
        return at(name);
    }

    /// Try to find a element by name, but return null if no child was found
    const JsonNode *find(std::string_view name) const {
        if (_value.type == TokenType::KEY) {
            return _children->find(name);
        }
        validate_object();
        for (auto it = begin(); it != end(); ++it) {
            it->validate_key();
            if (it->value().value == name) {
                return it->children();
            }
        }
        return nullptr;
    }

    /// Iterato through an object and call a function for each key-value-pair
    /// The first argument should be the name and the second a const
    /// JsonNode&
    template <typename F>
    void visit(F f) const {
        validate_object();

        for (auto &key : *this) {
            auto &child = *key.children();
            // Note: Wierd syntax here is to have special behaviour for
            // value() for keys
            f(key._value.value, child);
        }
    }

    /// Get the value as a number. The whole number must fit the requested
    /// type: an integer type accepts only integer notation ("12", "-3"), so
    /// "1.5" and "2e3" throw std::invalid_argument instead of being truncated;
    /// a floating point type accepts the full JSON number syntax.
    template <typename T = int>
    T number() const {
        validate_number();
        auto out = T{};
        const auto *end = _value.value.data() + _value.value.size();
        const std::from_chars_result result =
            std::from_chars(_value.value.data(), end, out);
        if (result.ec == std::errc::invalid_argument ||
            result.ec == std::errc::result_out_of_range ||
            result.ptr != end) {
            throw std::invalid_argument{"invalid number"};
        }
        return out;
    }

    bool boolean() const {
        validate_bool();
        return _value.value == "true";
    }

    /// Get the raw string content as seen in the string that was parsed to
    /// generate the json object
    std::string_view raw() const {
        validate_string();
        return _value.value;
    }

    /// Get a string where the escape characters is applied. `\uXXXX` is
    /// decoded to UTF-8, a surrogate pair to one code point. A lone surrogate
    /// (a high one not followed by a low one, or a low one on its own) becomes
    /// U+FFFD. An unknown escape or `\u` without four hex digits throws
    /// std::runtime_error.
    std::string str() const {
        auto text = raw();
        auto res = std::string{};
        res.reserve(text.size());

        for (size_t i = 0; i < text.size(); ++i) {
            char c = text[i];
            if (c != '\\') {
                res.push_back(c);
                continue;
            }
            if (++i >= text.size()) {
                throw std::runtime_error(
                    "String ends with an unescaped backslash");
            }
            switch (text[i]) {
            case '\"':
                res.push_back('\"');
                break;
            case '\\':
                res.push_back('\\');
                break;
            case '/':
                res.push_back('/');
                break;
            case 'b':
                res.push_back('\b');
                break;
            case 'f':
                res.push_back('\f');
                break;
            case 'n':
                res.push_back('\n');
                break;
            case 'r':
                res.push_back('\r');
                break;
            case 't':
                res.push_back('\t');
                break;
            case 'u': {
                auto code = json_internal::hex4(text, i + 1);
                i += 4;
                if (code >= 0xD800 && code < 0xDC00) {
                    // A high surrogate needs a low one right after it
                    if (i + 2 < text.size() && text[i + 1] == '\\' &&
                        text[i + 2] == 'u') {
                        auto low = json_internal::hex4(text, i + 3);
                        if (low >= 0xDC00 && low < 0xE000) {
                            code = 0x10000 + ((code - 0xD800) << 10) +
                                   (low - 0xDC00);
                            i += 6;
                        }
                        else {
                            code = 0xFFFD;
                        }
                    }
                    else {
                        code = 0xFFFD;
                    }
                }
                else if (code >= 0xDC00 && code < 0xE000) {
                    code = 0xFFFD;
                }
                json_internal::append_utf8(res, code);
                break;
            }
            default:
                throw std::runtime_error("Invalid escape sequence: \\" +
                                         std::string(1, text[i]));
            }
        }

        return res;
    }

    /// Convert the value to a custuom type.
    /// There is template specialization for objects that has a member function
    /// with the signature `from_json(const JsonNode&)`
    template <typename T>
    T as() const {
        return number<T>();
    }

    template <typename T>
        requires HasFromJsonFunction<T>
    T as() const {
        auto ret = T{};
        ret.from_json(*this);
        return ret;
    }

    /// The same as `as<T>` but places the value on a specified variable
    template <typename T>
    void get_to(T &value) const {
        value = as<T>();
    }

    template <typename T>
        requires HasFromJsonFunction<T>
    void get_to(T &value) const {
        value.from_json(*this);
    }

private:
    void validate_object() const {
        if (_value.type != TokenType::BEGIN_OBJECT) {
            throw std::invalid_argument{"json entity is not of type 'object'"};
        }
    }

    void validate_key() const {
        if (_value.type != TokenType::KEY) {
            throw std::invalid_argument{"json entity is not of type 'key'"};
        }
        if (!_children) {
            throw std::invalid_argument{"key has no child!"};
        }
    }

    void validate_number() const {
        if (_value.type != TokenType::NUMBER) {
            throw std::invalid_argument{"json entity is not of type 'number'"};
        }
    }

    void validate_bool() const {
        if (_value.type != TokenType::BOOLEAN) {
            throw std::invalid_argument{"json entity is not of type 'boolean'"};
        }
    }

    void validate_string() const {
        if (_value.type != TokenType::STRING) {
            throw std::invalid_argument{"json entity is not of type 'string'"};
        }
    }

    Token _value;
    const JsonNode *_children = nullptr;
    const JsonNode *_next = nullptr;
};

template <>
inline std::string JsonNode::as<std::string>() const {
    return str();
}

template <>
inline bool JsonNode::as<bool>() const {
    return boolean();
}

/// Print the object to a output stream
/// Note that the JsonNode is not commonly used for output (since there is the
/// JsonOut object), but this could be used when you want to view incoming data
inline void dump(const JsonNode &node, std::ostream &os, int indent = 0) {

    int current_width =
        os.width(); // Capture the current width set by std::setw

    if (!current_width) {
        current_width = 2;
    }

    auto print_indent = [current_width, &os](int n) {
        os << std::setw(n * current_width) << "";
    };

    switch (node.value().type) {
    case TokenType::BEGIN_OBJECT: {
        os << "{\n";
        bool first = true;
        for (const auto &child : node) {
            if (!first) {
                os << ",\n";
            }
            first = false;
            print_indent(indent + 1);
            os << std::quoted(child.value().value) << ": ";
            dump(*child.children(), os, indent + 1);
        }
        os << "\n";
        print_indent(indent);
        os << "}";
        break;
    }
    case TokenType::BEGIN_ARRAY: {
        os << "[\n";
        bool first = true;
        for (const auto &child : node) {
            if (!first) {
                os << ",\n";
            }
            first = false;
            print_indent(indent + 1);
            dump(child, os, indent + 1);
        }
        os << "\n";
        print_indent(indent);
        os << "]";
        break;
    }
    case TokenType::STRING:
        os << std::quoted(node.raw());
        break;
    case TokenType::NUMBER:
        os << node.value().value; // The number as written
        break;
    case TokenType::BOOLEAN:
        os << std::boolalpha << node.boolean();
        break;
    case TokenType::NULL_VALUE:
        os << "null";
        break;
    default:
        break;
    }
}

inline std::ostream &operator<<(std::ostream &os, const JsonNode &node) {
    dump(node, os);
    return os;
}
} // namespace json
