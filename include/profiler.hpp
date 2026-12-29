#pragma once
#include <stdexcept>
#include <cstddef>
#include <memory>
#include <string>

namespace unitprof {
class ProfilingError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Config;

class Profiler {
public:
#ifndef UNITPROF_DISABLED
    Profiler();
    Profiler block(std::string label) const;
    void sop(const std::string& name) const;
    void eop(const std::string& name = {}) const;
    void alloc(const std::string& variable, std::size_t size) const;
    void free(const std::string& variable) const;
    void flag(const std::string& message) const;
    std::size_t memcheck(const std::string& operation) const;

private:
    bool send(const std::string& message) const;
    std::shared_ptr<const Config> config_;
    std::string label_ = "global";
#else
    Profiler() = default;
    Profiler block(const std::string&) const { return *this; }
    void alloc(const std::string&, std::size_t) const {}
    void free(const std::string&) const {}
    void flag(const std::string&) const {}
    std::size_t memcheck(const std::string&) const { return 0; }
    void sop(const std::string&) const {}
    void eop(const std::string& = {}) const {}
#endif
};
}

#ifdef UNITPROF_DISABLED
#define UNITPROF_FLAG(...) ((void)0)
#define UNITPROF_MEMCHECK(...) (std::size_t{0})
#define UNITPROF_ALLOC(...) ((void)0)
#define UNITPROF_FREE(...) ((void)0)
#define UNITPROF_SOP(...) ((void)0)
#define UNITPROF_EOP(...) ((void)0)
#else
#define UNITPROF_FLAG(p, message) (p).flag(message)
#define UNITPROF_MEMCHECK(p, operation) (p).memcheck(operation)
#define UNITPROF_ALLOC(p, variable, size) (p).alloc(variable, size)
#define UNITPROF_FREE(p, variable) (p).free(variable)
#define UNITPROF_SOP(p, name) (p).sop(name)
#define UNITPROF_EOP(...) UNITPROF_DETAIL_END(__VA_ARGS__, "", "")
#define UNITPROF_DETAIL_END(p, name, ...) (p).eop(name)
#endif
