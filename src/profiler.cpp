#include "config.hpp"
#include "event.hpp"
#include <profiler.hpp>
#include <algorithm>
#include <climits>
#include <utility>
#include <mpi.h>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace unitprof {
struct Profiler::Session {
    Config config;
    bool owns_mpi = false;

    Session() : config(read_config()) {
        int initialized, finalized;
        MPI_Initialized(&initialized);
        MPI_Finalized(&finalized);
        if (finalized) throw ProfilingError("MPI already finalized");
        if (!initialized) {
            MPI_Init(nullptr, nullptr);
            owns_mpi = true;
        }
        if (!config.enabled) return;
        int self, size;
        MPI_Comm_rank(MPI_COMM_WORLD, &self);
        MPI_Comm_size(MPI_COMM_WORLD, &size);
        if (config.parent >= size || config.parent == self) {
            if (owns_mpi) MPI_Finalize();
            throw ProfilingError("Invalid recorder rank for worker " + std::to_string(self)
                                 + ": " + std::to_string(config.parent));
        }
    }

    void send(int tag, const std::string& label, const std::string& name) const;

    ~Session() {
        if (config.enabled) send(Done, {}, {});
        if (owns_mpi) MPI_Finalize();
    }
};

Profiler::Profiler() : session_(std::make_shared<Session>()) {}

Profiler Profiler::block(std::string label) const {
    auto result = *this;
    result.label_ = std::move(label);
    return result;
}

void Profiler::Session::send(int tag, const std::string& label, const std::string& name) const {
    const auto& excluded = config.excluded;
    if (!config.enabled) return;
    if (tag != Done && std::find(excluded.begin(), excluded.end(), label) != excluded.end())
        return;
    if (tag == Start && name.empty()) throw ProfilingError("Empty operation name");
    if (label.find_first_of("\r\n") != std::string::npos ||
        name.find_first_of("\r\n") != std::string::npos)
        throw ProfilingError("Multiline profiling label");
    std::ostringstream message;
    message << std::setprecision(17) << MPI_Wtime() << ' ' << std::quoted(label)
            << ' ' << std::quoted(name);
    auto data = message.str();
    if (data.size() > INT_MAX) throw ProfilingError("Profiling event too large");
    MPI_Send(data.data(), static_cast<int>(data.size()), MPI_CHAR, config.parent, tag, MPI_COMM_WORLD);
    if (tag == End) {
        int matched;
        MPI_Recv(&matched, 1, MPI_INT, config.parent, Reply, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
        if (!matched) throw ProfilingError(name.empty() ? "eop on empty stack"
                                                       : "No active operation: " + name);
    }
}

void Profiler::sop(const std::string& name) const { session_->send(Start, label_, name); }
void Profiler::eop(const std::string& name) const { session_->send(End, label_, name); }

}
