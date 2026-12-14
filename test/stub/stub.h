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
#ifndef __STUB_H__
#define __STUB_H__
#include <unistd.h>
#include <sys/mman.h>
// c
#include <cstddef>
#include <cstring>
// c++
#include <map>

#ifndef UNREFERENCE_PARAM
#define UNREFERENCE_PARAM(x) ((void)(x))
#endif

#define ADDR(CLASS_NAME, MEMBER_NAME) (&CLASS_NAME::MEMBER_NAME)

/**********************************************************
                  replace function
**********************************************************/
#define CACHEFLUSH(addr, size) __builtin___clear_cache(addr, addr + size)

#define CODESIZE 16U
#define CODESIZE_MIN 16U
#define CODESIZE_MAX CODESIZE
// ldr x9, +8
// br x9
// addr
#define REPLACE_FAR(t, fn, fn_stub)              \
    ((uint32_t *)fn)[0] = 0x58000040 | 9;        \
    ((uint32_t *)fn)[1] = 0xd61f0120 | (9 << 5); \
    *(long long *)(fn + 8) = (long long)fn_stub; \
    CACHEFLUSH((char *)fn, CODESIZE);
#define REPLACE_NEAR(t, fn, fn_stub) REPLACE_FAR(t, fn, fn_stub)

struct func_stub {
    char *fn;
    unsigned char code_buf[CODESIZE];
    bool far_jmp;
};

class Stub {
public:
    Stub()
    {
        m_pagesize = sysconf(_SC_PAGE_SIZE);
        if (m_pagesize < 0) {
            m_pagesize = 4096;
        }
    }
    ~Stub()
    {
        std::map<char *, func_stub *>::iterator iter;
        struct func_stub *pstub;
        for (iter = m_result.begin(); iter != m_result.end(); iter++) {
            pstub = iter->second;
            if (0 == mprotect(pageof(pstub->fn), m_pagesize * 2, PROT_READ | PROT_WRITE | PROT_EXEC)) {
                if (pstub->far_jmp) {
                    std::memcpy(pstub->fn, pstub->code_buf, CODESIZE_MAX);
                } else {
                    std::memcpy(pstub->fn, pstub->code_buf, CODESIZE_MIN);
                }

                CACHEFLUSH(pstub->fn, CODESIZE);

                mprotect(pageof(pstub->fn), m_pagesize * 2, PROT_READ | PROT_EXEC);
            }

            iter->second = NULL;
            delete pstub;
        }

        return;
    }
    template <typename T, typename S>
    void set(T addr, S addr_stub)
    {
        char *fn;
        char *fn_stub;
        fn = addrof(addr);
        fn_stub = addrof(addr_stub);
        struct func_stub *pstub;
        pstub = new func_stub;
        // start
        reset(fn);
        pstub->fn = fn;

        if (distanceof(fn, fn_stub)) {
            pstub->far_jmp = true;
            std::memcpy(pstub->code_buf, fn, CODESIZE_MAX);
        } else {
            pstub->far_jmp = false;
            std::memcpy(pstub->code_buf, fn, CODESIZE_MIN);
        }

        if (-1 == mprotect(pageof(pstub->fn), m_pagesize * 2, PROT_READ | PROT_WRITE | PROT_EXEC)) {
            throw("stub set memory protect to w+r+x faild");
        }

        if (pstub->far_jmp) {
            REPLACE_FAR(this, fn, fn_stub);
        } else {
            REPLACE_NEAR(this, fn, fn_stub);
        }

        if (-1 == mprotect(pageof(pstub->fn), m_pagesize * 2, PROT_READ | PROT_EXEC)) {
            throw("stub set memory protect to r+x failed");
        }
        m_result.insert(std::pair<char *, func_stub *>(fn, pstub));
        return;
    }

    template <typename T>
    void reset(T addr)
    {
        char *fn;
        fn = addrof(addr);

        std::map<char *, func_stub *>::iterator iter = m_result.find(fn);

        if (iter == m_result.end()) {
            return;
        }
        struct func_stub *pstub;
        pstub = iter->second;

        if (-1 == mprotect(pageof(pstub->fn), m_pagesize * 2, PROT_READ | PROT_WRITE | PROT_EXEC)) {
            throw("stub reset memory protect to w+r+x faild");
        }

        if (pstub->far_jmp) {
            std::memcpy(pstub->fn, pstub->code_buf, CODESIZE_MAX);
        } else {
            std::memcpy(pstub->fn, pstub->code_buf, CODESIZE_MIN);
        }

        CACHEFLUSH(pstub->fn, CODESIZE);

        if (-1 == mprotect(pageof(pstub->fn), m_pagesize * 2, PROT_READ | PROT_EXEC)) {
            throw("stub reset memory protect to r+x failed");
        }
        m_result.erase(iter);
        delete pstub;

        return;
    }

private:
    char *pageof(char *addr)
    {
        return (char *)((unsigned long)addr & ~(m_pagesize - 1));
    }

    template <typename T>
    char *addrof(T addr)
    {
        union {
            T _s;
            char *_d;
        } ut;
        ut._s = addr;
        return ut._d;
    }

    bool distanceof(char *addr, char *addr_stub)
    {
        std::ptrdiff_t diff = addr_stub >= addr ? addr_stub - addr : addr - addr_stub;
        if ((sizeof(addr) > 4) && (((diff >> 31) - 1) > 0)) {
            return true;
        }
        return false;
    }

private:
    long long m_pagesize;
    std::map<char *, func_stub *> m_result;
};

#endif
