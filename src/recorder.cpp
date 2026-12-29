#include <profiler.hpp>
#include <fstream>
#include "config.hpp"
#include "event.hpp"
#include <algorithm>
#include <mpi.h>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace unitprof {
struct Frame {
    std::string block, name;
    double start;
};

class Recorder {
    std::ofstream out;
    std::vector<std::vector<Frame>> stacks;

    bool record(int rank, int tag, double time, std::string block, std::string name) {
        auto& stack = stacks[rank];
        auto write = [&](const char* event, const Frame& frame) {
            out << rank << ' ' << time << ' ' << event << ' ' << stack.size()
                << ' ' << std::quoted(frame.block) << ' ' << std::quoted(frame.name)
                << ' ' << time - frame.start << '\n';
        };
        if (tag == Start) {
            stack.push_back({block, name, time});
            write("start", stack.back());
            return true;
        }
        if (tag == Done && !stack.empty())
            throw ProfilingError("Unclosed operation on rank " + std::to_string(rank) + ": " + stack.back().name);
        // Locate the target before modifying the stack.
        size_t target = 0;
        if (tag == End) {
            auto it = std::find_if(stack.rbegin(), stack.rend(), [&](const Frame& f) {
                return name.empty() || f.name == name;
            });
            if (it == stack.rend()) {
                write("unmatched", {block, name, time});
                return false;
            }
            target = static_cast<size_t>(std::distance(it, stack.rend()) - 1);
        }
        while (stack.size() > target) {
            write("end", stack.back());
            stack.pop_back();
        }
        return true;
    }
public:
    Recorder(int workers, const std::string& path) : stacks(workers) {
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(path);
        out << "rank time_s event depth block operation duration_s\n" << std::setprecision(17);
    }

    void listen(MPI_Comm comm) {
        size_t remaining = stacks.size() - 1;
        while (remaining) {
            MPI_Status status;
            MPI_Probe(MPI_ANY_SOURCE, MPI_ANY_TAG, comm, &status);
            int count;
            MPI_Get_count(&status, MPI_CHAR, &count);
            std::string data(count, '\0');
            MPI_Recv(data.data(), count, MPI_CHAR, status.MPI_SOURCE, status.MPI_TAG,
                     comm, MPI_STATUS_IGNORE);
            std::istringstream input(data);
            double time;
            std::string block, name;
            if (!(input >> time >> std::quoted(block) >> std::quoted(name)))
                throw ProfilingError("Invalid profiling event");
            if (status.MPI_TAG != Start && status.MPI_TAG != End && status.MPI_TAG != Done)
                throw ProfilingError("Unknown event tag");
            int matched = record(status.MPI_SOURCE, status.MPI_TAG, time, block, name);
            if (status.MPI_TAG == End)
                MPI_Send(&matched, 1, MPI_INT, status.MPI_SOURCE, Reply, comm);
            if (status.MPI_TAG == Done) --remaining;
        }
        out.close();
    }
};
}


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
            unitprof::Recorder(size, config.output).listen(MPI_COMM_WORLD);
    } catch (const std::exception& e) {
        std::cerr << "UnitProfiler: " << e.what() << std::endl;
        MPI_Abort(MPI_COMM_WORLD, 1);
    }
    MPI_Finalize();
}
