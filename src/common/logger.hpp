#pragma once

#include <string>
#include <string_view>

namespace accel {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error
};

void log(LogLevel level, std::string_view component, const std::string& message);

} // namespace accel
