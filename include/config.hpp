#pragma once
#include <string>
#include <vector>

namespace unitprof {
struct Config {
    int parent = -1;
    bool enabled = true;
    std::string output = "trace.log";
    std::vector<std::string> excluded;
};

Config read_config();
}
