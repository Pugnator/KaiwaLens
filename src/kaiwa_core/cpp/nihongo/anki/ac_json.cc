/**
 * @file ac_json.cc
 * @brief Minimal JSON builder and parser implementation.
 */

#include "ac_json.hpp"
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace Anki
{

    // ═══════════════════════════ JsonValue ═══════════════════════════════════

    static const JsonValue kNullValue;
    static const std::string kEmptyStr;

    JsonValue::JsonValue() : type_(JsonType::Null) {}
    JsonValue::JsonValue(std::nullptr_t) : type_(JsonType::Null) {}
    JsonValue::JsonValue(bool v) : type_(JsonType::Bool), boolVal_(v) {}
    JsonValue::JsonValue(int64_t v) : type_(JsonType::Number), numVal_(static_cast<double>(v)) {}
    JsonValue::JsonValue(double v) : type_(JsonType::Number), numVal_(v) {}
    JsonValue::JsonValue(const std::string &v) : type_(JsonType::String), strVal_(v) {}
    JsonValue::JsonValue(std::string &&v) : type_(JsonType::String), strVal_(std::move(v)) {}

    JsonValue JsonValue::array()
    {
        JsonValue v;
        v.type_ = JsonType::Array;
        return v;
    }
    JsonValue JsonValue::object()
    {
        JsonValue v;
        v.type_ = JsonType::Object;
        return v;
    }

    bool JsonValue::asBool(bool def) const { return isBool() ? boolVal_ : def; }
    int64_t JsonValue::asInt(int64_t def) const { return isNumber() ? static_cast<int64_t>(numVal_) : def; }
    double JsonValue::asDouble(double def) const { return isNumber() ? numVal_ : def; }
    const std::string &JsonValue::asString() const { return isString() ? strVal_ : kEmptyStr; }

    size_t JsonValue::size() const
    {
        if (isArray())
            return arr_.size();
        if (isObject())
            return obj_.size();
        return 0;
    }

    const JsonValue &JsonValue::operator[](size_t idx) const
    {
        if (isArray() && idx < arr_.size())
            return arr_[idx];
        return kNullValue;
    }

    void JsonValue::push_back(JsonValue v)
    {
        if (isArray())
            arr_.push_back(std::move(v));
    }

    bool JsonValue::has(const std::string &key) const
    {
        return isObject() && obj_.count(key) > 0;
    }

    const JsonValue &JsonValue::operator[](const std::string &key) const
    {
        if (isObject())
        {
            auto it = obj_.find(key);
            if (it != obj_.end())
                return it->second;
        }
        return kNullValue;
    }

    void JsonValue::set(const std::string &key, JsonValue v)
    {
        if (isObject())
            obj_[key] = std::move(v);
    }

    // ═══════════════════════════ JsonBuilder ═════════════════════════════════

    void JsonBuilder::comma()
    {
        if (needComma_)
            buf_ += ',';
        needComma_ = false;
    }

    std::string JsonBuilder::escapeString(const std::string &s)
    {
        std::string out;
        out.reserve(s.size() + 2);
        out += '"';
        for (unsigned char c : s)
        {
            switch (c)
            {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20)
                {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                }
                else
                {
                    out += static_cast<char>(c);
                }
                break;
            }
        }
        out += '"';
        return out;
    }

    JsonBuilder &JsonBuilder::beginObject()
    {
        comma();
        buf_ += '{';
        needComma_ = false;
        return *this;
    }
    JsonBuilder &JsonBuilder::endObject()
    {
        buf_ += '}';
        needComma_ = true;
        return *this;
    }
    JsonBuilder &JsonBuilder::beginArray()
    {
        comma();
        buf_ += '[';
        needComma_ = false;
        return *this;
    }
    JsonBuilder &JsonBuilder::endArray()
    {
        buf_ += ']';
        needComma_ = true;
        return *this;
    }

    JsonBuilder &JsonBuilder::key(const std::string &k)
    {
        comma();
        buf_ += escapeString(k);
        buf_ += ':';
        needComma_ = false;
        return *this;
    }

    JsonBuilder &JsonBuilder::value(const std::string &v)
    {
        comma();
        buf_ += escapeString(v);
        needComma_ = true;
        return *this;
    }
    JsonBuilder &JsonBuilder::value(const char *v) { return value(std::string(v ? v : "")); }
    JsonBuilder &JsonBuilder::value(int64_t v)
    {
        comma();
        buf_ += std::to_string(v);
        needComma_ = true;
        return *this;
    }
    JsonBuilder &JsonBuilder::value(int v) { return value(static_cast<int64_t>(v)); }
    JsonBuilder &JsonBuilder::value(bool v)
    {
        comma();
        buf_ += v ? "true" : "false";
        needComma_ = true;
        return *this;
    }
    JsonBuilder &JsonBuilder::valueNull()
    {
        comma();
        buf_ += "null";
        needComma_ = true;
        return *this;
    }

    JsonBuilder &JsonBuilder::kv(const std::string &k, const std::string &v) { return key(k).value(v); }
    JsonBuilder &JsonBuilder::kv(const std::string &k, const char *v) { return key(k).value(v); }
    JsonBuilder &JsonBuilder::kv(const std::string &k, int64_t v) { return key(k).value(v); }
    JsonBuilder &JsonBuilder::kv(const std::string &k, int v) { return key(k).value(v); }
    JsonBuilder &JsonBuilder::kv(const std::string &k, bool v) { return key(k).value(v); }
    JsonBuilder &JsonBuilder::kvNull(const std::string &k) { return key(k).valueNull(); }

    // ═══════════════════════════ JSON Parser ═════════════════════════════════

    namespace
    {

        class Parser
        {
        public:
            explicit Parser(const std::string &input) : data_(input), pos_(0) {}

            std::optional<JsonValue> parse()
            {
                skipWhitespace();
                auto val = parseValue();
                if (!val)
                    return std::nullopt;
                skipWhitespace();
                return val;
            }

        private:
            const std::string &data_;
            size_t pos_;

            char peek() const { return pos_ < data_.size() ? data_[pos_] : '\0'; }
            char next() { return pos_ < data_.size() ? data_[pos_++] : '\0'; }
            bool eof() const { return pos_ >= data_.size(); }

            void skipWhitespace()
            {
                while (pos_ < data_.size() && std::isspace(static_cast<unsigned char>(data_[pos_])))
                    ++pos_;
            }

            bool expect(char c)
            {
                skipWhitespace();
                if (peek() == c)
                {
                    ++pos_;
                    return true;
                }
                return false;
            }

            std::optional<JsonValue> parseValue()
            {
                skipWhitespace();
                if (eof())
                    return std::nullopt;

                char c = peek();
                if (c == '{')
                    return parseObject();
                if (c == '[')
                    return parseArray();
                if (c == '"')
                    return parseString();
                if (c == 't' || c == 'f')
                    return parseBool();
                if (c == 'n')
                    return parseNull();
                if (c == '-' || std::isdigit(static_cast<unsigned char>(c)))
                    return parseNumber();
                return std::nullopt;
            }

            std::optional<JsonValue> parseObject()
            {
                if (!expect('{'))
                    return std::nullopt;
                auto obj = JsonValue::object();
                skipWhitespace();
                if (peek() == '}')
                {
                    ++pos_;
                    return obj;
                }

                while (true)
                {
                    skipWhitespace();
                    auto keyVal = parseString();
                    if (!keyVal || !keyVal->isString())
                        return std::nullopt;
                    std::string k = keyVal->asString();

                    skipWhitespace();
                    if (!expect(':'))
                        return std::nullopt;

                    auto val = parseValue();
                    if (!val)
                        return std::nullopt;
                    obj.set(k, std::move(*val));

                    skipWhitespace();
                    if (peek() == ',')
                    {
                        ++pos_;
                        continue;
                    }
                    if (peek() == '}')
                    {
                        ++pos_;
                        return obj;
                    }
                    return std::nullopt;
                }
            }

            std::optional<JsonValue> parseArray()
            {
                if (!expect('['))
                    return std::nullopt;
                auto arr = JsonValue::array();
                skipWhitespace();
                if (peek() == ']')
                {
                    ++pos_;
                    return arr;
                }

                while (true)
                {
                    auto val = parseValue();
                    if (!val)
                        return std::nullopt;
                    arr.push_back(std::move(*val));

                    skipWhitespace();
                    if (peek() == ',')
                    {
                        ++pos_;
                        continue;
                    }
                    if (peek() == ']')
                    {
                        ++pos_;
                        return arr;
                    }
                    return std::nullopt;
                }
            }

            std::optional<JsonValue> parseString()
            {
                if (!expect('"'))
                    return std::nullopt;
                std::string result;
                while (!eof())
                {
                    char c = next();
                    if (c == '"')
                        return JsonValue(std::move(result));
                    if (c == '\\')
                    {
                        if (eof())
                            return std::nullopt;
                        char e = next();
                        switch (e)
                        {
                        case '"':
                            result += '"';
                            break;
                        case '\\':
                            result += '\\';
                            break;
                        case '/':
                            result += '/';
                            break;
                        case 'b':
                            result += '\b';
                            break;
                        case 'f':
                            result += '\f';
                            break;
                        case 'n':
                            result += '\n';
                            break;
                        case 'r':
                            result += '\r';
                            break;
                        case 't':
                            result += '\t';
                            break;
                        case 'u':
                        {
                            // Parse 4 hex digits
                            if (pos_ + 4 > data_.size())
                                return std::nullopt;
                            std::string hex = data_.substr(pos_, 4);
                            pos_ += 4;
                            unsigned long cp = std::strtoul(hex.c_str(), nullptr, 16);
                            // Simple UTF-8 encoding
                            if (cp < 0x80)
                            {
                                result += static_cast<char>(cp);
                            }
                            else if (cp < 0x800)
                            {
                                result += static_cast<char>(0xC0 | (cp >> 6));
                                result += static_cast<char>(0x80 | (cp & 0x3F));
                            }
                            else
                            {
                                // Check for surrogate pair
                                if (cp >= 0xD800 && cp <= 0xDBFF)
                                {
                                    // High surrogate — expect \uDCxx
                                    if (pos_ + 6 <= data_.size() && data_[pos_] == '\\' && data_[pos_ + 1] == 'u')
                                    {
                                        pos_ += 2;
                                        std::string hex2 = data_.substr(pos_, 4);
                                        pos_ += 4;
                                        unsigned long cp2 = std::strtoul(hex2.c_str(), nullptr, 16);
                                        if (cp2 >= 0xDC00 && cp2 <= 0xDFFF)
                                        {
                                            unsigned long full = 0x10000 + ((cp - 0xD800) << 10) + (cp2 - 0xDC00);
                                            result += static_cast<char>(0xF0 | (full >> 18));
                                            result += static_cast<char>(0x80 | ((full >> 12) & 0x3F));
                                            result += static_cast<char>(0x80 | ((full >> 6) & 0x3F));
                                            result += static_cast<char>(0x80 | (full & 0x3F));
                                        }
                                        else
                                        {
                                            result += "\xEF\xBF\xBD"; // replacement char
                                        }
                                    }
                                    else
                                    {
                                        result += "\xEF\xBF\xBD";
                                    }
                                }
                                else
                                {
                                    result += static_cast<char>(0xE0 | (cp >> 12));
                                    result += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                                    result += static_cast<char>(0x80 | (cp & 0x3F));
                                }
                            }
                            break;
                        }
                        default:
                            result += e;
                            break;
                        }
                    }
                    else
                    {
                        result += c;
                    }
                }
                return std::nullopt; // Unterminated string
            }

            std::optional<JsonValue> parseNumber()
            {
                size_t start = pos_;
                if (peek() == '-')
                    ++pos_;
                while (pos_ < data_.size() && std::isdigit(static_cast<unsigned char>(data_[pos_])))
                    ++pos_;

                bool isFloat = false;
                if (pos_ < data_.size() && data_[pos_] == '.')
                {
                    isFloat = true;
                    ++pos_;
                    while (pos_ < data_.size() && std::isdigit(static_cast<unsigned char>(data_[pos_])))
                        ++pos_;
                }
                if (pos_ < data_.size() && (data_[pos_] == 'e' || data_[pos_] == 'E'))
                {
                    isFloat = true;
                    ++pos_;
                    if (pos_ < data_.size() && (data_[pos_] == '+' || data_[pos_] == '-'))
                        ++pos_;
                    while (pos_ < data_.size() && std::isdigit(static_cast<unsigned char>(data_[pos_])))
                        ++pos_;
                }

                std::string numStr = data_.substr(start, pos_ - start);
                if (numStr.empty())
                    return std::nullopt;

                if (isFloat)
                {
                    return JsonValue(std::stod(numStr));
                }
                else
                {
                    // Try int64_t first
                    try
                    {
                        int64_t val = std::stoll(numStr);
                        return JsonValue(val);
                    }
                    catch (...)
                    {
                        return JsonValue(std::stod(numStr));
                    }
                }
            }

            std::optional<JsonValue> parseBool()
            {
                if (data_.compare(pos_, 4, "true") == 0)
                {
                    pos_ += 4;
                    return JsonValue(true);
                }
                if (data_.compare(pos_, 5, "false") == 0)
                {
                    pos_ += 5;
                    return JsonValue(false);
                }
                return std::nullopt;
            }

            std::optional<JsonValue> parseNull()
            {
                if (data_.compare(pos_, 4, "null") == 0)
                {
                    pos_ += 4;
                    return JsonValue(nullptr);
                }
                return std::nullopt;
            }
        };

    } // anonymous namespace

    std::optional<JsonValue> parseJson(const std::string &json)
    {
        if (json.empty())
            return std::nullopt;
        Parser p(json);
        return p.parse();
    }

} // namespace Anki
