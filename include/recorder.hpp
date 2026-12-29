#pragma once
#include "trace.hpp"
#include <mpi.h>
#include <vector>

namespace unitprof {
class Recorder {
    std::vector<Worker> workers;
    Trace trace;

    void record(Event event);
    void start(const Event& event);
    void end(const Event& event);
    void allocate(const Event& event);
    void free(Event& event);
    void flag(const Event& event);
    void memcheck(Event& event);

public:
    Recorder(int size, const Config& config);
    void listen(MPI_Comm comm);
};
}
