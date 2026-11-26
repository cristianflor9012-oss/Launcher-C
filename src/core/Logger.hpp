#pragma once

#include <chrono>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <string>

namespace mc {

enum class LogLevel { Info, Warn, Error, Debug };

class Logger {
public:
    static void log(LogLevel lvl, const std::string& msg) {
        static std::mutex mtx;
        std::lock_guard<std::mutex> lock(mtx);
        const char* tag = "[INFO] ";
        if (lvl == LogLevel::Warn) tag = "[WARN] ";
        else if (lvl == LogLevel::Error) tag = "[ERR ] ";
        else if (lvl == LogLevel::Debug) tag = "[DBG ] ";
        std::ostream& os = (lvl == LogLevel::Error) ? std::cerr : std::cout;
        os << tag << msg << '\n';
    }

    static void info(const std::string& m) { log(LogLevel::Info, m); }
    static void warn(const std::string& m) { log(LogLevel::Warn, m); }
    static void error(const std::string& m) { log(LogLevel::Error, m); }
    static void debug(const std::string& m) { log(LogLevel::Debug, m); }
};

} // namespace mc
