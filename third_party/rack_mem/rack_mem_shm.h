/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2024-2024. All rights reserved.
 */
#ifndef RACK_MEM_SHM_H
#define RACK_MEM_SHM_H

#include <stdint.h>
#include <stdbool.h>
#include <sys/types.h>
#include "rack_mem_def.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum RackMemShmCacheOptType { RACK_FLUSH = 0, RACK_INVALID } ShmCacheOpt;

typedef enum RackMemShmOwnStatus {
    UNACCESS = 0,
    WRITE,
    READ,
    READWRITE,
#ifdef NEW_RACK_SHM
    OWNBUFF,
#endif
} ShmOwnStatus;

/**
 * @brief  查询指定节点关联的共享域节点信息
 *
 * @param baseNid  [IN] 共享域指定参考节点，表示共享域包含此节点。-1默认为接口调用节点自身
 * @param type     [IN] 请求返回的共享域类型
 * @param regions  [IN/OUT] 共享域
 * @return int     0：操作成功；非0：操作失败
 */
int RackMemShmLookupShareRegions(const char* baseNid, ShmRegionType type, SHMRegions* regions);

/**
 * @brief   查询指定共享域信息
 *
 * @param region    [IN] 共享域信息，可以通过RackMemShmLookupShareRegions获取
 * @param info      [IN/OUT] 共享域对应节点的信息
 * @return int      0：操作成功；非0：操作失败
 */
int RackMemShmLookupRegionInfo(const SHMRegionDesc* region, SHMRegionInfo* info);

/**
 * @brief   创建一个共享内存
 *
 * @param name      [IN] 共享内存名称标识
 * @param size      [IN] 共享内存大小，长度单位是以字节为单位，不足一内存页按一内存页处理
 * @param baseNid   [IN] 共享域指定参考节点，表示共享域包含此节点。-1默认为接口调用节点自身
 * @param shmRegion [IN] 基于查询接口获取的共享域中选择的一个域
 * @param affinity  [IN] 共享内存的亲和性表，定长数组中的值为1表示创建的SHM与该node亲和
 * @return int      0：操作成功；非0：操作失败
 */
#ifdef NEW_RACK_SHM
int RackMemShmCreate(const char* name, uint64_t size, const char* baseNid, const SHMRegionDesc* shmRegion,
    int affinity[MEM_TOPOLOGY_MAX_HOSTS]);
#else
int RackMemShmCreate(const char* name, uint64_t size, const char* baseNid, const SHMRegionDesc* shmRegion);
#endif

/**
 * @brief   映射SHM，获取到操作指针
 * 类似posix mmap，不同点：
 * 需要传入一个不为空的共享内存的标识符（其他节点可以用同一个标识符map同一块内存），大小必须是128M的倍数，HCCS必须小于4G
 * 不支持不同obmm mem 拼接，一个共享内存标识符同一个进程只能map一次。
 * @param start     [IN] 映射区的开始地址，设置为0时表示由系统决定映射区的起始地址
 * @param length    [IN] 映射区的长度。长度单位是 以字节为单位，不足一内存页按一内存页处理
 * @param prot      [IN] 期望的内存保护标志，不能与文件的打开模式冲突。是以下的某个值，可以通过or运算合理地组合在一起
 * PROT_EXEC //页内容可以被执行
 * PROT_READ //页内容可以被读取
 * PROT_WRITE //页可以被写入
 * PROT_NONE //页不可访问
 * @param flags     [IN] 指定映射对象的类型，映射选项和映射页是否可以共享。它的值参考标准mmap函数定义
 * @param open_flag [IN] 指定共享内存的映射属性支持以下组合(默认传0)：
 * MEM_FLAG_NONCACHE // NC模式
 * MEM_FLAG_ONLY_IMPORT_NONCACHE // 证券场景的NC模式
 * MEM_FLAG_WR_DELAY_COMP // 接力模式
 *
 * @param name      [IN] 需要映射的全局内存名称标识
 * @param offset    [IN] 被映射对象内容的起点
 * @return void*    非NULL：操作成功；NULL：操作失败,同时设置errno
 */
#ifdef NEW_RACK_SHM
void* RackMemShmMmap(void* start, size_t length, int prot, int flags, int open_flag, const char* name, off_t offset);
#else
void* RackMemShmMmap(void* start, size_t length, int prot, int flags, const char* name, off_t offset);
#endif
/**
 * @brief   解除SHM映射
 * 约束：操作基于SHM为NAME标识的一个整体大小，不支持操作NAME标识内分段地址
 *
 * @param start     [IN] 指定通过RackMemShmMmap获取的SHM地址
 * @param length    [IN] 指定操作的SHM长度
 * @return int      0：操作成功；非0：操作失败
 */
int RackMemShmUnmmap(void* start, size_t length);

/**
 * @brief   删除共享内存
 *
 * @param name      [IN] 指定操作的SHM名称标识
 * @return int       0：操作成功；非0：操作失败
 */
int RackMemShmDelete(const char* name);

/**
 * @brief   对MAP映射后的SHM进行W/R数据的显性cache操作。
 * 备注：基于总线互联的内存资源无硬件一致性保证，资源创建后需要
 * （1）业务程序保证对资源的1写多读使用，且业务程序做W/R互斥
 * （2）写入数据后需要显示调用本接口FLUSH本地缓存
 * （3）读取数据前需要显示调用本接口INVALID本地缓存
 *
 * @param start     [IN] 指定操作的SHM地址
 * @param length    [IN] 指定操作的SHM长度
 * @param type      [IN] 指定操作的类型
 * @return int      0：操作成功；非0：操作失败
 */
int RackMemShmCacheOpt(void* start, size_t length, ShmCacheOpt type);

/*
* @param start     [IN] 指定操作的SHM地址
* @param length    [IN] 指定操作的SHM长度
* @param status      [IN] 指定操作的类型
* @return int      0：操作成功；非0：操作失败
*/
int RackMemShmChangeOwnStatus(void* start, size_t length, ShmOwnStatus status);

/*
* @param name      [IN] 共享内存名称标识
* @param isShmFault [OUT] 共享内存是否出现故障（true:出现；false:未出现）
*/
int RackMemGetShmMemFaultStatus(const char* name, bool* isShmFault);
#ifdef __cplusplus
}
#endif

#endif