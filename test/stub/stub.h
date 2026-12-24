/*
 * Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
 *
 * HLC is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 */
#ifndef HLC_UT_INLINE_HOOK_STUB_H_
#define HLC_UT_INLINE_HOOK_STUB_H_

#include <sys/mman.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>

#ifndef UNREFERENCE_PARAM
#define UNREFERENCE_PARAM(x) ((void)(x))
#endif

namespace hlc_ut {
namespace hook {

static_assert(sizeof(std::uintptr_t) == 8, "inline hook stub requires 64-bit pointers");

// AArch64 absolute branch sequence:
//   ldr x9, #8
//   br  x9
//   .quad target
constexpr std::size_t kBranchBytes = 16;
constexpr long kDefaultPageSize = 4096;

struct SavedEntry {
    std::uintptr_t address;
    std::array<std::uint8_t, kBranchBytes> originalCode;
};

class Stub {
public:
    Stub() : m_pageSize(ResolvePageSize()) {}

    ~Stub()
    {
        RestoreAll();
    }

    template <typename T, typename S>
    void set(T target, S replacement)
    {
        const std::uintptr_t entry = ToAddress(target);
        const std::uintptr_t stub = ToAddress(replacement);

        // Re-hooking the same entry must first restore its original bytes.
        reset(target);

        SavedEntry *saved = new SavedEntry;
        saved->address = entry;
        std::memcpy(saved->originalCode.data(), reinterpret_cast<const void *>(entry), kBranchBytes);

        if (!ProtectPages(entry, true)) {
            delete saved;
            throw "stub set memory protect to w+r+x faild";
        }

        WriteAbsoluteBranch(reinterpret_cast<void *>(entry), reinterpret_cast<void *>(stub));
        FlushInstructionCache(reinterpret_cast<void *>(entry), kBranchBytes);

        if (!ProtectPages(entry, false)) {
            throw "stub set memory protect to r+x failed";
        }

        m_saved[entry] = saved;
    }

    template <typename T>
    void reset(T target)
    {
        const std::uintptr_t entry = ToAddress(target);
        auto item = m_saved.find(entry);
        if (item == m_saved.end()) {
            return;
        }

        SavedEntry *saved = item->second;
        if (!ProtectPages(entry, true)) {
            throw "stub reset memory protect to w+r+x faild";
        }

        std::memcpy(reinterpret_cast<void *>(entry), saved->originalCode.data(), kBranchBytes);
        FlushInstructionCache(reinterpret_cast<void *>(entry), kBranchBytes);

        if (!ProtectPages(entry, false)) {
            throw "stub reset memory protect to r+x failed";
        }

        m_saved.erase(item);
        delete saved;
    }

private:
    static long ResolvePageSize()
    {
        const long size = sysconf(_SC_PAGE_SIZE);
        return size > 0 ? size : kDefaultPageSize;
    }

    static void FlushInstructionCache(void *address, std::size_t length)
    {
        char *begin = static_cast<char *>(address);
        __builtin___clear_cache(begin, begin + length);
    }

    static void WriteAbsoluteBranch(void *from, void *to)
    {
        std::uint32_t *insn = static_cast<std::uint32_t *>(from);
        insn[0] = 0x58000040U | 9U;            // ldr x9, #8
        insn[1] = 0xd61f0120U | (9U << 5);     // br x9

        const std::uintptr_t destination = reinterpret_cast<std::uintptr_t>(to);
        std::memcpy(static_cast<char *>(from) + 8, &destination, sizeof(destination));
    }

    bool ProtectPages(std::uintptr_t address, bool writable) const
    {
        const std::uintptr_t pageMask = static_cast<std::uintptr_t>(m_pageSize) - 1U;
        void *base = reinterpret_cast<void *>(address & ~pageMask);
        const std::size_t span = static_cast<std::size_t>(m_pageSize) * 2U;
        const int prot = writable ? (PROT_READ | PROT_WRITE | PROT_EXEC) : (PROT_READ | PROT_EXEC);
        return mprotect(base, span, prot) == 0;
    }

    void RestoreAll()
    {
        for (auto &item : m_saved) {
            SavedEntry *saved = item.second;
            if (ProtectPages(saved->address, true)) {
                std::memcpy(reinterpret_cast<void *>(saved->address), saved->originalCode.data(), kBranchBytes);
                FlushInstructionCache(reinterpret_cast<void *>(saved->address), kBranchBytes);
                (void)ProtectPages(saved->address, false);
            }
            delete saved;
        }
        m_saved.clear();
    }

    template <typename T>
    static std::uintptr_t ToAddress(T value)
    {
        union {
            T typed;
            std::uintptr_t bits;
        } conv;
        conv.typed = value;
        return conv.bits;
    }

    long m_pageSize;
    std::map<std::uintptr_t, SavedEntry *> m_saved;
};

} // namespace hook
} // namespace hlc_ut

using hlc_ut::hook::Stub;

#endif
