#include "config.hpp"
#include <profiler.hpp>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace unitprof {
Config read_config() {
    std::ifstream file(".unitprof");
    if (!file) throw ProfilingError("Cannot open .unitprof");

    Config config;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream input(line);
        std::string key;
        if (!(input >> key) || key.front() == '#') continue;

        if (key == "enabled") input >> std::boolalpha >> config.enabled;
        else if (key == "parent")
        {
            if (config.parent != -1)
            throw ProfilingError("Duplicate parent in .unitprof");

            if (!(input >> config.parent) || config.parent < 0)
            throw ProfilingError("Invalid rank in .unitprof: " + line);

        }
        else if (key == "buffer_lines")
        {
            if (!(input >> config.buffer_lines) || config.buffer_lines < 1) throw ProfilingError("Invalid buffer_lines");
        }
        else if (key == "output") input >> std::quoted(config.output);
        else if (key == "exclude") input >> std::quoted(config.excluded.emplace_back());
        else throw ProfilingError("Unknown .unitprof key: " + key);

        std::string extra;
        if (!input || input >> extra)
        throw ProfilingError("Invalid .unitprof line: " + line);
    }

    if (file.bad()) throw ProfilingError("Cannot read .unitprof");
    if (config.enabled && config.parent < 0) throw ProfilingError("Missing parent in .unitprof");
    if (config.enabled && config.output.empty()) throw ProfilingError("Empty output in .unitprof");
    return config;
}
}
