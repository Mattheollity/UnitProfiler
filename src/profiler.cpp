#include "profiler.hpp"
#include "config.hpp"
#include <algorithm>
#include <climits>
#include <iomanip>
#include <mpi.h>
#include <sstream>
#include <utility>

namespace unitprof {
namespace {
std::string field(const std::string& value) {
    if (value.empty() || value.find_first_of("\r\n") != std::string::npos) throw ProfilingError("Invalid profiling field");

    std::ostringstream text;
    text << std::quoted(value);
    return text.str();
}
}

Profiler::Profiler() {
    auto config = read_config();
    int initialized, finalized;
    MPI_Initialized(&initialized);
    MPI_Finalized(&finalized);

    if (finalized) throw ProfilingError("MPI already finalized");
    if (!initialized) MPI_Init(nullptr, nullptr);

    if (config.enabled)
    {
        int self, size;
        MPI_Comm_rank(MPI_COMM_WORLD, &self);
        MPI_Comm_size(MPI_COMM_WORLD, &size);

        if (config.parent >= size || self == config.parent)
        {
            if (!initialized) MPI_Finalize();
            throw ProfilingError("Invalid recorder rank: " + std::to_string(config.parent));
        }
    }

    config_.reset(new Config(std::move(config)), [initialized](const Config* settings) {
        if (settings->enabled) MPI_Send("DONE", 4, MPI_CHAR, settings->parent, 0, MPI_COMM_WORLD);
        delete settings;
        if (!initialized) MPI_Finalize();
    });
}

Profiler Profiler::block(std::string label) const {
    auto result = *this;
    result.label_ = label;
    return result;
}

bool Profiler::send(const std::string& message) const {
    const auto& excluded = config_->excluded;
    if (!config_->enabled) return false;
    if (std::find(excluded.begin(), excluded.end(), label_) != excluded.end()) return false;

    std::ostringstream text;
    text << std::setprecision(17) << MPI_Wtime() << ' ' << message;
    auto data = text.str();

    if (data.size() > INT_MAX) throw ProfilingError("Profiling event too large");
    MPI_Send(data.data(), static_cast<int>(data.size()), MPI_CHAR, config_->parent, 0, MPI_COMM_WORLD);
    return true;
}

void Profiler::sop(const std::string& name) const {
    send("SOP " + field(label_) + " " + field(name));
}

void Profiler::eop(const std::string& name) const {
    if (name.empty()) send("EOP " + field(label_));
    else send("EOP " + field(label_) + " " + field(name));
}

void Profiler::alloc(const std::string& variable, std::size_t size) const {
    send("ALLOC " + field(label_) + " " + field(variable) + " " + std::to_string(size));
}

void Profiler::free(const std::string& variable) const {
    send("FREE " + field(label_) + " " + field(variable));
}

void Profiler::flag(const std::string& message) const {
    send("FLAG " + field(label_) + " " + field(message));
}

std::size_t Profiler::memcheck(const std::string& operation) const {
    if (!send("MEMCHECK " + field(label_) + " " + field(operation))) return 0;

    unsigned long long reply[2];
    MPI_Recv(reply, 2, MPI_UNSIGNED_LONG_LONG, config_->parent, 1, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    if (!reply[0]) throw ProfilingError("No active operation: " + operation);

    return reply[1];
}
}
