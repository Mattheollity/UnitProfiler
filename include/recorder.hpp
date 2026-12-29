#pragma once
#include "profiler.hpp"
#include "config.hpp"
#include <algorithm>
#include <optional>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <mpi.h>
#include <sstream>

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

struct Worker {
    std::vector<Frame> stack;
    std::map<std::pair<std::string, std::string>, std::vector<Allocation>> allocations;
    std::size_t total = 0;
    std::size_t next_id = 0;

    void start(const Event& event);
    void end(const Event& event, const std::function<void(const Worker&)>& on_end);
    void allocate(const Event& event);
    void free(const Event& event);

    std::optional<std::size_t> find(const std::string& name) const;
    std::size_t allocated_memory(const Frame& frame) const;
};

class Trace {
    std::string path;
    std::ostringstream buffer;
    int limit;
    int lines = 0;

    void begin_row(const Event& event, const char* type, std::size_t depth);
    void end_row();

public:
    explicit Trace(const Config& config);
    void operation(const Event& event, const char* type, const Worker& worker);
    void observation(const Event& event, const char* type, std::size_t depth, std::size_t bytes = 0);
    void flush();
};

class Recorder {
    std::vector<Worker> workers;
    Trace trace;

    void record(const Event& event, MPI_Comm comm);
    void start(const Event& event);
    void end(const Event& event);
    void allocate(const Event& event);
    void free(const Event& event);
    void flag(const Event& event);
    void memcheck(const Event& event, MPI_Comm comm) const;

public:
    Recorder(int size, const Config& config);
    void listen(MPI_Comm comm);
};
}
