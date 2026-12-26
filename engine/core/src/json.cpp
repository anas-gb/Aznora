#include "aznora/core/json.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace aznora::core {

namespace {

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src) {}

    JsonValue parse() {
        skip_ws();
        JsonValue v = parse_value();
        skip_ws();
        if (pos_ != src_.size()) {
            fail("unexpected trailing characters");
        }
        return v;
    }

private:
    void fail(const std::string& msg) const {
        throw std::runtime_error("JSON parse error at line " + std::to_string(line_) +
                                 ", col " + std::to_string(col_) + ": " + msg);
    }

    [[nodiscard]] char peek() const noexcept {
        return pos_ < src_.size() ? src_[pos_] : '\0';
    }

    char get() {
        if (pos_ >= src_.size()) fail("unexpected end of input");
        char c = src_[pos_++];
        if (c == '\n') {
            ++line_;
            col_ = 1;
        } else {
            ++col_;
        }
        return c;
    }

    void skip_ws() noexcept {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                get();
            } else {
                break;
            }
        }
    }

    void expect_literal(std::string_view lit) {
        for (char expected : lit) {
            if (get() != expected) fail("invalid literal, expected '" + std::string(lit) + "'");
        }
    }

    JsonValue parse_value() {
        skip_ws();
        char c = peek();
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') return parse_string();
        if (c == 't') {
            expect_literal("true");
            return JsonValue(true);
        }
        if (c == 'f') {
            expect_literal("false");
            return JsonValue(false);
        }
        if (c == 'n') {
            expect_literal("null");
            return JsonValue(nullptr);
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parse_number();
        }
        fail("unexpected token");
        return nullptr;
    }

    static void append_utf8(std::string& out, std::uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    std::uint32_t parse_hex4() {
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            char c = get();
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(10 + (c - 'a'));
            else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(10 + (c - 'A'));
            else fail("invalid hex digit in \\u escape");
        }
        return value;
    }

    std::string parse_string() {
        if (get() != '"') fail("expected '\"'");
        std::string out;
        for (;;) {
            char c = get();
            if (c == '"') return out;
            if (c == '\\') {
                char esc = get();
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        std::uint32_t cp = parse_hex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (get() != '\\' || get() != 'u') fail("expected low surrogate");
                            std::uint32_t low = parse_hex4();
                            if (low < 0xDC00 || low > 0xDFFF) fail("invalid low surrogate");
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default: fail("invalid escape character");
                }
            } else {
                if (static_cast<unsigned char>(c) < 0x20) {
                    fail("unescaped control character in string");
                }
                out.push_back(c);
            }
        }
    }

    JsonValue parse_number() {
        const std::size_t start = pos_;
        if (peek() == '-') get();
        if (peek() == '0') {
            get();
        } else if (std::isdigit(static_cast<unsigned char>(peek()))) {
            while (std::isdigit(static_cast<unsigned char>(peek()))) get();
        } else {
            fail("invalid number");
        }
        if (peek() == '.') {
            get();
            if (!std::isdigit(static_cast<unsigned char>(peek()))) fail("expected digit after '.'");
            while (std::isdigit(static_cast<unsigned char>(peek()))) get();
        }
        if (peek() == 'e' || peek() == 'E') {
            get();
            if (peek() == '+' || peek() == '-') get();
            if (!std::isdigit(static_cast<unsigned char>(peek()))) fail("expected digit in exponent");
            while (std::isdigit(static_cast<unsigned char>(peek()))) get();
        }
        std::string token(src_.substr(start, pos_ - start));
        char* end = nullptr;
        const double val = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size() || !std::isfinite(val)) {
            fail("number out of range");
        }
        return JsonValue(val);
    }

    JsonValue parse_array() {
        get();  // '['
        JsonValue::Array arr;
        skip_ws();
        if (peek() == ']') {
            get();
            return JsonValue(std::move(arr));
        }
        for (;;) {
            arr.push_back(parse_value());
            skip_ws();
            char c = get();
            if (c == ']') return JsonValue(std::move(arr));
            if (c != ',') fail("expected ',' or ']' in array");
        }
    }

    JsonValue parse_object() {
        get();  // '{'
        JsonValue::Object obj;
        skip_ws();
        if (peek() == '}') {
            get();
            return JsonValue(std::move(obj));
        }
        for (;;) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            if (get() != ':') fail("expected ':' after object key");
            JsonValue val = parse_value();
            obj.insert_or_assign(std::move(key), std::move(val));
            skip_ws();
            char c = get();
            if (c == '}') return JsonValue(std::move(obj));
            if (c != ',') fail("expected ',' or '}' in object");
        }
    }

    std::string_view src_;
    std::size_t pos_ = 0;
    std::size_t line_ = 1;
    std::size_t col_ = 1;
};

}  // namespace

bool JsonValue::as_bool() const {
    if (!is_bool()) throw std::runtime_error("JSON type error: expected bool");
    return std::get<bool>(data_);
}

double JsonValue::as_double() const {
    if (!is_number()) throw std::runtime_error("JSON type error: expected number");
    return std::get<double>(data_);
}

std::int64_t JsonValue::as_i64() const {
    const double d = as_double();
    return static_cast<std::int64_t>(std::llround(d));
}

const std::string& JsonValue::as_string() const {
    if (!is_string()) throw std::runtime_error("JSON type error: expected string");
    return std::get<std::string>(data_);
}

const JsonValue::Array& JsonValue::as_array() const {
    if (!is_array()) throw std::runtime_error("JSON type error: expected array");
    return std::get<Array>(data_);
}

const JsonValue::Object& JsonValue::as_object() const {
    if (!is_object()) throw std::runtime_error("JSON type error: expected object");
    return std::get<Object>(data_);
}

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    if (!is_object()) return nullptr;
    const auto& obj = std::get<Object>(data_);
    auto it = obj.find(key);
    return it == obj.end() ? nullptr : &it->second;
}

const JsonValue& JsonValue::require(std::string_view key) const {
    const JsonValue* v = find(key);
    if (!v) throw std::runtime_error("JSON missing required field: " + std::string(key));
    return *v;
}

const std::string& JsonValue::require_string(std::string_view key) const {
    return require(key).as_string();
}

double JsonValue::require_double(std::string_view key) const {
    return require(key).as_double();
}

std::int64_t JsonValue::require_i64(std::string_view key) const {
    return require(key).as_i64();
}

bool JsonValue::require_bool(std::string_view key) const {
    return require(key).as_bool();
}

JsonValue parse_json(std::string_view text) {
    Parser p(text);
    return p.parse();
}

JsonValue load_json_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Failed to open JSON file: " + path.string());
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return parse_json(oss.str());
}

}  // namespace aznora::core
