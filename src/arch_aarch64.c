/* arch_aarch64.c -- register access for aarch64 (ARM64) Linux tracees.
 *
 * Read arch_x86_64.c first; it is the same five questions answered on more
 * familiar hardware. The interesting part of this file is sl_set_syscall_nr(),
 * which is genuinely different rather than just differently spelled.
 *
 * Register layout, from the kernel's struct user_pt_regs:
 *   regs[0] .. regs[30]   x0 .. x30      sp, pc, pstate follow
 *   syscall number        x8    = regs[8]
 *   arguments 0..5        x0..x5 = regs[0..5]
 *   return value          x0    = regs[0]
 *
 * Note that arguments and the return value share x0, exactly as they share rax
 * on x86-64 -- so the same "read it at the right stop" discipline applies.
 */
#include "arch.h"

#include <elf.h>        /* NT_PRSTATUS */
#include <stdint.h>     /* uintptr_t */
#include <sys/ptrace.h>
#include <sys/uio.h>    /* struct iovec */

/* The regset that holds the syscall number on aarch64. glibc's <elf.h> knows
 * NT_PRSTATUS but not always this one, and pulling in <linux/elf.h> alongside
 * <elf.h> risks duplicate definitions, so define it defensively. */
#ifndef NT_ARM_SYSTEM_CALL
# define NT_ARM_SYSTEM_CALL 0x404
#endif

int sl_regs_get(pid_t pid, sl_regs *out)
{
	struct iovec iov = { .iov_base = out, .iov_len = sizeof *out };

	if (ptrace(PTRACE_GETREGSET, pid, (void *)NT_PRSTATUS, &iov) == -1)
		return -1;
	return 0;
}

int sl_regs_set(pid_t pid, const sl_regs *in)
{
	struct iovec iov = { .iov_base = (void *)(uintptr_t)in,
			     .iov_len  = sizeof *in };

	if (ptrace(PTRACE_SETREGSET, pid, (void *)NT_PRSTATUS, &iov) == -1)
		return -1;
	return 0;
}

long sl_syscall_nr(const sl_regs *r)
{
	/* x8. There is no orig_rax equivalent and none is needed: the return
	 * value lands in x0, not x8, so x8 still holds the syscall number at
	 * the exit stop. aarch64 is the simpler architecture here. */
	return (long)r->regs[8];
}

unsigned long sl_arg(const sl_regs *r, int n)
{
	/* x0..x5, in order, with no gaps and no substitutions -- the aarch64
	 * syscall ABI uses the same registers as the ordinary function-call ABI
	 * for the first six arguments, so there is no r10-for-rcx surprise. */
	if (n < 0 || n >= SL_SYSCALL_ARG_MAX)
		return 0;
	return (unsigned long)r->regs[n];
}

long sl_retval(const sl_regs *r)
{
	return (long)r->regs[0];
}

int sl_set_syscall_nr(pid_t pid, sl_regs *r, long nr)
{
	/* THE aarch64 TRAP, and the reason this whole layer takes a pid.
	 *
	 * Writing regs[8] and calling PTRACE_SETREGSET(NT_PRSTATUS) looks like
	 * it should redirect the syscall. It does not. By the time the tracer
	 * sees the syscall-entry stop, the kernel has already copied the
	 * syscall number out of x8 into its own per-task field, and that copy
	 * is what the dispatcher reads. Writing x8 changes a register the
	 * kernel will not look at again; the original syscall runs anyway.
	 *
	 * The kernel exposes the latched copy as a separate, one-int regset:
	 * NT_ARM_SYSTEM_CALL. Writing *that* is what redirects the call.
	 *
	 * This is a silent failure, not a loud one -- no error, the syscall
	 * just happens. An `errno(EPERM)` policy that is tested only on x86-64
	 * will appear to work and will quietly fail to block anything here,
	 * which is precisely why tests/run_matrix.sh asserts on the observed
	 * outcome rather than on "the tracer said it blocked it".
	 *
	 * Writing -1 means "no such syscall": the kernel runs nothing, which is
	 * how `errno(E)` cancels a syscall before the exit stop rewrites its
	 * return value. That rewrite is not optional here. x86-64 leaves ENOSYS
	 * behind for a cancelled call, but aarch64 leaves x0 alone, and x0
	 * still holds argument 0. Without the rewrite a blocked close(3) would
	 * appear to return 3, and a blocked close(0) would look like success. */
	int scno = (int)nr;
	struct iovec iov = { .iov_base = &scno, .iov_len = sizeof scno };

	if (ptrace(PTRACE_SETREGSET, pid, (void *)NT_ARM_SYSTEM_CALL, &iov) == -1)
		return -1;

	/* Keep the caller's snapshot consistent with reality. */
	r->regs[8] = (unsigned long long)nr;
	return 0;
}

int sl_set_retval(pid_t pid, sl_regs *r, long v)
{
	/* The return value is an ordinary register, so unlike the syscall
	 * number this one goes through NT_PRSTATUS as you would expect. */
	unsigned long long saved = r->regs[0];

	r->regs[0] = (unsigned long long)v;
	if (sl_regs_set(pid, r) == -1) {
		r->regs[0] = saved;
		return -1;
	}
	return 0;
}

const char *sl_arch_name(void)
{
	return SL_ARCH_NAME;
}
