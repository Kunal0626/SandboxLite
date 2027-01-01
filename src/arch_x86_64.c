/* arch_x86_64.c -- register access for x86-64 Linux tracees.
 *
 * This is the worked reference implementation: read it alongside
 * arch_aarch64.c, which answers the same questions on different hardware.
 */
#include "arch.h"

#include <elf.h>        /* NT_PRSTATUS */
#include <stdint.h>     /* uintptr_t */
#include <sys/ptrace.h>
#include <sys/uio.h>    /* struct iovec */

int sl_regs_get(pid_t pid, sl_regs *out)
{
	struct iovec iov = { .iov_base = out, .iov_len = sizeof *out };

	/* Note the argument order: for PTRACE_GETREGSET the third argument is
	 * *which* register set you want (NT_PRSTATUS = the general-purpose
	 * ones) and the fourth points at an iovec describing where to put it.
	 * Earlier ptrace requests use the third argument as an address, which
	 * is a common source of confusion. */
	if (ptrace(PTRACE_GETREGSET, pid, (void *)NT_PRSTATUS, &iov) == -1)
		return -1;
	return 0;
}

int sl_regs_set(pid_t pid, const sl_regs *in)
{
	/* ptrace() has no const in its signature; SETREGSET only reads from
	 * this buffer. The cast documents that rather than hiding it. */
	struct iovec iov = { .iov_base = (void *)(uintptr_t)in,
			     .iov_len  = sizeof *in };

	if (ptrace(PTRACE_SETREGSET, pid, (void *)NT_PRSTATUS, &iov) == -1)
		return -1;
	return 0;
}

long sl_syscall_nr(const sl_regs *r)
{
	/* orig_rax, not rax.
	 *
	 * The SYSCALL instruction takes the syscall number in rax, and the
	 * kernel returns the result in rax -- the same register. So by the time
	 * a syscall-exit stop happens, rax holds the return value and the
	 * original number is gone. The kernel keeps a copy for exactly this
	 * reason and exposes it as orig_rax, which is valid at both the entry
	 * and the exit stop.
	 *
	 * Reading rax here is the single most common bug in hand-written
	 * tracers, and it is wrong at both stops. At entry the kernel has
	 * already put -ENOSYS in rax, as the result to give if nothing handles
	 * the call; at exit rax holds the real result. */
	return (long)r->orig_rax;
}

unsigned long sl_arg(const sl_regs *r, int n)
{
	switch (n) {
	case 0: return r->rdi;
	case 1: return r->rsi;
	case 2: return r->rdx;
	case 3: return r->r10;  /* r10, NOT rcx -- see below */
	case 4: return r->r8;
	case 5: return r->r9;
	default: return 0;
	}

	/* Why r10 and not rcx for the fourth argument:
	 *
	 * The ordinary SysV function-call ABI passes integer arguments in
	 * rdi, rsi, rdx, rcx, r8, r9. The *syscall* ABI is deliberately
	 * different in one slot, because the SYSCALL instruction itself
	 * clobbers rcx (it stashes the return address there) and r11 (flags).
	 * So the kernel ABI substitutes r10 for rcx.
	 *
	 * This is why libc syscall wrappers contain a `mov %rcx, %r10` -- and
	 * why a tracer that reads rcx for argument 3 gets a return address
	 * instead of an argument. arch-probe checks this specific register. */
}

long sl_retval(const sl_regs *r)
{
	/* Valid only at a syscall-exit stop. Negative values in the range
	 * [-4095, -1] are negated errno codes. */
	return (long)r->rax;
}

int sl_set_syscall_nr(pid_t pid, sl_regs *r, long nr)
{
	/* On x86-64 the syscall number really is writable through the general
	 * register set, so this is the easy case: change orig_rax at a
	 * syscall-entry stop and the kernel dispatches the new number. Setting
	 * it to -1 means "no such syscall", so the kernel fails the call with
	 * ENOSYS without running anything -- that is how the `errno(E)` policy
	 * action cancels a syscall before overwriting its return value at the
	 * exit stop. */
	unsigned long long saved = r->orig_rax;

	r->orig_rax = (unsigned long long)nr;
	if (sl_regs_set(pid, r) == -1) {
		r->orig_rax = saved;   /* keep the snapshot honest on failure */
		return -1;
	}
	return 0;
}

int sl_set_retval(pid_t pid, sl_regs *r, long v)
{
	unsigned long long saved = r->rax;

	r->rax = (unsigned long long)v;
	if (sl_regs_set(pid, r) == -1) {
		r->rax = saved;
		return -1;
	}
	return 0;
}

const char *sl_arch_name(void)
{
	return SL_ARCH_NAME;
}
