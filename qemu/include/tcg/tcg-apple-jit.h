/*
 * Apple Silicon APRR functions for JIT handling
 *
 * Copyright (c) 2020 osy
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 */

/*
 * Credits to: https://siguza.github.io/APRR/
 * Reversed from /usr/lib/system/libsystem_pthread.dylib
 */

#ifndef TCG_APPLE_JIT_H
#define TCG_APPLE_JIT_H

#include "assert.h"
#include "stdint.h"
#include "stdbool.h"
#include "qemu/compiler.h"

#if !defined(CONFIG_TCG_INTERPRETER) && defined(__APPLE__) && defined(HAVE_PTHREAD_JIT_PROTECT) && (defined(__arm__) || defined(__aarch64__))

// Returns the S3_6_c15_c1_5 register's value
// Taken from
// https://stackoverflow.com/questions/70019553/lldb-how-to-read-the-permissions-of-a-memory-region-for-a-thread
// https://blog.svenpeter.dev/posts/m1_sprr_gxf/
// On Github Action (Virtualized environment), this shall always returns 0
static inline uint64_t read_sprr_perm(void)
{
    uint64_t v;
    __asm__ __volatile__("isb sy\n"
                         "mrs %0, S3_6_c15_c1_5\n"
                         : "=r"(v)::"memory");
    return v;
}

QEMU_UNUSED_FUNC static inline uint8_t thread_mask() 
{
    if (!pthread_jit_write_protect_supported_np()) {
        return 0;
    }
    uint64_t v = read_sprr_perm();

    if (v == 0) {
        return 0;
    } else {
        return (v >> 20) & 3;
    }
}

QEMU_UNUSED_FUNC static inline bool thread_writeable()
{
    return thread_mask() == 3;
}

QEMU_UNUSED_FUNC static inline bool thread_executable()
{
    return thread_mask() == 1;
}

/* Checks the thread's JIT protection in debug builds. Release builds compile
 * it out: the ISB and system register read the check needs would otherwise
 * run on every translated block entry and API call for a discarded result. */
static inline void assert_executable(bool executable) {
#ifndef NDEBUG
    if (!pthread_jit_write_protect_supported_np()) {
        return;
    }
    uint64_t v = read_sprr_perm();

    if (!v) {
        assert(executable == thread_executable());
    }
#else
    (void)executable;
#endif
}

#else

QEMU_UNUSED_FUNC static inline uint8_t thread_mask() 
{
    return 0;
}

QEMU_UNUSED_FUNC static inline bool thread_writeable()
{
    return false;
}

QEMU_UNUSED_FUNC static inline bool thread_executable()
{
    return false;
}

static inline void assert_executable(bool executable) {
}

#endif


#if !defined(CONFIG_TCG_INTERPRETER) && defined(__APPLE__) && defined(HAVE_PTHREAD_JIT_PROTECT) && (defined(__arm__) || defined(__aarch64__))

/* Every change of this thread's JIT write protection goes through
 * jit_write_protect(), which counts it. A callback guard restores the
 * protection only when the callback actually changed it: an unconditional
 * restore costs an ISB-serialised system register write per hook call
 * (per instruction under a code hook). Defined in uc.c. */
extern _Thread_local unsigned int uc_jit_toggle_count;

/* write protect enable = write disable */
static inline void jit_write_protect(int enabled)
{
    uc_jit_toggle_count++;
    return pthread_jit_write_protect_np(enabled);
}

#define JIT_CALLBACK_GUARD(x)                       \
{                                                   \
    bool executable = uc->current_executable;       \
    unsigned int toggles = uc_jit_toggle_count;     \
    x;                                              \
    if (uc_jit_toggle_count != toggles) {           \
        jit_write_protect(executable);              \
    }                                               \
}                                                   \


#define JIT_CALLBACK_GUARD_VAR(var, x)                  \
{                                                       \
    bool executable = uc->current_executable;           \
    unsigned int toggles = uc_jit_toggle_count;         \
    var = x;                                            \
    if (uc_jit_toggle_count != toggles) {               \
        jit_write_protect(executable);                  \
    }                                                   \
}                                                       \


#else /* defined(__aarch64__) && defined(CONFIG_DARWIN) */

static inline void jit_write_protect(int enabled)
{
    return;
}

#define JIT_CALLBACK_GUARD(x) \
{                             \
    (void)uc;                 \
    x;                        \
}                             \


#define JIT_CALLBACK_GUARD_VAR(var, x)  \
{                                       \
    (void)uc;                           \
    var = x;                            \
}                                       \

#endif

#endif /* define TCG_APPLE_JIT_H */