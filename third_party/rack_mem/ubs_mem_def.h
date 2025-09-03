/*
 * @Copyright: Copyright (c) Huawei Technologies Co., Ltd. 2024-2025. All rights reserved.
 * @Description:
 * @Date: 2025-06-11 11:46:54
 */

#ifndef __UBSM_SHMEM_DEF_H__
#define __UBSM_SHMEM_DEF_H__

#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SHMEM_API
#define SHMEM_API __attribute__((visibility("default")))
#endif

// 先修改为48，与旧版本对齐
#define MAX_HOST_NAME_DESC_LENGTH 48
#define MAX_SHM_NAME_LENGTH 48
#define MAX_REGION_NAME_DESC_LENGTH 48
#define MAX_REGION_NODE_NUM 16
#define MAX_REGIONS_NUM 6
#define MAX_OBMM_SHMDEV_PATH_LEN 64

#define UBSM_FLAG_WITH_LOCK 0x1UL
#define UBSM_FLAG_NONCACHE 0x2UL  // open O_SYNC
#define UBSM_FLAG_WR_DELAY_COMP 0x4UL // obmm import with wr_delay_comp
#define UBSM_FLAG_ONLY_IMPORT_NONCACHE 0X8UL // only import open O_SYNC

typedef enum {
    UBSM_OK = 0,
    // common error
    UBSM_ERR_PARAM_INVALID = 6010,
    UBSM_ERR_NOPERM = 6011,  // no permision
    UBSM_ERR_MEMORY = 6012,  // memcpy or other mem func failed
    UBSM_ERR_UNIMPL = 6013,  // not implement
    UBSM_CHECK_RESOURCE_ERROR = 6014, // resource check failed.

    // resource error
    UBSM_ERR_NOT_FOUND = 6020,
    UBSM_ERR_ALREADY_EXIST = 6021,
    UBSM_ERR_MALLOC_FAIL = 6022,

    // net error
    UBSM_ERR_TIMEOUT = 6040,

    // under api
    UBSM_ERR_UBSE = 6050,

    UBSM_ERR_BUFF = 6099,
} ubsmshmem_ret_t;
/**
 * Memory distance, describes the physical memory resource distance relative to the current PE.
 */
typedef enum {
    /** direct connect node is provided, same as PerfLevel::L0 */
    DISTANCE_DIRECT_NODE = 0,
    /** one hop connect node is provided, same as PerfLevel::L1, not support 930 */
    DISTANCE_HOP_NODE = 1,
} ubsmem_distance_t;

typedef struct {
    // todo
} ubsmem_options_t;

typedef struct {
    char host_name[MAX_HOST_NAME_DESC_LENGTH];  // include '\0'
    bool affinity;
} ubsmem_region_node_desc_t;

typedef struct {
    int host_num;
    ubsmem_region_node_desc_t hosts[MAX_REGION_NODE_NUM];
} ubsmem_region_attributes_t;

typedef struct {
    int num;
    ubsmem_region_attributes_t region[MAX_REGIONS_NUM];
} ubsmem_regions_t;

typedef struct {
    char region_name[MAX_REGION_NAME_DESC_LENGTH];
    size_t size;
    ubsmem_region_attributes_t region_attr;
} ubsmem_region_desc_t;

#ifdef __cplusplus
}
#endif

#endif  // __UBSM_SHMEM_DEF_H__
