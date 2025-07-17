/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: 时延打点驱动
* Created: 2025/07/17
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/smp.h>

MODULE_LICENSE("GPL");
#define ARMV8_PMCR_MASK 0x3f
#define ARMV8_PMCR_E (1 << 0)                   /* Enable all counters */
#define ARMV8_PMCR_P (1 << 1)                   /* Reset all counters */
#define ARMV8_PMCR_C (1 << 2)                   /* Cycle counter reset */
#define ARMV8_PMCR_D (1 << 3)                   /* CCNT counts every 64th cpu cycle */
#define ARMV8_PMCR_X (1 << 4)                   /* Export to ETM */
#define ARMV8_PMCR_DP (1 << 5)                  /* Disable CCNT if non-invasive debug */
#define ARMV8_PMCR_LC (1 << 6)                  /* Cycle Counter 64bit overflow */
#define ARMV8_PMCR_LP (1 << 7)                  /* Event Counter 64bit overflow */

#define ARMV8_PMUSERENR_EN_EL0 (1 << 0)         /* EL0 access enable */
#define ARMV8_PMUSERENR_EN_SW (1 << 1)          /* Software increment register Write enable. */
#define ARMV8_PMUSERENR_CR (1 << 2)             /* Cycle counter read enable */
#define ARMV8_PMUSERENR_ER (1 << 3)             /* Event counter read enable */
#define ARMV8_PMUSERENR_UEN (1 << 4)            /* User Enable */
#define ARMV8_PMUSERENR_IR (1 << 5)             /* Instruction counter read enable */
#define ARMV8_PMUSERENR_TID (1 << 6)            /* Trap ID registers */

#define ARMV8_PMCNTENSET_C (1 << 31)            /* Enables the cycle counter register */
#define ARMV8_PMCNTENSET_EVENT_COUNTERS (0x3f)  /* Enable the number of 1s event counters */
static inline u32 armv8pmu_pmcr_read(void)
{
    u64 val = 0;
    asm volatile("mrs %0, pmcr_el0" : "=r"(val));
    return (u32)val;
}
static inline void armv8pmu_pmcr_write(u32 val)
{
    val &= ARMV8_PMCR_MASK;
    isb();
    asm volatile("msr pmcr_el0, %0" : : "r"((u64)val));
}

static void EnableCpuCounters(void *data)
{
    // Enable bits in pmuserenr_el0
    asm volatile("msr pmuserenr_el0, %0" : : "r"(ARMV8_PMUSERENR_EN_EL0 |
        ARMV8_PMUSERENR_EN_SW | ARMV8_PMUSERENR_EN_SW | ARMV8_PMUSERENR_ER |
        ARMV8_PMUSERENR_UEN | ARMV8_PMUSERENR_IR));
    asm volatile("msr PMCNTENSET_EL0, %0" ::"r"((u32)(ARMV8_PMCNTENSET_C | ARMV8_PMCNTENSET_EVENT_COUNTERS)));
    armv8pmu_pmcr_write(armv8pmu_pmcr_read() | ARMV8_PMCR_E);
}

static void DisableCpuCounters(void *data)
{
    armv8pmu_pmcr_write((armv8pmu_pmcr_read() ^ ARMV8_PMCR_E) | ARMV8_PMCR_P | ARMV8_PMCR_C);
    asm volatile("msr pmuserenr_el0, %0" : : "r"((u64)0));
    asm volatile("msr PMCNTENSET_EL0, %0" : : "r"((u32)0));
}
static void LogRegInfo(void)
{
    u64 cval;
    u32 val;

    isb();
    asm volatile("mrs %0, PMCCNTR_EL0" : "=r"(cval));
    printk("CPU: %d CPU Cycle count:%llu\n", smp_processor_id(), cval);
    asm volatile("mrs %0, PMUSERENR_EL0" : "=r"(val));
    printk("CPU: %d PMUSERENR_EL0:0x%08x\n", smp_processor_id(), val);
    asm volatile("mrs %0, PMCNTENSET_EL0" : "=r"(val));
    printk("CPU: %d PMCNTENSET_EL0:0x%08x\n", smp_processor_id(), val);
    asm volatile("mrs %0, PMCR_EL0" : "=r"(val));
    printk("CPU: %d PMCR_EL0 Register:0x%08x\n", smp_processor_id(), val);
}
static int __init init(void)
{
    printk(KERN_INFO "Start initializing Enable Access PMU");
    LogRegInfo();
    on_each_cpu(EnableCpuCounters, NULL, 1);
    printk(KERN_INFO "Enable Access PMU Initialized");
    LogRegInfo();
    return 0;
}

static void __exit fini(void)
{
    printk(KERN_INFO "Start de-initializing Enable Access PMU");
    LogRegInfo();
    on_each_cpu(DisableCpuCounters, NULL, 1);
    printk(KERN_INFO "Access PMU Disabled");
    LogRegInfo();
}

module_init(init);
module_exit(fini);