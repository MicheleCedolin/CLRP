// wasm_stubs.cpp -- C++ exception entry points for the wasm32-wasi web build.
// zig's libc++abi for wasm32-wasi is built without exception support and the web engine has no unwinding, so a throw ends the run:
// it prints "ERROR: <what()>" (every exception the engine raises derives from std::exception) and aborts; the page reports the failed job.
// The one exception used for control flow, the scan deadline (ScanTimeout), is not thrown in this build (see scan_tick in src/clrp_core.hpp).
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <typeinfo>
extern "C" void* __cxa_allocate_exception(std::size_t size) noexcept {
    void* p = std::calloc(1, size);
    if (!p) std::abort();
    return p;
}
extern "C" [[noreturn]] void __cxa_throw(void* obj, std::type_info*, void (*)(void*)) {
    std::fprintf(stderr, "ERROR: %s\n", static_cast<std::exception*>(obj)->what());
    std::fflush(stderr);
    std::abort();
}
