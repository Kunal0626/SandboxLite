/* arch.h -- the only place in SandboxLite that knows how a particular CPU
 * architecture hands a system call to a tracer.
 *
 * ---------------------------------------------------------------------------
 * Why this file exists
 * ---------------------------------------------------------------------------
 * A tracer has to answer three questions about a stopped tracee: which syscall
 * is it making, what are the arguments, and what did it return. On Linux the
 * answers live in CPU registers, and every architecture puts them somewhere
 * different:
 *
 *                      x86-64            aarch64
 *   syscall number     orig_rax          x8
 *   arg 0..5           rdi rsi rdx       x0 x1 x2
 *                      r10 r8  r9        x3 x4 x5
 *   return value       rax               x0
 *
 * If that knowledge leaks into the tracer loop, the policy engine, or the
 * seccomp code, then porting means auditing the whole program. Confining it
 * here means porting is one new .c file.
 *
 * ---------------------------------------------------------------------------
 * Why the dispatch is compile-time, not runtime
 * ---------------------------------------------------------------------------
 * `sl_regs` is a typedef chosen by the preprocessor, and the Makefile compiles
 * exactly one arch_*.c. The obvious alternative -- a tagged union plus runtime
 * dispatch on the tracee's architecture -- buys exactly one capability we do
 * not need: tracing a 32-bit (i386 / x32) process on a 64-bit kernel. The cost
 * would be an indirect call on the hottest path in the program, since this gets
 * hit twice per syscall. So: compile-time, and "32-bit tracees are not
 * supported" goes in the README's Limitations section rather than being quietly
 * half-broken.
 *
 * ---------------------------------------------------------------------------
 * Why PTRACE_GETREGSET instead of PTRACE_PEEKUSER
 * ---------------------------------------------------------------------------
 * On x86-64 you can read the syscall number with a single
 * PTRACE_PEEKUSER(offsetof(struct user, regs.orig_rax)), and a lot of tutorial
 * code does. We do not, for three reasons:
 *
 *   1. PEEKUSER has no aarch64 equivalent for the syscall number, so using it
 *      would make the two arch layers structurally different instead of
 *      structurally identical.
 *   2. One GETREGSET fetches every register in one ptrace call. Reading the
 *      number and six arguments individually is seven syscalls by the tracer
 *      per syscall by the tracee, and ptrace overhead is the thing Phase 6
 *      measures.
 *   3. GETREGSET is the interface the kernel actually documents as portable;
 *      the `struct user` layout PEEKUSER indexes into is an x86 artifact.
 */
#ifndef SANDBOXLITE_ARCH_H
#define SANDBOXLITE_ARCH_H

#include <sys/types.h>

#if defined(__x86_64__)
/* glibc's <sys/user.h> is the correct userspace home of struct
 * user_regs_struct on x86. (<asm/ptrace.h> here defines struct pt_regs, which
 * is a kernel-internal layout and not what NT_PRSTATUS gives you.) */
# include <sys/user.h>
typedef struct user_regs_struct sl_regs;
# define SL_ARCH_NAME "x86_64"

#elif defined(__aarch64__)
/* On aarch64 the NT_PRSTATUS regset is struct user_pt_regs, which comes from
 * the kernel's own uapi header rather than from glibc:
 *
 *   struct user_pt_regs { __u64 regs[31]; __u64 sp, pc, pstate; };   // 272 B
 *
 * glibc's <sys/user.h> independently defines a byte-identical struct under the
 * name user_regs_struct, so either would work and the two do not collide. We
 * take the kernel's name because NT_PRSTATUS is a kernel interface, and
 * depending on the header that defines the interface is the smaller surprise.
 * (Checked against arch/arm64/include/uapi/asm/ptrace.h.) */
# include <asm/ptrace.h>
typedef struct user_pt_regs sl_regs;
# define SL_ARCH_NAME "aarch64"

#else
# error "SandboxLite has no arch layer for this architecture. Add src/arch_<machine>.c and a branch here."
#endif

/* Linux syscalls take at most six register arguments on every architecture we
 * support. Anything that looks like it takes more is passing a pointer to a
 * struct -- which is exactly why seccomp-bpf cannot filter on paths. */
#define SL_SYSCALL_ARG_MAX 6

/* Fetch / store the general-purpose register set of a *stopped* tracee.
 * Return 0 on success, -1 with errno set on failure. */
int sl_regs_get(pid_t pid, sl_regs *out);
int sl_regs_set(pid_t pid, const sl_regs *in);

/* Pure accessors on a snapshot already fetched by sl_regs_get(). */
long          sl_syscall_nr(const sl_regs *r);
unsigned long sl_arg(const sl_regs *r, int n);   /* n in [0, SL_SYSCALL_ARG_MAX) */
long          sl_retval(const sl_regs *r);

/* Mutators. These take `pid` as well as the snapshot because on aarch64 the
 * syscall number is NOT writable through the general-purpose register set: it
 * lives in its own one-word regset (NT_ARM_SYSTEM_CALL) and needs a second
 * ptrace call. Hiding that asymmetry is a large part of why this layer exists.
 *
 * They also update `*r` in place so the caller's snapshot stays truthful after
 * a successful write.
 *
 * Call sl_set_syscall_nr() only at a syscall-ENTRY stop and sl_set_retval()
 * only at a syscall-EXIT stop; at any other time the kernel will either ignore
 * the write or act on it in a way you did not intend.
 *
 * To block a syscall, set its number to -1 at the entry stop and then ALWAYS
 * set a return value at the exit stop. What a cancelled call returns otherwise
 * depends on the architecture: ENOSYS on x86-64, but argument 0 on aarch64,
 * which the tracee may well read as success.
 *
 * Give sl_set_retval() a snapshot fetched at that same exit stop. It writes the
 * whole register set back, so an older snapshot would restore stale registers.
 *
 * After a redirect, do not use sl_syscall_nr() at the exit stop to find out
 * which syscall ran. On aarch64 it still reports the number the tracee asked
 * for, because the redirect never touches x8; on x86-64 orig_rax holds the new
 * number. A tracer that needs either must remember it from the entry stop. */
int sl_set_syscall_nr(pid_t pid, sl_regs *r, long nr);
int sl_set_retval(pid_t pid, sl_regs *r, long v);

/* "x86_64" or "aarch64". Recorded in run logs and benchmark metadata so a
 * number can never be quoted without the machine it came from. */
const char *sl_arch_name(void);

#endif /* SANDBOXLITE_ARCH_H */
