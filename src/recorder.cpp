#include "recorder.hpp"
#include "profiler.hpp"

namespace unitprof {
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
    worker.allocated_memory(event);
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
