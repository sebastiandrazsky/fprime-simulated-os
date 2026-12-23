/* Stand-in for the WebAssembly interpreter, so that the test needs no Rust: an engine can be created and destroyed, and
   every call that needs a module fails. The functions that ignore their arguments are declared without them. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct options {
    bool allow_memory_grow;
    uint32_t max_backpatch_iterations;
    size_t max_code_pages;
};
static char engine, allocator;

int spacewasm_host_new(size_t length, size_t* host) {
    (void)length;
    host[0] = host[1] = host[2] = 0;
    return 0;
}
int spacewasm_add_host_module(void* host, const char* name, size_t functions, size_t globals, uint32_t* index) {
    (void)host, (void)name, (void)functions, (void)globals;
    *index = 0;
    return 0;
}
int spacewasm_new(void* host, size_t stack, size_t modules, struct options options, void** created) {
    (void)host, (void)stack, (void)modules, (void)options;
    *created = &engine;
    return 0;
}
void* spacewasm_allocator_new(void) {
    return &allocator;
}

#define RETURNS(NAME, STATUS)    \
    int spacewasm_##NAME(void) { \
        return STATUS;           \
    }
RETURNS(add_host_function, 0)
RETURNS(allocator_destroy, 0)
RETURNS(destroy, 0)
RETURNS(fprime_acquire_global_allocator, 0)
RETURNS(fprime_deregister_global_allocator, 0)
RETURNS(fprime_register_global_allocator, 0)
RETURNS(fprime_release_global_allocator, 0)
RETURNS(host_destroy, 0)
RETURNS(reset, 0)
RETURNS(run, 3) /* SPACEWASM_RUN_TRAP */
/* SPACEWASM_ERR_ALLOC_FAILED */
RETURNS(backtrace, 16)
RETURNS(check_func_signature, 16)
RETURNS(find_export_func, 16)
RETURNS(find_global, 16)
RETURNS(find_module, 16)
RETURNS(get_global, 16)
RETURNS(get_result, 16)
RETURNS(invoke, 16)
RETURNS(load_module, 16)
RETURNS(mem_read, 16)
RETURNS(mem_write, 16)
RETURNS(module_start, 16)
RETURNS(resume, 16)
RETURNS(resume_value, 16)
RETURNS(set_global, 16)
