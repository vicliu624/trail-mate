#include <cstddef>
#include <cstdlib>

// Explicit no-fault host heap port; complete PN allocation sweeps are separate.
void* heap_caps_malloc(std::size_t size, unsigned) { return std::malloc(size); }
void heap_caps_free(void* pointer) { std::free(pointer); }
