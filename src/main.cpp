#include "recorder.hpp"
#include "profiler.hpp"
#include <iostream>

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    try {
        auto config = unitprof::read_config();
        int size, rank;
        MPI_Comm_rank(MPI_COMM_WORLD, &rank);
        MPI_Comm_size(MPI_COMM_WORLD, &size);
        if (config.enabled && (rank != config.parent || size < 2))
            throw unitprof::ProfilingError("Recorder rank " + std::to_string(rank)
                + " does not match parent or no workers are present");
        if (config.enabled)
            unitprof::Recorder(size, config).listen(MPI_COMM_WORLD);
    } catch (const std::exception& e) {
        std::cerr << "UnitProfiler: " << e.what() << std::endl;
        MPI_Abort(MPI_COMM_WORLD, 1);
    }
    MPI_Finalize();
}
