#include <profiler.hpp>
#include "config.hpp"
#include <fstream>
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

    void record(int rank, const std::string& data, double time) {
        auto& stack = stacks[rank];
        std::istringstream input(data);
        std::string event, block, name, extra;
        std::size_t bytes = 0;

        if (!(input >> event >> std::quoted(block))) throw ProfilingError("Invalid event: " + data);
        if (event != "EOP" || !(input >> std::ws).eof())
        {
            if (!(input >> std::quoted(name))) throw ProfilingError("Missing name: " + data);
        }

        if (event == "ALLOC" && !(input >> bytes)) throw ProfilingError("Missing size: " + data);
        if (input >> extra) throw ProfilingError("Unexpected field: " + data);

        auto write = [&](const char* type, const Frame& frame) {
            out << rank << ' ' << time << ' ' << type << ' ' << stack.size()
                << ' ' << std::quoted(frame.block) << ' ' << std::quoted(frame.name)
                << ' ' << time - frame.start << ' ' << bytes << '\n';
        };

        if (event == "ALLOC") write("alloc", {block, name, time});
        else if (event == "FREE") write("free", {block, name, time});
        else if (event == "SOP")
        {
            stack.push_back({block, name, time});
            write("start", stack.back());
        }
        else if (event == "EOP")
        {
            auto it = std::find_if(stack.rbegin(), stack.rend(), [&](const Frame& f) {
                return name.empty() || f.name == name;
            });

            if (it == stack.rend()) throw ProfilingError("Unmatched EOP on rank " + std::to_string(rank) + ": " + data);

            auto target = static_cast<size_t>(std::distance(it, stack.rend()) - 1);
            while (stack.size() > target) {
                write("end", stack.back());
                stack.pop_back();
            }
        }
        else throw ProfilingError("Unknown event: " + event);
    }
public:
    Recorder(int workers, const std::string& path) : stacks(workers) {
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(path);
        out << "rank time_s event depth block operation duration_s bytes\n" << std::setprecision(17);
    }

    void listen(MPI_Comm comm) {
        size_t remaining = stacks.size() - 1;
        while (remaining) {
            MPI_Status status;
            MPI_Probe(MPI_ANY_SOURCE, 0, comm, &status);
            int count;
            MPI_Get_count(&status, MPI_CHAR, &count);
            std::string data(count, '\0');
            MPI_Recv(data.data(), count, MPI_CHAR, status.MPI_SOURCE, status.MPI_TAG,
                     comm, MPI_STATUS_IGNORE);
            int rank = status.MPI_SOURCE;
            if (data == "DONE")
            {
                if (!stacks[rank].empty()) throw ProfilingError("Unclosed operation on rank " + std::to_string(rank));
                --remaining;
            }
            else record(rank, data, MPI_Wtime());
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
