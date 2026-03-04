/**
 * @file ac_json.hpp
 * @brief Minimal JSON builder and parser for AnkiConnect protocol.
 *
 * Builder emits JSON strings for the 7 AnkiConnect actions.
 * Parser extracts result/error from responses and navigates known structures.
 * No generic DOM — purpose-built for fixed AnkiConnect shapes.
 */

#ifndef AC_JSON_HPP
#define AC_JSON_HPP

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <map>
#include <optional>

namespace Anki
{

    // ═══════════════════════════ JSON Value Types ════════════════════════════

    enum class JsonType
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    /**
     * Lightweight JSON value for parsing AnkiConnect responses.
     * Not a full DOM—just enough to walk known response shapes.
     */
    class JsonValue
    {
    public:
        JsonValue();
        JsonValue(const JsonValue&) = default;
        JsonValue& operator=(const JsonValue&) = default;
        JsonValue(JsonValue&&) noexcept = default;
        JsonValue& operator=(JsonValue&&) noexcept = default;
        explicit JsonValue(std::nullptr_t);
        explicit JsonValue(bool v);
        explicit JsonValue(int64_t v);
        explicit JsonValue(double v);
        explicit JsonValue(const std::string &v);
        explicit JsonValue(std::string &&v);

        static JsonValue array();
        static JsonValue object();

        JsonType type() const { return type_; }
        bool isNull() const { return type_ == JsonType::Null; }
        bool isBool() const { return type_ == JsonType::Bool; }
        bool isNumber() const { return type_ == JsonType::Number; }
        bool isString() const { return type_ == JsonType::String; }
        bool isArray() const { return type_ == JsonType::Array; }
        bool isObject() const { return type_ == JsonType::Object; }

        bool asBool(bool def = false) const;
        int64_t asInt(int64_t def = 0) const;
        double asDouble(double def = 0.0) const;
        const std::string &asString() const;

        // Array access
        size_t size() const;
        const JsonValue &operator[](size_t idx) const;
        void push_back(JsonValue v);

        // Object access
        bool has(const std::string &key) const;
        const JsonValue &operator[](const std::string &key) const;
        void set(const std::string &key, JsonValue v);

        const std::vector<JsonValue> &arrayItems() const { return arr_; }
        const std::map<std::string, JsonValue, std::less<>> &objectItems() const { return obj_; }

    private:
        JsonType type_ = JsonType::Null;
        bool boolVal_ = false;
        double numVal_ = 0.0;
        std::string strVal_;
        std::vector<JsonValue> arr_;
        std::map<std::string, JsonValue, std::less<>> obj_;
    };

    // ═══════════════════════════ JSON Builder ════════════════════════════════

    /**
     * Builds JSON strings for AnkiConnect requests.
     * Fluent interface: begin/end object/array, add key/value pairs.
     */
    class JsonBuilder
    {
    public:
        JsonBuilder &beginObject();
        JsonBuilder &endObject();
        JsonBuilder &beginArray();
        JsonBuilder &endArray();

        JsonBuilder &key(const std::string &k);
        JsonBuilder &value(const std::string &v);
        JsonBuilder &value(const char *v);
        JsonBuilder &value(int64_t v);
        JsonBuilder &value(int v);
        JsonBuilder &value(bool v);
        JsonBuilder &valueNull();

        // Convenience: key("k").value(v)
        JsonBuilder &kv(const std::string &k, const std::string &v);
        JsonBuilder &kv(const std::string &k, const char *v);
        JsonBuilder &kv(const std::string &k, int64_t v);
        JsonBuilder &kv(const std::string &k, int v);
        JsonBuilder &kv(const std::string &k, bool v);
        JsonBuilder &kvNull(const std::string &k);

        std::string str() const { return buf_; }
        void clear()
        {
            buf_.clear();
            needComma_ = false;
        }

    private:
        void comma();
        static std::string escapeString(const std::string &s);

        std::string buf_;
        bool needComma_ = false;
    };

    // ═══════════════════════════ JSON Parser ═════════════════════════════════

    /**
     * Parse a JSON string into a JsonValue.
     * Returns nullopt on parse error.
     */
    std::optional<JsonValue> parseJson(const std::string &json);

} // namespace Anki

#endif // AC_JSON_HPP
