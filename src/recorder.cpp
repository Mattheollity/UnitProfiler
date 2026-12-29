#include "recorder.hpp"

namespace unitprof {
Event Event::parse(int rank, const std::string& data) {
    std::istringstream input(data);
    Event event;
    event.rank = rank;

    if (!(input >> event.time >> event.type >> std::quoted(event.block))) throw ProfilingError("Invalid event: " + data);

    bool unnamed = event.type == "EOP" && (input >> std::ws).eof();
    if (!unnamed && !(input >> std::quoted(event.name))) throw ProfilingError("Missing name: " + data);
    if (event.type == "ALLOC" && !(input >> event.bytes)) throw ProfilingError("Missing size: " + data);

    std::string extra;
    if (input >> extra) throw ProfilingError("Unexpected field: " + data);

    return event;
}

void Worker::start(const Event& event) {
    stack.push_back({event.block, event.name, event.time, total, total, next_id});
}

void Worker::end(const Event& event, const std::function<void(const Worker&)>& on_end) {
    auto target = find(event.name);
    if (!target) throw ProfilingError("Unmatched EOP on rank " + std::to_string(event.rank) + ": " + event.name);

    while (stack.size() > *target) {
        on_end(*this);
        stack.pop_back();
    }
}

std::optional<std::size_t> Worker::find(const std::string& name) const {
    for (std::size_t i = stack.size(); i > 0; --i)
    if (name.empty() || stack[i - 1].name == name) return i - 1;

    return std::nullopt;
}

void Worker::allocate(const Event& event) {
    if (event.bytes > std::numeric_limits<std::size_t>::max() - total) throw ProfilingError("Allocation counter overflow");

    allocations[{event.block, event.name}].push_back({next_id++, event.bytes});
    total += event.bytes;

    for (auto& frame : stack)
    frame.peak = std::max(frame.peak, total);
}

void Worker::free(const Event& event) {
    auto it = allocations.find({event.block, event.name});
    if (it == allocations.end()) throw ProfilingError("Unknown allocation: " + event.name);

    total -= it->second.back().bytes;
    it->second.pop_back();

    if (it->second.empty()) allocations.erase(it);
}

std::size_t Worker::allocated_memory(const Frame& frame) const {
    std::size_t result = 0;
    for (const auto& entry : allocations)
    for (const auto& allocation : entry.second)
    if (allocation.id >= frame.first_allocation)
    result += allocation.bytes;

    return result;
}

Trace::Trace(const Config& config) : path(config.output), limit(config.buffer_lines) {
    std::ofstream file;
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.open(path);
    file << "rank time_s event depth block operation duration_s bytes delta_bytes peak_bytes\n";
    file.close();
    buffer << std::setprecision(17);
}

void Trace::begin_row(const Event& event, const char* type, std::size_t depth) {
    buffer << event.rank << ' ' << event.time << ' ' << type << ' ' << depth << ' ';
}

void Trace::end_row() {
    buffer << '\n';
    if (++lines >= limit) flush();
}

void Trace::operation(const Event& event, const char* type, const Worker& worker) {
    const auto& frame = worker.stack.back();
    begin_row(event, type, worker.stack.size());
    buffer << std::quoted(frame.block) << ' ' << std::quoted(frame.name)
           << ' ' << event.time - frame.start << " 0 ";

    if (worker.total < frame.baseline) buffer << '-' << frame.baseline - worker.total;
    else buffer << worker.total - frame.baseline;

    buffer << ' ' << frame.peak;
    end_row();
}

void Trace::observation(const Event& event, const char* type, std::size_t depth, std::size_t bytes) {
    begin_row(event, type, depth);
    buffer << std::quoted(event.block) << ' ' << std::quoted(event.name) << " 0 " << bytes << " 0 0";
    end_row();
}

void Trace::flush() {
    if (!lines) return;

    std::ofstream file;
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.open(path, std::ios::app);
    file << buffer.str();
    file.close();

    buffer.str("");
    lines = 0;
}

Recorder::Recorder(int size, const Config& config) : workers(size), trace(config) {}

void Recorder::record(const Event& event, MPI_Comm comm) {
    if (event.type == "SOP") start(event);
    else if (event.type == "EOP") end(event);
    else if (event.type == "ALLOC") allocate(event);
    else if (event.type == "FREE") free(event);
    else if (event.type == "FLAG") flag(event);
    else if (event.type == "MEMCHECK") memcheck(event, comm);
    else throw ProfilingError("Unknown event: " + event.type);
}

void Recorder::start(const Event& event) {
    auto& worker = workers[event.rank];
    worker.start(event);
    trace.operation(event, "start", worker);
}

void Recorder::end(const Event& event) {
    workers[event.rank].end(event, [&](const Worker& worker) {
        trace.operation(event, "end", worker);
    });
}

void Recorder::allocate(const Event& event) {
    auto& worker = workers[event.rank];
    worker.allocate(event);
    trace.observation(event, "alloc", worker.stack.size(), event.bytes);
}

void Recorder::free(const Event& event) {
    auto& worker = workers[event.rank];
    const auto before = worker.total;
    worker.free(event);
    trace.observation(event, "free", worker.stack.size(), before - worker.total);
}

void Recorder::flag(const Event& event) {
    trace.observation(event, "flag", workers[event.rank].stack.size());
}

void Recorder::memcheck(const Event& event, MPI_Comm comm) const {
    const auto& worker = workers[event.rank];
    auto target = worker.find(event.name);
    auto bytes = target ? worker.allocated_memory(worker.stack[*target]) : 0;

    unsigned long long reply[] = {target.has_value(), bytes};
    MPI_Send(reply, 2, MPI_UNSIGNED_LONG_LONG, event.rank, 1, comm);
}

void Recorder::listen(MPI_Comm comm) {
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
        else record(Event::parse(rank, data), comm);
    }
    trace.flush();
}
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
