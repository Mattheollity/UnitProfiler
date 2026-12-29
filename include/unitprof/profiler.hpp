#pragma once
#include <mpi.h>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace unitprof {
class Profiler {
    Profiler() = default;
public:
    using Work = std::function<void(MPI_Comm, const Profiler&)>;
#ifndef UNITPROF_DISABLED
    static void run(const Work&, MPI_Comm parent = MPI_COMM_WORLD);
    Profiler block(std::string label) const;
    void sop(const std::string& name) const;
    void eop(const std::string& name = {}) const;
private:
    MPI_Comm events_ = MPI_COMM_NULL;
    int recorder_ = -1;
    std::vector<std::string> excluded_;
    std::string label_ = "global";
    void send(int tag, const std::string& name) const;
#else
    static void run(const Work& work, MPI_Comm parent = MPI_COMM_WORLD) {
        work(parent, Profiler{});
    }
    Profiler block(const std::string&) const { return {}; }
    void sop(const std::string&) const {}
    void eop(const std::string& = {}) const {}
#endif
};
}

#ifdef UNITPROF_DISABLED
#define UNITPROF_SOP(...) ((void)0)
#define UNITPROF_EOP(...) ((void)0)
#else
#define UNITPROF_SOP(p, name) (p).sop(name)
#define UNITPROF_EOP(...) UNITPROF_DETAIL_END(__VA_ARGS__, "", "")
#define UNITPROF_DETAIL_END(p, name, ...) (p).eop(name)
#endif
