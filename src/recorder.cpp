#include "recorder.hpp"

namespace unitprof {
Event Event::parse(int rank, const std::string& data) {
    std::istringstream input(data);
    Event event;
    event.rank = rank;

    input >> event.time >> event.type >> std::quoted(event.block);
    if (!input) throw ProfilingError("Invalid event: " + data);

    auto read_field = [&](const std::string& field) {
        input >> std::quoted(event.name);
        if (!input || event.name.empty()) throw ProfilingError("Missing " + field + ": " + data);
    };

    if (event.type == "SOP") read_field("operation name");
    else if (event.type == "EOP")
    {
        input >> std::ws;
        if (!input.eof()) read_field("operation name");
    }
    else if (event.type == "ALLOC")
    {
        read_field("variable name");

        input >> event.bytes;
        if (!input) throw ProfilingError("Missing size: " + data);
    }
    else if (event.type == "FREE") read_field("variable name");
    else if (event.type == "FLAG") read_field("message");
    else if (event.type == "MEMCHECK") read_field("operation name");
    else throw ProfilingError("Unknown event: " + event.type);

    std::string extra;
    if (input >> extra) throw ProfilingError("Unexpected field: " + data);

    return event;
}

void Worker::start(const Event& event) {
    stack.push_back({event.block, event.name, event.time, total, total, next_id});
}

void Worker::end() {
    if (stack.empty()) throw ProfilingError("Cannot end operation on empty stack");
    stack.pop_back();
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

void Trace::write(const Event& event, const Worker& worker) {
    static const std::map<std::string, std::string> types = {
        {"SOP", "start"}, {"EOP", "end"}, {"ALLOC", "alloc"}, {"FREE", "free"}, {"FLAG", "flag"}, {"MEMCHECK", "memcheck"}
    };

    buffer << event.rank << ' ' << event.time << ' ' << types.at(event.type) << ' ' << worker.stack.size() << ' ';

    if (event.type == "SOP" || event.type == "EOP")
    {
        const auto& frame = worker.stack.back();
        buffer << std::quoted(frame.block) << ' ' << std::quoted(frame.name)
               << ' ' << event.time - frame.start << " 0 ";

        if (worker.total < frame.baseline) buffer << '-' << frame.baseline - worker.total;
        else buffer << worker.total - frame.baseline;

        buffer << ' ' << frame.peak;
    }
    else buffer << std::quoted(event.block) << ' ' << std::quoted(event.name) << " 0 " << event.bytes << " 0 0";

    buffer << '\n';
    if (++lines >= limit) flush();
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

void Recorder::record(Event event) {
    if (event.type == "SOP") start(event);
    else if (event.type == "EOP") end(event);
    else if (event.type == "ALLOC") allocate(event);
    else if (event.type == "FREE") free(event);
    else if (event.type == "FLAG") flag(event);
    else if (event.type == "MEMCHECK") memcheck(event);
    else throw ProfilingError("Unknown event: " + event.type);
}

void Recorder::start(const Event& event) {
    auto& worker = workers[event.rank];
    worker.start(event);
    trace.write(event, worker);
}

void Recorder::end(const Event& event) {
    auto& worker = workers[event.rank];
    auto index = worker.find(event.name);

    if (!index) throw ProfilingError("Unmatched EOP on rank " + std::to_string(event.rank) + ": " + event.name);

    const auto remaining_depth = index.value();
    while (worker.stack.size() > remaining_depth) {
        trace.write(event, worker);
        worker.end();
    }
}

void Recorder::allocate(const Event& event) {
    auto& worker = workers[event.rank];
    worker.allocate(event);
    trace.write(event, worker);
}

void Recorder::free(Event& event) {
    auto& worker = workers[event.rank];
    const auto before = worker.total;
    worker.free(event);
    event.bytes = before - worker.total;
    trace.write(event, worker);
}

void Recorder::flag(const Event& event) {
    trace.write(event, workers[event.rank]);
}

void Recorder::memcheck(Event& event) {
    const auto& worker = workers[event.rank];
    auto target = worker.find(event.name);
    if (!target) throw ProfilingError("No active operation on rank " + std::to_string(event.rank) + ": " + event.name);

    event.bytes = worker.allocated_memory(worker.stack[*target]);
    trace.write(event, worker);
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
        else record(Event::parse(rank, data));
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
