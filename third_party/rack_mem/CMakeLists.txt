message(STATUS "Building stub of rack_mem")

add_library(memfabric_client SHARED rack_mem_stub.c)
target_compile_options(memfabric_client PRIVATE -g -std=c11)