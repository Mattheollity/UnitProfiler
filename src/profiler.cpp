#include "profiler.hpp"
#include "config.hpp"
#include <algorithm>
#include <climits>
#include <iomanip>
#include <mpi.h>
#include <sstream>
#include <utility>

namespace unitprof {

Profiler::Profiler() : config_(std::make_shared<const Config>(read_config())) {
    int initialized, finalized;
    MPI_Initialized(&initialized);
    MPI_Finalized(&finalized);

    if (finalized) throw ProfilingError("MPI already finalized");
    if (!initialized) MPI_Init(nullptr, nullptr);

    if (config_->enabled)
    {
        int self, size;
        MPI_Comm_rank(MPI_COMM_WORLD, &self);
        MPI_Comm_size(MPI_COMM_WORLD, &size);

        if (config_->parent >= size) throw ProfilingError("Invalid recorder rank: " + std::to_string(config_->parent));
    }
}

Profiler Profiler::block(std::string label) const {
    auto result = *this;
    result.label_ = std::move(label);
    return result;
}

void Profiler::send(const std::string& message) const {
    const auto& excluded = config_->excluded;
    if (!config_->enabled) return;
    if (std::find(excluded.begin(), excluded.end(), label_) != excluded.end()) return;

    if (message.size() > INT_MAX) throw ProfilingError("Profiling event too large");
    MPI_Send(message.data(), static_cast<int>(message.size()), MPI_CHAR, config_->parent, 0, MPI_COMM_WORLD);
}

void Profiler::sop(const std::string& name) const {
    send("SOP " + label_ + " " + name);
}

void Profiler::eop(const std::string& name) const {
    if (name.empty()) send("EOP " + label_);
    else send("EOP " + label_ + " " + name);
}

void Profiler::alloc(const std::string& variable, std::size_t size) const {
    send("ALLOC " + label_ + " " + variable + " " + std::to_string(size));
}

void Profiler::free(const std::string& variable) const {
    send("FREE " + label_ + " " + variable);
}
}
