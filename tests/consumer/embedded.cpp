#include <profiler.hpp>
#include <recorder.hpp>

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);

    int rank, size;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);
    auto config = unitprof::read_config();

    if (config.enabled && rank == config.parent)
    {
        unitprof::Recorder recorder(size, config);
        recorder.listen(MPI_COMM_WORLD);
    }
    else
    {
        unitprof::Profiler profiler;
        profiler.sop("embedded");
        profiler.eop();
    }

    MPI_Finalize();
}
