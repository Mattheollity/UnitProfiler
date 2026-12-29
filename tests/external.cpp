#include <profiler.hpp>
#include <mpi.h>

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int errors = 0;
    {
        unitprof::Profiler p;
        p.alloc("base", 100);
        p.sop("external");
        p.alloc("x", 20);
        p.sop("inner");
        p.flag("inside inner");
        p.alloc("x", 5);
        p.memcheck("external");
        p.memcheck("inner");
        p.free("x");
        p.eop();
        p.memcheck("external");
        p.free("base");
        p.eop();
        p.free("x");
        try { p.sop(""); } catch (const unitprof::ProfilingError&) { ++errors; }
        try { p.alloc("bad\nname", 4); } catch (const unitprof::ProfilingError&) { ++errors; }
    }

    int finalized;
    MPI_Finalized(&finalized);
    if (finalized) return 1;
    MPI_Finalize();
    return errors == 2 ? 0 : 1;
}
