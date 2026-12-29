#include "profiler.hpp"
#include "config.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <mpi.h>
#include <sstream>

namespace unitprof {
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

    std::size_t live(const Frame& frame) const {
        std::size_t result = 0;
        for (const auto& entry : allocations)
        for (const auto& allocation : entry.second)
        if (allocation.id >= frame.first_allocation)
        result += allocation.bytes;

        return result;
    }
};

class Recorder {
    std::vector<Worker> workers;
    std::string path;
    std::ostringstream buffer;
    int limit;
    int lines = 0;

    void flush() {
        if (!lines) return;

        std::ofstream file;
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.open(path, std::ios::app);
        file << buffer.str();
        file.close();

        buffer.str("");
        lines = 0;
    }

    void record(int rank, const std::string& data, MPI_Comm comm) {
        auto& worker = workers[rank];
        auto& stack = worker.stack;
        std::istringstream input(data);
        std::string event, block, name, extra;
        double time;
        std::size_t bytes = 0;

        if (!(input >> time >> event >> std::quoted(block))) throw ProfilingError("Invalid event: " + data);
        if (event != "EOP" || !(input >> std::ws).eof())
        {
            if (!(input >> std::quoted(name))) throw ProfilingError("Missing name: " + data);
        }

        if (event == "ALLOC" && !(input >> bytes)) throw ProfilingError("Missing size: " + data);
        if (input >> extra) throw ProfilingError("Unexpected field: " + data);

        auto write = [&](const char* type, const Frame& frame) {
            buffer << rank << ' ' << time << ' ' << type << ' ' << stack.size()
                   << ' ' << std::quoted(frame.block) << ' ' << std::quoted(frame.name)
                   << ' ' << time - frame.start << ' ' << bytes << ' ';

            if (worker.total < frame.baseline) buffer << '-' << frame.baseline - worker.total;
            else buffer << worker.total - frame.baseline;

            buffer << ' ' << frame.peak << '\n';
            if (++lines >= limit) flush();
        };

        if (event == "SOP")
        {
            stack.push_back({block, name, time, worker.total, worker.total, worker.next_id});
            write("start", stack.back());
        }
        else if (event == "EOP" || event == "MEMCHECK")
        {
            auto it = std::find_if(stack.rbegin(), stack.rend(), [&](const Frame& f) {
                return name.empty() || f.name == name;
            });

            if (event == "MEMCHECK")
            {
                bool found = it != stack.rend();
                unsigned long long reply[] = {found, found ? worker.live(*it) : 0};
                MPI_Send(reply, 2, MPI_UNSIGNED_LONG_LONG, rank, 1, comm);
                return;
            }

            if (it == stack.rend()) throw ProfilingError("Unmatched EOP on rank " + std::to_string(rank) + ": " + data);

            auto target = static_cast<std::size_t>(std::distance(it, stack.rend()) - 1);
            while (stack.size() > target) {
                write("end", stack.back());
                stack.pop_back();
            }
        }
        else if (event == "ALLOC")
        {
            if (bytes > std::numeric_limits<std::size_t>::max() - worker.total) throw ProfilingError("Allocation counter overflow");

            worker.allocations[{block, name}].push_back({worker.next_id++, bytes});
            worker.total += bytes;
            for (auto& frame : stack) {
                frame.peak = std::max(frame.peak, worker.total);
            }

            write("alloc", {block, name, time, worker.total, 0, 0});
        }
        else if (event == "FREE")
        {
            auto it = worker.allocations.find({block, name});
            if (it == worker.allocations.end()) throw ProfilingError("Unknown allocation: " + name);

            bytes = it->second.back().bytes;
            worker.total -= bytes;
            it->second.pop_back();
            if (it->second.empty()) worker.allocations.erase(it);

            write("free", {block, name, time, worker.total, 0, 0});
        }
        else if (event == "FLAG") write("flag", {block, name, time, worker.total, 0, 0});
        else throw ProfilingError("Unknown event: " + event);
    }

public:
    Recorder(int size, const Config& config) : workers(size), path(config.output), limit(config.buffer_lines) {
        std::ofstream file;
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.open(path);
        file << "rank time_s event depth block operation duration_s bytes delta_bytes peak_bytes\n";
        file.close();
        buffer << std::setprecision(17);
    }

    void listen(MPI_Comm comm) {
        std::size_t remaining = workers.size() - 1;
        while (remaining) {
            MPI_Status status;
            MPI_Probe(MPI_ANY_SOURCE, 0, comm, &status);
            int count;
            MPI_Get_count(&status, MPI_CHAR, &count);
            std::string data(count, '\0');
            int rank = status.MPI_SOURCE;
            MPI_Recv(data.data(), count, MPI_CHAR, rank, 0, comm, MPI_STATUS_IGNORE);

            if (data == "DONE")
            {
                if (!workers[rank].stack.empty()) throw ProfilingError("Unclosed operation on rank " + std::to_string(rank));
                --remaining;
            }
            else record(rank, data, comm);
        }
        flush();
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
            unitprof::Recorder(size, config).listen(MPI_COMM_WORLD);
    } catch (const std::exception& e) {
        std::cerr << "UnitProfiler: " << e.what() << std::endl;
        MPI_Abort(MPI_COMM_WORLD, 1);
    }
    MPI_Finalize();
}
