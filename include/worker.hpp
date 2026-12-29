#pragma once
#include "event.hpp"
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace unitprof {
struct Worker {
    std::vector<Frame> stack;
    std::map<std::pair<std::string, std::string>, std::vector<Allocation>> allocations;
    std::size_t total = 0;
    std::size_t next_id = 0;

    void start(const Event& event);
    void end();
    void allocate(const Event& event);
    void free(const Event& event);

    std::optional<std::size_t> find(const std::string& name) const;
    void allocated_memory(Event& event) const;
};
}
