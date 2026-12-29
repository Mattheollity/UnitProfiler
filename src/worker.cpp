#include "worker.hpp"
#include "profiler.hpp"
#include <algorithm>
#include <limits>

namespace unitprof {
void Worker::start(const Event& event) {
    stack.push_back({event.block, event.name, event.time, total, total, next_id});
}

void Worker::end() {
    if (stack.empty()) throw ProfilingError("Cannot end operation on empty stack");
    stack.pop_back();
}

std::optional<std::size_t> Worker::find(const std::string& name) const {
    for (std::size_t i = stack.size(); i > 0; --i)
    if (name.empty() || stack[i - 1].name == name) return i - 1;

    return std::nullopt;
}

void Worker::allocate(const Event& event) {
    if (event.bytes > std::numeric_limits<std::size_t>::max() - total) throw ProfilingError("Allocation counter overflow");

    allocations[{event.block, event.name}].push_back({next_id++, event.bytes});
    total += event.bytes;

    for (auto& frame : stack)
    frame.peak = std::max(frame.peak, total);
}

void Worker::free(const Event& event) {
    auto it = allocations.find({event.block, event.name});
    if (it == allocations.end()) throw ProfilingError("Unknown allocation: " + event.name);

    total -= it->second.back().bytes;
    it->second.pop_back();

    if (it->second.empty()) allocations.erase(it);
}

void Worker::allocated_memory(Event& event) const {
    auto target = find(event.name);
    if (!target) throw ProfilingError("No active operation on rank " + std::to_string(event.rank) + ": " + event.name);

    const auto& frame = stack[*target];
    event.bytes = 0;

    for (const auto& entry : allocations)
    for (const auto& allocation : entry.second)
    if (allocation.id >= frame.first_allocation)
    event.bytes += allocation.bytes;
}
}
