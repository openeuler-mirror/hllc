message(STATUS "Building stub of ubsm_sdk")

# RackMem(libmemfabric_client) 后端已废弃，不再构建对应桩库。
add_library(ubsm_sdk SHARED ubshmem_stub.c)
target_compile_options(ubsm_sdk PRIVATE -g -std=c11)
