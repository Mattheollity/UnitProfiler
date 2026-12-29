#include "trace.hpp"
#include <fstream>
#include <iomanip>
#include <map>

namespace unitprof {
Trace::Trace(const Config& config) : path(config.output), limit(config.buffer_lines) {
    std::ofstream file;
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.open(path);
    file << "rank time_s event depth block operation duration_s bytes delta_bytes peak_bytes\n";
    file.close();
    buffer << std::setprecision(17);
}

void Trace::write(const Event& event, const Worker& worker) {
    static const std::map<std::string, std::string> types = {
        {"SOP", "start"}, {"EOP", "end"}, {"ALLOC", "alloc"}, {"FREE", "free"}, {"FLAG", "flag"}, {"MEMCHECK", "memcheck"}
    };

    buffer << event.rank << ' ' << event.time << ' ' << types.at(event.type) << ' ' << worker.stack.size() << ' ';

    if (event.type == "SOP" || event.type == "EOP")
    {
        const auto& frame = worker.stack.back();
        buffer << std::quoted(frame.block) << ' ' << std::quoted(frame.name)
               << ' ' << event.time - frame.start << " 0 ";

        if (worker.total < frame.baseline) buffer << '-' << frame.baseline - worker.total;
        else buffer << worker.total - frame.baseline;

        buffer << ' ' << frame.peak;
    }
    else buffer << std::quoted(event.block) << ' ' << std::quoted(event.name) << " 0 " << event.bytes << " 0 0";

    buffer << '\n';
    if (++lines >= limit) flush();
}

void Trace::flush() {
    if (!lines) return;

    std::ofstream file;
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.open(path, std::ios::app);
    file << buffer.str();
    file.close();

    buffer.str("");
    lines = 0;
}
}
