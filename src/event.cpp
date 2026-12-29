#include "event.hpp"
#include "profiler.hpp"
#include <iomanip>
#include <sstream>

namespace unitprof {
Event Event::parse(int rank, const std::string& data) {
    std::istringstream input(data);
    Event event;
    event.rank = rank;

    input >> event.time >> event.type >> std::quoted(event.block);
    if (!input) throw ProfilingError("Invalid event: " + data);

    auto read_field = [&](const std::string& field) {
        input >> std::quoted(event.name);
        if (!input || event.name.empty()) throw ProfilingError("Missing " + field + ": " + data);
    };

    if (event.type == "SOP") read_field("operation name");
    else if (event.type == "EOP")
    {
        input >> std::ws;
        if (!input.eof()) read_field("operation name");
    }
    else if (event.type == "ALLOC")
    {
        read_field("variable name");

        input >> event.bytes;
        if (!input) throw ProfilingError("Missing size: " + data);
    }
    else if (event.type == "FREE") read_field("variable name");
    else if (event.type == "FLAG") read_field("message");
    else if (event.type == "MEMCHECK") read_field("operation name");
    else throw ProfilingError("Unknown event: " + event.type);

    std::string extra;
    if (input >> extra) throw ProfilingError("Unexpected field: " + data);

    return event;
}
}
