#pragma once
#include "config.hpp"
#include "worker.hpp"
#include <sstream>

namespace unitprof {
class Trace {
    std::string path;
    std::ostringstream buffer;
    int limit;
    int lines = 0;

public:
    explicit Trace(const Config& config);
    void write(const Event& event, const Worker& worker);
    void flush();
};
}
