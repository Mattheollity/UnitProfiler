#pragma once
#include <stdexcept>
#include <memory>
#include <string>

namespace unitprof {
class ProfilingError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Profiler {
public:
#ifndef UNITPROF_DISABLED
    Profiler();
    Profiler block(std::string label) const;
    void sop(const std::string& name) const;
    void eop(const std::string& name = {}) const;
private:
    struct Session;
    std::shared_ptr<Session> session_;
    std::string label_ = "global";
#else
    Profiler() = default;
    Profiler block(const std::string&) const { return *this; }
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
