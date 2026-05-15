#include "common/config.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace accel {
namespace {

std::string trim(std::string value) {
    auto not_space = [](unsigned char ch) { return !std::isspace(ch); };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
    return value;
}

KeyValueConfig load_config(const std::string& path, bool required) {
    std::ifstream input(path);
    if (!input.is_open()) {
        if (required) {
            throw std::runtime_error("cannot open config file: " + path);
        }
        return {};
    }

    KeyValueConfig config;
    std::string line;
    int line_no = 0;

    while (std::getline(input, line)) {
        ++line_no;
        // Конфиг специально простой: key=value плюс комментарии через '#'.
        // Такой формат удобно править на устройстве без дополнительных утилит.
        const auto comment = line.find('#');
        if (comment != std::string::npos) {
            line = line.substr(0, comment);
        }

        line = trim(line);
        if (line.empty()) {
            continue;
        }

        const auto delimiter = line.find('=');
        if (delimiter == std::string::npos) {
            throw std::runtime_error(path + ":" + std::to_string(line_no) +
                                     ": expected key=value");
        }

        const std::string key = trim(line.substr(0, delimiter));
        const std::string value = trim(line.substr(delimiter + 1));
        if (key.empty()) {
            throw std::runtime_error(path + ":" + std::to_string(line_no) +
                                     ": empty key");
        }

        config.set_string(key, value);
    }

    return config;
}

template <typename T>
T parse_number(const std::string& value, const std::string& key, T (*parser)(const std::string&)) {
    try {
        return parser(value);
    } catch (const std::exception&) {
        throw std::runtime_error("invalid numeric value for '" + key + "': " + value);
    }
}

int parse_int_value(const std::string& value) {
    size_t consumed = 0;
    int result = std::stoi(value, &consumed);
    if (consumed != value.size()) {
        throw std::invalid_argument("trailing characters");
    }
    return result;
}

int64_t parse_int64_value(const std::string& value) {
    size_t consumed = 0;
    int64_t result = std::stoll(value, &consumed);
    if (consumed != value.size()) {
        throw std::invalid_argument("trailing characters");
    }
    return result;
}

double parse_double_value(const std::string& value) {
    size_t consumed = 0;
    double result = std::stod(value, &consumed);
    if (consumed != value.size()) {
        throw std::invalid_argument("trailing characters");
    }
    return result;
}

} // namespace

KeyValueConfig KeyValueConfig::load_if_exists(const std::string& path) {
    return load_config(path, false);
}

KeyValueConfig KeyValueConfig::load_required(const std::string& path) {
    return load_config(path, true);
}

bool KeyValueConfig::has(const std::string& key) const {
    return values_.find(key) != values_.end();
}

void KeyValueConfig::set_string(const std::string& key, const std::string& value) {
    values_[key] = value;
}

std::string KeyValueConfig::get_string(const std::string& key, const std::string& fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

int KeyValueConfig::get_int(const std::string& key, int fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    return parse_number<int>(it->second, key, parse_int_value);
}

int64_t KeyValueConfig::get_int64(const std::string& key, int64_t fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    return parse_number<int64_t>(it->second, key, parse_int64_value);
}

double KeyValueConfig::get_double(const std::string& key, double fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    return parse_number<double>(it->second, key, parse_double_value);
}

CliOptions CliOptions::parse(int argc, char** argv) {
    CliOptions result;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg.rfind("--", 0) != 0) {
            result.positionals_.push_back(arg);
            continue;
        }

        arg = arg.substr(2);
        const auto equals = arg.find('=');
        if (equals != std::string::npos) {
            result.options_[arg.substr(0, equals)] = arg.substr(equals + 1);
            continue;
        }

        if (i + 1 < argc) {
            const std::string next = argv[i + 1];
            if (next.rfind("--", 0) != 0) {
                result.options_[arg] = next;
                ++i;
                continue;
            }
        }

        result.options_[arg] = std::nullopt;
    }

    return result;
}

bool CliOptions::has(const std::string& key) const {
    return options_.find(key) != options_.end();
}

std::optional<std::string> CliOptions::value(const std::string& key) const {
    const auto it = options_.find(key);
    if (it == options_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::string choose_string(const CliOptions& cli,
                          const KeyValueConfig& config,
                          const std::string& key,
                          const std::string& fallback) {
    if (auto value = cli.value(key)) {
        return *value;
    }
    return config.get_string(key, fallback);
}

int choose_int(const CliOptions& cli,
               const KeyValueConfig& config,
               const std::string& key,
               int fallback) {
    if (auto value = cli.value(key)) {
        return parse_number<int>(*value, key, parse_int_value);
    }
    return config.get_int(key, fallback);
}

int64_t choose_int64(const CliOptions& cli,
                     const KeyValueConfig& config,
                     const std::string& key,
                     int64_t fallback) {
    if (auto value = cli.value(key)) {
        return parse_number<int64_t>(*value, key, parse_int64_value);
    }
    return config.get_int64(key, fallback);
}

double choose_double(const CliOptions& cli,
                     const KeyValueConfig& config,
                     const std::string& key,
                     double fallback) {
    if (auto value = cli.value(key)) {
        return parse_number<double>(*value, key, parse_double_value);
    }
    return config.get_double(key, fallback);
}

} // namespace accel
