#pragma once
#include <string>
#include <vector>

namespace unitprof {
struct Config {
    int parent = -1;
    bool enabled = true;
    int buffer_lines = 1024;
    std::string output = "trace.log";
    std::vector<std::string> excluded;
};

Config read_config();
}
