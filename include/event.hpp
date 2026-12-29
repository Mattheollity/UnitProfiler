#pragma once
#include <cstddef>
#include <string>

namespace unitprof {
struct Event {
    int rank;
    double time;
    std::string type, block, name;
    std::size_t bytes = 0;

    static Event parse(int rank, const std::string& data);
};

struct Frame {
    std::string block, name;
    double start;
    std::size_t baseline, peak, first_allocation;
};

struct Allocation {
    std::size_t id, bytes;
};
}
