#include "common/protocol.hpp"

#include <chrono>
#include <cctype>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>

namespace accel {
namespace {

struct JsonValue {
    bool is_string = false;
    std::string text;
};

class JsonObjectParser {
public:
    explicit JsonObjectParser(const std::string& source)
        : source_(source) {}

    bool parse(std::map<std::string, JsonValue>& out, std::string& error) {
        // Протокол использует небольшой JSON-поднабор: объект, строки и числа.
        // Этого достаточно для wire format и не требует внешней зависимости.
        skip_ws();
        if (!consume('{')) {
            error = "expected JSON object";
            return false;
        }

        skip_ws();
        if (consume('}')) {
            return true;
        }

        while (pos_ < source_.size()) {
            std::string key;
            if (!parse_string(key, error)) {
                return false;
            }

            skip_ws();
            if (!consume(':')) {
                error = "expected ':' after key '" + key + "'";
                return false;
            }

            skip_ws();
            JsonValue value;
            if (!parse_value(value, error)) {
                return false;
            }
            out[key] = value;

            skip_ws();
            if (consume('}')) {
                skip_ws();
                if (pos_ != source_.size()) {
                    error = "unexpected characters after JSON object";
                    return false;
                }
                return true;
            }
            if (!consume(',')) {
                error = "expected ',' or '}'";
                return false;
            }
            skip_ws();
        }

        error = "unterminated JSON object";
        return false;
    }

private:
    void skip_ws() {
        while (pos_ < source_.size() &&
               std::isspace(static_cast<unsigned char>(source_[pos_]))) {
            ++pos_;
        }
    }

    bool consume(char ch) {
        if (pos_ < source_.size() && source_[pos_] == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parse_string(std::string& out, std::string& error) {
        if (!consume('"')) {
            error = "expected string";
            return false;
        }

        while (pos_ < source_.size()) {
            const char ch = source_[pos_++];
            if (ch == '"') {
                return true;
            }

            if (ch == '\\') {
                if (pos_ >= source_.size()) {
                    error = "unterminated escape sequence";
                    return false;
                }

                const char escaped = source_[pos_++];
                switch (escaped) {
                    case '"':
                    case '\\':
                    case '/':
                        out.push_back(escaped);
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
                    default:
                        error = "unsupported escape sequence";
                        return false;
                }
                continue;
            }

            out.push_back(ch);
        }

        error = "unterminated string";
        return false;
    }

    bool parse_value(JsonValue& out, std::string& error) {
        if (pos_ >= source_.size()) {
            error = "missing value";
            return false;
        }

        if (source_[pos_] == '"') {
            out.is_string = true;
            return parse_string(out.text, error);
        }

        const size_t start = pos_;
        if (source_[pos_] == '-') {
            ++pos_;
        }

        bool has_digits = false;
        while (pos_ < source_.size() &&
               std::isdigit(static_cast<unsigned char>(source_[pos_]))) {
            has_digits = true;
            ++pos_;
        }

        if (pos_ < source_.size() && source_[pos_] == '.') {
            ++pos_;
            while (pos_ < source_.size() &&
                   std::isdigit(static_cast<unsigned char>(source_[pos_]))) {
                has_digits = true;
                ++pos_;
            }
        }

        if (pos_ < source_.size() && (source_[pos_] == 'e' || source_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < source_.size() && (source_[pos_] == '+' || source_[pos_] == '-')) {
                ++pos_;
            }
            bool exponent_digits = false;
            while (pos_ < source_.size() &&
                   std::isdigit(static_cast<unsigned char>(source_[pos_]))) {
                exponent_digits = true;
                ++pos_;
            }
            if (!exponent_digits) {
                error = "invalid exponent";
                return false;
            }
        }

        if (!has_digits) {
            error = "expected number or string";
            return false;
        }

        out.is_string = false;
        out.text = source_.substr(start, pos_ - start);
        return true;
    }

    const std::string& source_;
    size_t pos_ = 0;
};

bool parse_object(const std::string& line,
                  std::map<std::string, JsonValue>& object,
                  std::string& error) {
    JsonObjectParser parser(line);
    return parser.parse(object, error);
}

bool get_string(const std::map<std::string, JsonValue>& object,
                const std::string& key,
                std::string& value,
                std::string& error) {
    const auto it = object.find(key);
    if (it == object.end()) {
        error = "missing field '" + key + "'";
        return false;
    }
    if (!it->second.is_string) {
        error = "field '" + key + "' must be a string";
        return false;
    }
    value = it->second.text;
    return true;
}

bool get_int(const std::map<std::string, JsonValue>& object,
             const std::string& key,
             int& value,
             std::string& error,
             int fallback = kProtocolVersion) {
    const auto it = object.find(key);
    if (it == object.end()) {
        value = fallback;
        return true;
    }
    if (it->second.is_string) {
        error = "field '" + key + "' must be a number";
        return false;
    }

    try {
        size_t consumed = 0;
        value = std::stoi(it->second.text, &consumed);
        if (consumed != it->second.text.size()) {
            throw std::invalid_argument("trailing characters");
        }
        return true;
    } catch (const std::exception&) {
        error = "field '" + key + "' has invalid integer value";
        return false;
    }
}

bool get_int64(const std::map<std::string, JsonValue>& object,
               const std::string& key,
               int64_t& value,
               std::string& error) {
    const auto it = object.find(key);
    if (it == object.end()) {
        error = "missing field '" + key + "'";
        return false;
    }
    if (it->second.is_string) {
        error = "field '" + key + "' must be a number";
        return false;
    }

    try {
        size_t consumed = 0;
        value = std::stoll(it->second.text, &consumed);
        if (consumed != it->second.text.size()) {
            throw std::invalid_argument("trailing characters");
        }
        return true;
    } catch (const std::exception&) {
        error = "field '" + key + "' has invalid int64 value";
        return false;
    }
}

bool get_double(const std::map<std::string, JsonValue>& object,
                const std::string& key,
                double& value,
                std::string& error) {
    const auto it = object.find(key);
    if (it == object.end()) {
        error = "missing field '" + key + "'";
        return false;
    }
    if (it->second.is_string) {
        error = "field '" + key + "' must be a number";
        return false;
    }

    try {
        size_t consumed = 0;
        value = std::stod(it->second.text, &consumed);
        if (consumed != it->second.text.size()) {
            throw std::invalid_argument("trailing characters");
        }
        return true;
    } catch (const std::exception&) {
        error = "field '" + key + "' has invalid floating-point value";
        return false;
    }
}

bool validate_version(int version, std::string& error) {
    // Версия проверяется до доступа к полезной нагрузке, чтобы старые сервисы
    // не пытались интерпретировать несовместимые сообщения.
    if (version != kProtocolVersion) {
        error = "unsupported protocol version: " + std::to_string(version);
        return false;
    }
    return true;
}

std::string escape_json(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (char ch : value) {
        switch (ch) {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped.push_back(ch);
                break;
        }
    }
    return escaped;
}

std::ostringstream json_stream() {
    std::ostringstream out;
    out << std::fixed << std::setprecision(6);
    return out;
}

} // namespace

std::string role_to_string(ClientRole role) {
    switch (role) {
        case ClientRole::NodeA:
            return "node_a";
        case ClientRole::NodeB:
            return "node_b";
    }
    return "node_a";
}

std::optional<ClientRole> parse_role(const std::string& value) {
    if (value == "node_a") {
        return ClientRole::NodeA;
    }
    if (value == "node_b") {
        return ClientRole::NodeB;
    }
    return std::nullopt;
}

std::string serialize_hello(const HelloMessage& message) {
    std::ostringstream out;
    out << "{\"version\":" << message.version
        << ",\"type\":\"hello\""
        << ",\"role\":\"" << role_to_string(message.role) << "\""
        << ",\"api_key\":\"" << escape_json(message.api_key) << "\"}";
    return out.str();
}

std::string serialize_accel(const AccelPacket& packet) {
    auto out = json_stream();
    out << "{\"version\":" << packet.version
        << ",\"type\":\"accel\""
        << ",\"timestamp\":" << packet.timestamp
        << ",\"x\":" << packet.x
        << ",\"y\":" << packet.y
        << ",\"z\":" << packet.z
        << "}";
    return out.str();
}

std::string serialize_module(const AccelModule& module) {
    auto out = json_stream();
    out << "{\"version\":" << module.version
        << ",\"type\":\"module\""
        << ",\"timestamp\":" << module.timestamp
        << ",\"module\":" << module.module
        << "}";
    return out.str();
}

bool parse_hello(const std::string& line, HelloMessage& message, std::string& error) {
    std::map<std::string, JsonValue> object;
    if (!parse_object(line, object, error)) {
        return false;
    }

    // Первое сообщение соединения определяет роль клиента и служит точкой
    // аутентификации на уровне приложения.
    std::string type;
    if (!get_string(object, "type", type, error)) {
        return false;
    }
    if (type != "hello") {
        error = "expected hello message";
        return false;
    }

    if (!get_int(object, "version", message.version, error) ||
        !validate_version(message.version, error)) {
        return false;
    }

    std::string role;
    if (!get_string(object, "role", role, error)) {
        return false;
    }
    auto parsed_role = parse_role(role);
    if (!parsed_role) {
        error = "unsupported client role: " + role;
        return false;
    }
    message.role = *parsed_role;

    return get_string(object, "api_key", message.api_key, error);
}

bool parse_accel(const std::string& line, AccelPacket& packet, std::string& error) {
    std::map<std::string, JsonValue> object;
    if (!parse_object(line, object, error)) {
        return false;
    }

    std::string type;
    if (!get_string(object, "type", type, error)) {
        return false;
    }
    if (type != "accel") {
        error = "expected accel message";
        return false;
    }

    return get_int(object, "version", packet.version, error) &&
           validate_version(packet.version, error) &&
           get_int64(object, "timestamp", packet.timestamp, error) &&
           get_double(object, "x", packet.x, error) &&
           get_double(object, "y", packet.y, error) &&
           get_double(object, "z", packet.z, error);
}

bool parse_module(const std::string& line, AccelModule& module, std::string& error) {
    std::map<std::string, JsonValue> object;
    if (!parse_object(line, object, error)) {
        return false;
    }

    std::string type;
    if (!get_string(object, "type", type, error)) {
        return false;
    }
    if (type != "module") {
        error = "expected module message";
        return false;
    }

    return get_int(object, "version", module.version, error) &&
           validate_version(module.version, error) &&
           get_int64(object, "timestamp", module.timestamp, error) &&
           get_double(object, "module", module.module, error);
}

int64_t unix_time_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
}

std::string with_newline(std::string line) {
    line.push_back('\n');
    return line;
}

} // namespace accel
