message(STATUS "Building stub of rack_mem")

add_library(memfabric_client SHARED rack_mem_stub.c)
target_compile_options(memfabric_client PRIVATE -g -std=c11)

add_library(ubsm_sdk SHARED ubshmem_stub.c)
target_compile_options(ubsm_sdk PRIVATE -g -std=c11)