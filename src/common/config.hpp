#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace accel {

class KeyValueConfig {
public:
    static KeyValueConfig load_if_exists(const std::string& path);
    static KeyValueConfig load_required(const std::string& path);

    void set_string(const std::string& key, const std::string& value);

    bool has(const std::string& key) const;
    std::string get_string(const std::string& key, const std::string& fallback) const;
    int get_int(const std::string& key, int fallback) const;
    int64_t get_int64(const std::string& key, int64_t fallback) const;
    double get_double(const std::string& key, double fallback) const;

private:
    std::unordered_map<std::string, std::string> values_;
};

class CliOptions {
public:
    static CliOptions parse(int argc, char** argv);

    bool has(const std::string& key) const;
    std::optional<std::string> value(const std::string& key) const;
    const std::vector<std::string>& positionals() const { return positionals_; }

private:
    std::map<std::string, std::optional<std::string>> options_;
    std::vector<std::string> positionals_;
};

std::string choose_string(const CliOptions& cli,
                          const KeyValueConfig& config,
                          const std::string& key,
                          const std::string& fallback);

int choose_int(const CliOptions& cli,
               const KeyValueConfig& config,
               const std::string& key,
               int fallback);

int64_t choose_int64(const CliOptions& cli,
                     const KeyValueConfig& config,
                     const std::string& key,
                     int64_t fallback);

double choose_double(const CliOptions& cli,
                     const KeyValueConfig& config,
                     const std::string& key,
                     double fallback);

} // namespace accel
