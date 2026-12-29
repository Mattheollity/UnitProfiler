#include <unitprof/profiler.hpp>
#include <algorithm>
#include <climits>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace unitprof {
namespace {
enum Event { Start = 1, End, Done };

struct Config {
    bool enabled = true;
    std::string output = "trace.log";
    std::vector<std::string> excluded;

    void parse(std::istream& input) {
        for (std::string line; std::getline(input, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line.front() == '#') continue;
            if (line == "enabled=true") enabled = true;
            else if (line == "enabled=false") enabled = false;
            else if (line.rfind("output=", 0) == 0) output = line.substr(7);
            else if (line.rfind("exclude=", 0) == 0) excluded.push_back(line.substr(8));
            else throw std::runtime_error("Invalid .unitprof line: " + line);
        }
    }
};

struct Frame {
    std::string block, name;
    double start;
};

class Recorder {
    std::ofstream out;
    std::vector<std::vector<Frame>> stacks;

    void record(int rank, int tag, double time, std::string block, std::string name) {
        auto& stack = stacks[rank];
        auto write = [&](const char* event, const Frame& frame) {
            out << rank << ' ' << time << ' ' << event << ' ' << stack.size()
                << ' ' << std::quoted(frame.block) << ' ' << std::quoted(frame.name)
                << ' ' << time - frame.start << '\n';
        };
        if (tag == Start) {
            stack.push_back({block, name, time});
            write("start", stack.back());
            return;
        }
        // Locate the target before modifying the stack.
        size_t target = 0;
        if (tag == End) {
            auto it = std::find_if(stack.rbegin(), stack.rend(), [&](const Frame& f) {
                return name.empty() || f.name == name;
            });
            if (it == stack.rend()) {
                write("unmatched", {block, name, time});
                return;
            }
            target = static_cast<size_t>(std::distance(it, stack.rend()) - 1);
        }
        while (stack.size() > target) {
            write(tag == Done ? "unfinished" : "end", stack.back());
            stack.pop_back();
        }
    }
public:
    Recorder(int workers, const std::string& path) : stacks(workers) {
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(path);
        out << "rank time_s event depth block operation duration_s\n" << std::setprecision(17);
    }

    void listen(MPI_Comm comm) {
        size_t remaining = stacks.size();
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
                throw std::runtime_error("Invalid profiling event");
            record(status.MPI_SOURCE, status.MPI_TAG, time, block, name);
            if (status.MPI_TAG == Done) --remaining;
        }
        out.close();
    }
};
}

Profiler Profiler::block(std::string label) const {
    auto result = *this;
    result.label_ = std::move(label);
    return result;
}

void Profiler::send(int tag, const std::string& name) const {
    if (events_ == MPI_COMM_NULL) return;
    if (tag != Done && std::find(excluded_.begin(), excluded_.end(), label_) != excluded_.end())
        return;
    if (label_.find_first_of("\r\n") != std::string::npos ||
        name.find_first_of("\r\n") != std::string::npos)
        throw std::invalid_argument("Multiline profiling label");
    std::ostringstream message;
    message << std::setprecision(17) << MPI_Wtime() << ' ' << std::quoted(label_)
            << ' ' << std::quoted(name);
    auto data = message.str();
    if (data.size() > INT_MAX) throw std::length_error("Profiling event too large");
    MPI_Send(data.data(), static_cast<int>(data.size()), MPI_CHAR, recorder_, tag, events_);
}

void Profiler::sop(const std::string& name) const { send(Start, name); }
void Profiler::eop(const std::string& name) const { send(End, name); }

void Profiler::run(const Work& work, MPI_Comm parent) {
    int rank, size;
    MPI_Comm_rank(parent, &rank);
    MPI_Comm_size(parent, &size);
    const int last = size - 1;
    try {
        std::string data;
        if (rank == last) {
            std::ifstream file(".unitprof");
            if (!file) throw std::runtime_error("Cannot open .unitprof");
            data.assign(std::istreambuf_iterator<char>(file), {});
            if (data.size() > INT_MAX) throw std::length_error(".unitprof too large");
        }
        int count = static_cast<int>(data.size());
        MPI_Bcast(&count, 1, MPI_INT, last, parent);
        data.resize(count);
        MPI_Bcast(data.data(), count, MPI_CHAR, last, parent);
        Config config;
        std::istringstream input(data);
        config.parse(input);
        Profiler p;
        if (!config.enabled) {
            work(parent, p);
            return;
        }
        if (size < 2) throw std::runtime_error("Profiling requires at least two MPI ranks");
        MPI_Comm workers;
        MPI_Comm_split(parent, rank == last ? MPI_UNDEFINED : 0, rank, &workers);
        MPI_Comm_dup(parent, &p.events_);
        if (rank == last) {
            Recorder(last, config.output).listen(p.events_);
        } else {
            p.recorder_ = last;
            p.excluded_ = std::move(config.excluded);
            work(workers, p);
            p.send(Done, {});
            MPI_Comm_free(&workers);
        }
        MPI_Barrier(p.events_);
        MPI_Comm_free(&p.events_);
    } catch (const std::exception& error) {
        std::cerr << "UnitProfiler rank " << rank << ": " << error.what() << std::endl;
        MPI_Abort(parent, 1);
    } catch (...) {
        MPI_Abort(parent, 1);
    }
}
}
