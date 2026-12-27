#include "windsim/core/json_mini.hpp"

#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace windsim {

const std::string& JsonValue::as_string() const {
    if (!is_string()) {
        throw std::runtime_error("JsonValue is not a string");
    }
    return std::get<std::string>(data);
}

const JsonValue::Array& JsonValue::as_array() const {
    if (!is_array()) {
        throw std::runtime_error("JsonValue is not an array");
    }
    return std::get<Array>(data);
}

const JsonValue::Object& JsonValue::as_object() const {
    if (!is_object()) {
        throw std::runtime_error("JsonValue is not an object");
    }
    return std::get<Object>(data);
}

bool JsonValue::contains(const std::string& key) const {
    return find(key) != nullptr;
}

const JsonValue* JsonValue::find(const std::string& key) const {
    if (!is_object()) {
        return nullptr;
    }
    const auto& obj = std::get<Object>(data);
    const auto it = obj.find(key);
    return it == obj.end() ? nullptr : &it->second;
}

namespace {

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src) {}

    JsonValue parse() {
        skip_ws();
        JsonValue v = parse_value();
        skip_ws();
        if (pos_ != src_.size()) {
            throw std::runtime_error("Unexpected trailing characters in JSON");
        }
        return v;
    }

private:
    void skip_ws() noexcept {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    char peek() const {
        if (pos_ >= src_.size()) {
            throw std::runtime_error("Unexpected end of JSON input");
        }
        return src_[pos_];
    }

    JsonValue parse_value() {
        skip_ws();
        const char c = peek();
        if (c == '{') {
            return parse_object();
        }
        if (c == '[') {
            return parse_array();
        }
        if (c == '"') {
            return JsonValue(parse_string());
        }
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
        if (c == '-' || (c >= '0' && c <= '9')) {
            return JsonValue(parse_number());
        }
        throw std::runtime_error(std::string("Unexpected JSON token: ") + c);
    }

    void expect_literal(std::string_view lit) {
        if (src_.substr(pos_, lit.size()) != lit) {
            throw std::runtime_error("Invalid JSON literal");
        }
        pos_ += lit.size();
    }

    std::string parse_string() {
        if (peek() != '"') {
            throw std::runtime_error("Expected '\"'");
        }
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') {
                return out;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    throw std::runtime_error("Unterminated JSON escape");
                }
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    case '/':
                        out.push_back('/');
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) {
                            throw std::runtime_error("Invalid \\u escape");
                        }
                        unsigned int code = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = src_[pos_++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') {
                                code |= static_cast<unsigned int>(h - '0');
                            } else if (h >= 'a' && h <= 'f') {
                                code |= static_cast<unsigned int>(10 + h - 'a');
                            } else if (h >= 'A' && h <= 'F') {
                                code |= static_cast<unsigned int>(10 + h - 'A');
                            } else {
                                throw std::runtime_error("Invalid hex in \\u escape");
                            }
                        }
                        if (code < 0x80U) {
                            out.push_back(static_cast<char>(code));
                        } else if (code < 0x800U) {
                            out.push_back(static_cast<char>(0xC0U | (code >> 6)));
                            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
                        } else {
                            out.push_back(static_cast<char>(0xE0U | (code >> 12)));
                            out.push_back(static_cast<char>(0x80U | ((code >> 6) & 0x3FU)));
                            out.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
                        }
                        break;
                    }
                    default:
                        throw std::runtime_error("Unknown JSON escape sequence");
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("Unterminated JSON string");
    }

    double parse_number() {
        const std::size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') {
            ++pos_;
        }
        while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
            ++pos_;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }
        double value = 0.0;
        const auto res = std::from_chars(src_.data() + start, src_.data() + pos_, value);
        if (res.ec != std::errc{} || res.ptr != src_.data() + pos_) {
            throw std::runtime_error("Invalid JSON number");
        }
        return value;
    }

    JsonValue parse_array() {
        ++pos_;  // '['
        JsonValue::Array arr;
        skip_ws();
        if (peek() == ']') {
            ++pos_;
            return JsonValue(std::move(arr));
        }
        while (true) {
            arr.push_back(parse_value());
            skip_ws();
            const char c = peek();
            if (c == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
            if (c != ',') {
                throw std::runtime_error("Expected ',' or ']' in JSON array");
            }
            ++pos_;
        }
    }

    JsonValue parse_object() {
        ++pos_;  // '{'
        JsonValue::Object obj;
        skip_ws();
        if (peek() == '}') {
            ++pos_;
            return JsonValue(std::move(obj));
        }
        while (true) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            if (peek() != ':') {
                throw std::runtime_error("Expected ':' in JSON object");
            }
            ++pos_;
            obj.emplace(std::move(key), parse_value());
            skip_ws();
            const char c = peek();
            if (c == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
            if (c != ',') {
                throw std::runtime_error("Expected ',' or '}' in JSON object");
            }
            ++pos_;
        }
    }

    std::string_view src_;
    std::size_t pos_ = 0;
};

void write_escaped_string(std::ostringstream& os, const std::string& s) {
    os << '"';
    for (const char c : s) {
        switch (c) {
            case '"':
                os << "\\\"";
                break;
            case '\\':
                os << "\\\\";
                break;
            case '\b':
                os << "\\b";
                break;
            case '\f':
                os << "\\f";
                break;
            case '\n':
                os << "\\n";
                break;
            case '\r':
                os << "\\r";
                break;
            case '\t':
                os << "\\t";
                break;
            default:
                if (static_cast<unsigned char>(c) < 0x20U) {
                    os << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                       << static_cast<unsigned int>(static_cast<unsigned char>(c)) << std::dec;
                } else {
                    os << c;
                }
                break;
        }
    }
    os << '"';
}

void write_value(std::ostringstream& os, const JsonValue& v) {
    if (v.is_null()) {
        os << "null";
    } else if (v.is_bool()) {
        os << (v.as_bool() ? "true" : "false");
    } else if (v.is_number()) {
        double n = v.as_number();
        if (!std::isfinite(n)) {
            os << "null";
        } else {
            if (n == 0.0) {
                n = 0.0;
            }
            double intpart = 0.0;
            if (std::modf(n, &intpart) == 0.0 && std::abs(n) < 9007199254740992.0) {
                os << static_cast<std::int64_t>(n);
            } else {
                os << std::setprecision(17) << n;
            }
        }
    } else if (v.is_string()) {
        write_escaped_string(os, v.as_string());
    } else if (v.is_array()) {
        os << '[';
        const auto& arr = v.as_array();
        for (std::size_t i = 0; i < arr.size(); ++i) {
            if (i > 0) {
                os << ',';
            }
            write_value(os, arr[i]);
        }
        os << ']';
    } else if (v.is_object()) {
        os << '{';
        const auto& obj = v.as_object();
        bool first = true;
        for (const auto& [k, val] : obj) {
            if (!first) {
                os << ',';
            }
            first = false;
            write_escaped_string(os, k);
            os << ':';
            write_value(os, val);
        }
        os << '}';
    }
}

}  // namespace

JsonValue json_parse(std::string_view text) {
    Parser parser(text);
    return parser.parse();
}

std::string json_stringify(const JsonValue& value) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    write_value(os, value);
    return os.str();
}

std::string bytes_to_hex(const std::uint8_t* data, std::size_t size) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0xFU]);
        out.push_back(kHex[data[i] & 0xFU]);
    }
    return out;
}

std::vector<std::uint8_t> hex_to_bytes(std::string_view hex) {
    if ((hex.size() % 2) != 0) {
        throw std::runtime_error("Hex string length must be even");
    }
    auto nibble = [](char c) -> std::uint8_t {
        if (c >= '0' && c <= '9') {
            return static_cast<std::uint8_t>(c - '0');
        }
        if (c >= 'a' && c <= 'f') {
            return static_cast<std::uint8_t>(10 + c - 'a');
        }
        if (c >= 'A' && c <= 'F') {
            return static_cast<std::uint8_t>(10 + c - 'A');
        }
        throw std::runtime_error("Invalid hex character");
    };
    std::vector<std::uint8_t> out;
    out.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
    }
    return out;
}

}  // namespace windsim
