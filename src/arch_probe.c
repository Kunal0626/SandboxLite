/* arch-probe -- Phase 1's proof that the arch layer reads the registers it
 * claims to read.
 *
 * ---------------------------------------------------------------------------
 * Why this program exists
 * ---------------------------------------------------------------------------
 * Everything in Phase 2 onwards assumes sl_syscall_nr() and sl_arg() are
 * correct. If they are not, the tracer still runs, still prints syscall names,
 * and is simply wrong -- quietly, in a way that looks like a working program.
 * So before building anything on top, we drive a child through syscalls whose
 * number and arguments we chose ourselves, and assert we read back exactly
 * those values. Then we change the number of one and assert that the kernel
 * really ran the other syscall, and change what two others return and assert
 * that the child really saw the new value.
 *
 * ---------------------------------------------------------------------------
 * This is deliberately the NAIVE tracer
 * ---------------------------------------------------------------------------
 * It assumes syscall stops arrive in strict entry/exit alternation, ignores
 * signal-delivery stops, cannot cope with the child forking, and would
 * desynchronise permanently if any of those assumptions broke. Every one of
 * those is a real bug, and fixing them is what Phase 2's tracer is for. They
 * are safe to assume *here* only because this child is a dozen instructions
 * long and does nothing but the syscalls we picked.
 *
 * Read this file, then read Phase 2's tracer, and the difference between them
 * is the actual content of "handling ptrace stop types correctly".
 */
#include "arch.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#define PROBE_MMAP_LEN 4096

/* A return value getppid cannot produce: larger than the kernel's biggest
 * possible pid (2^22), and positive, so libc does not read it as an error. */
#define PROBE_RETVAL 0x5ab0ca11L

static int failures;

/* How strictly to check the value a syscall returned. */
enum retval_check {
	RETVAL_EXACT,    /* must equal expected exactly */
	RETVAL_SUCCESS,  /* must not be a negated errno in [-4095, -1] */
};

struct expectation {
	const char       *name;
	long              nr;
	bool              check_args;
	unsigned long     args[SL_SYSCALL_ARG_MAX];
	enum retval_check retval_kind;
	long              retval;   /* used when retval_kind == RETVAL_EXACT */
};

static void expect(const char *what, unsigned long got, unsigned long want)
{
	bool ok = (got == want);

	if (!ok)
		failures++;
	printf("    %-18s got 0x%-16lx want 0x%-16lx  %s\n",
	       what, got, want, ok ? "ok" : "FAIL");
}

/* Tell the tracer what a syscall looked like from inside the child.
 *
 * getppid ignores its arguments, but they still pass through the argument
 * registers, where the tracer can read them at the entry stop. That makes it a
 * way to send two numbers out of the child without a pipe or shared memory. */
static void report(long rv, int err)
{
	syscall(SYS_getppid, rv, (long)err);
}

/* The syscalls the child makes, chosen so that every value we read back is
 * one we put there:
 *
 *   getppid  -- no arguments, and a return value we can predict exactly (our
 *               own pid), which checks the return path without needing args.
 *   mmap     -- six arguments with distinctive values. 4096, PROT_READ|
 *               PROT_WRITE and the all-ones fd are impossible to produce by
 *               accident, so reading the wrong register shows up immediately.
 *               On x86-64 argument 3 is the r10-not-rcx case, which is the
 *               single most likely arch-layer bug, so it matters that this
 *               syscall takes at least four arguments.
 *   getppid  -- again, but probe_redirect() turns this one into getpid.
 *   getppid  -- again, but probe_retval() replaces what it returns.
 *   close    -- of a real descriptor, but probe_cancel() stops it from running
 *               and makes it return EPERM.
 *   close    -- of the same descriptor, untouched. It can only succeed if the
 *               cancelled one really did not run.
 *
 * After each changed return value the child calls report(), described below.
 *
 * No stdio in the child: printf() would mmap a buffer and write(2), inserting
 * syscalls between the ones we mean to observe.
 */
static _Noreturn void child_body(int fd)
{
	long rv;

	syscall(SYS_getppid);
	syscall(SYS_mmap,
		(unsigned long)0,
		(unsigned long)PROBE_MMAP_LEN,
		(unsigned long)(PROT_READ | PROT_WRITE),
		(unsigned long)(MAP_PRIVATE | MAP_ANONYMOUS),
		(unsigned long)-1,
		(unsigned long)0);
	syscall(SYS_getppid);

	errno = 0;
	rv = syscall(SYS_getppid);
	report(rv, errno);

	errno = 0;
	rv = syscall(SYS_close, fd);
	report(rv, errno);
	syscall(SYS_close, fd);
	_exit(0);
}

/* Resume the tracee and wait for its next syscall stop.
 * Returns 0 on a syscall stop, 1 if the tracee is gone, -1 on error. */
static int next_syscall_stop(pid_t pid, int *status)
{
	for (;;) {
		if (ptrace(PTRACE_SYSCALL, pid, 0, 0) == -1) {
			perror("PTRACE_SYSCALL");
			return -1;
		}
		if (waitpid(pid, status, 0) == -1) {
			perror("waitpid");
			return -1;
		}
		if (WIFEXITED(*status) || WIFSIGNALED(*status))
			return 1;

		/* PTRACE_O_TRACESYSGOOD asks the kernel to set bit 7 of the
		 * reported stop signal for syscall stops. That is what makes
		 * SIGTRAP|0x80 mean "entering or leaving a syscall" as opposed
		 * to "the tracee received a real SIGTRAP". Without the option
		 * the two are genuinely indistinguishable, which is why every
		 * serious tracer sets it. */
		if (WIFSTOPPED(*status) && WSTOPSIG(*status) == (SIGTRAP | 0x80))
			return 0;

		/* Anything else here is a signal-delivery stop. Looping means
		 * the next PTRACE_SYSCALL restarts the tracee with signal 0,
		 * which SUPPRESSES the signal -- the tracee never receives it.
		 * That is wrong in general: a real tracer must pass the signal
		 * back with PTRACE_SYSCALL(pid, 0, sig). No signals are
		 * expected in this child, so the probe gets away with it. */
	}
}

static void probe_one(pid_t pid, const struct expectation *e)
{
	sl_regs r;
	int status;

	printf("\n  %s:\n", e->name);

	/* ------------------------------------------------- entry stop ---- */
	if (next_syscall_stop(pid, &status) != 0) {
		printf("    tracee vanished before the entry stop  FAIL\n");
		failures++;
		return;
	}
	if (sl_regs_get(pid, &r) == -1) {
		perror("    sl_regs_get(entry)");
		failures++;
		return;
	}

	expect("nr @entry", (unsigned long)sl_syscall_nr(&r),
	       (unsigned long)e->nr);

	if (e->check_args) {
		for (int i = 0; i < SL_SYSCALL_ARG_MAX; i++) {
			char label[16];

			snprintf(label, sizeof label, "arg%d", i);
			expect(label, sl_arg(&r, i), e->args[i]);
		}
	}

	/* -------------------------------------------------- exit stop ---- */
	if (next_syscall_stop(pid, &status) != 0) {
		printf("    tracee vanished before the exit stop  FAIL\n");
		failures++;
		return;
	}
	if (sl_regs_get(pid, &r) == -1) {
		perror("    sl_regs_get(exit)");
		failures++;
		return;
	}

	/* The number must survive the return value arriving. On aarch64 that
	 * lands in x0, so a layer that confuses x0 with x8 is caught here. On
	 * x86-64 it lands in rax, the register the number was passed in, but a
	 * layer that reads rax instead of orig_rax already fails the entry check
	 * above: the kernel puts -ENOSYS in rax before the tracer looks. */
	expect("nr @exit", (unsigned long)sl_syscall_nr(&r),
	       (unsigned long)e->nr);

	long rv = sl_retval(&r);

	if (e->retval_kind == RETVAL_EXACT) {
		expect("retval", (unsigned long)rv, (unsigned long)e->retval);
	} else {
		bool ok = !(rv < 0 && rv >= -4095);

		if (!ok)
			failures++;
		printf("    %-18s got 0x%-16lx want not-an-errno    %s\n",
		       "retval", (unsigned long)rv, ok ? "ok" : "FAIL");
	}
}

/* Turn the child's next getppid into a getpid and check which one ran.
 *
 * The evidence has to be something the kernel produced, not something we wrote.
 * On aarch64 a wrong implementation can store the new number in x8, read it
 * back, and still have the original syscall run, so reading the number again
 * proves nothing. The return value does: getppid would give the tracer's pid
 * and getpid gives the child's, and both are known here. Neither call takes
 * arguments, so nothing but the number decides the result. */
static void probe_redirect(pid_t pid, sl_regs *last)
{
	sl_regs r;
	int status;

	printf("\n  getppid redirected to getpid:\n");

	/* ------------------------------------------------- entry stop ---- */
	if (next_syscall_stop(pid, &status) != 0) {
		printf("    tracee vanished before the entry stop  FAIL\n");
		failures++;
		return;
	}
	if (sl_regs_get(pid, &r) == -1) {
		perror("    sl_regs_get(entry)");
		failures++;
		return;
	}
	expect("nr @entry", (unsigned long)sl_syscall_nr(&r),
	       (unsigned long)SYS_getppid);

	if (sl_set_syscall_nr(pid, &r, SYS_getpid) == -1) {
		perror("    sl_set_syscall_nr");
		failures++;
		return;
	}
	expect("nr in snapshot", (unsigned long)sl_syscall_nr(&r),
	       (unsigned long)SYS_getpid);

	/* -------------------------------------------------- exit stop ---- */
	if (next_syscall_stop(pid, &status) != 0) {
		printf("    tracee vanished before the exit stop  FAIL\n");
		failures++;
		return;
	}
	if (sl_regs_get(pid, &r) == -1) {
		perror("    sl_regs_get(exit)");
		failures++;
		return;
	}
	expect("retval", (unsigned long)sl_retval(&r), (unsigned long)pid);
	*last = r;
}

/* Advance to the next syscall stop and fetch its registers. `where` names the
 * stop in the failure message. Returns 0, or -1 after recording a failure. */
static int regs_at_next_stop(pid_t pid, const char *where, sl_regs *r)
{
	int status;

	if (next_syscall_stop(pid, &status) != 0) {
		printf("    tracee vanished before the %s stop  FAIL\n", where);
		failures++;
		return -1;
	}
	if (sl_regs_get(pid, r) == -1) {
		printf("    sl_regs_get(%s): %s  FAIL\n", where, strerror(errno));
		failures++;
		return -1;
	}
	return 0;
}

/* Consume the child's report() call and check what it says the child saw.
 *
 * Reading the return register back after writing it would only prove that the
 * register was written. What matters to a sandbox is what the program receives,
 * so the evidence is the value libc handed to the child's own code. */
static void expect_report(pid_t pid, long rv, int err)
{
	sl_regs r;

	if (regs_at_next_stop(pid, "report entry", &r) == -1)
		return;
	expect("nr of report", (unsigned long)sl_syscall_nr(&r),
	       (unsigned long)SYS_getppid);
	expect("child saw retval", sl_arg(&r, 0), (unsigned long)rv);
	expect("child saw errno", sl_arg(&r, 1), (unsigned long)err);
	(void)regs_at_next_stop(pid, "report exit", &r);
}

/* Let a getppid run normally, then replace its result at the exit stop. */
static void probe_retval(pid_t pid)
{
	sl_regs r;

	printf("\n  getppid with its return value replaced:\n");

	if (regs_at_next_stop(pid, "entry", &r) == -1)
		return;
	expect("nr @entry", (unsigned long)sl_syscall_nr(&r),
	       (unsigned long)SYS_getppid);

	if (regs_at_next_stop(pid, "exit", &r) == -1)
		return;
	expect("retval before", (unsigned long)sl_retval(&r),
	       (unsigned long)getpid());

	if (sl_set_retval(pid, &r, PROBE_RETVAL) == -1) {
		perror("    sl_set_retval");
		failures++;
		return;
	}
	expect("retval in snapshot", (unsigned long)sl_retval(&r),
	       (unsigned long)PROBE_RETVAL);

	expect_report(pid, PROBE_RETVAL, 0);
}

/* Block a syscall the way an `errno(EPERM)` policy will: cancel it at the entry
 * stop by setting its number to -1, then set the result at the exit stop.
 *
 * The child sees -1 with errno EPERM, exactly as if the kernel had refused. That
 * alone does not show the close was prevented, because a tracer that forgot to
 * cancel would produce the same answer after the descriptor was already gone.
 * So the caller follows this with a check that a second close still succeeds. */
static void probe_cancel(pid_t pid)
{
	sl_regs r;

	printf("\n  close cancelled with EPERM:\n");

	if (regs_at_next_stop(pid, "entry", &r) == -1)
		return;
	expect("nr @entry", (unsigned long)sl_syscall_nr(&r),
	       (unsigned long)SYS_close);
	if (sl_set_syscall_nr(pid, &r, -1) == -1) {
		perror("    sl_set_syscall_nr");
		failures++;
		return;
	}

	/* Fetch again rather than reusing the entry snapshot: sl_set_retval()
	 * writes the whole register set back, not just the return value. */
	if (regs_at_next_stop(pid, "exit", &r) == -1)
		return;
	if (sl_set_retval(pid, &r, -EPERM) == -1) {
		perror("    sl_set_retval");
		failures++;
		return;
	}

	expect_report(pid, -1, EPERM);
}

/* A write to a tracee that no longer exists must fail loudly and leave the
 * caller's snapshot alone. A sandbox that believed the write had worked would
 * log a syscall as blocked when it was not. `r` is a snapshot from before the
 * tracee exited, and `pid` has already been reaped. */
static void probe_dead_tracee(pid_t pid, sl_regs *r)
{
	long nr_before = sl_syscall_nr(r);
	long rv_before = sl_retval(r);

	printf("\n  sl_set_syscall_nr on a dead tracee:\n");

	errno = 0;
	int rc = sl_set_syscall_nr(pid, r, SYS_mmap);
	int err = errno;

	expect("return", (unsigned long)rc, (unsigned long)-1);
	expect("errno", (unsigned long)err, (unsigned long)ESRCH);
	expect("nr in snapshot", (unsigned long)sl_syscall_nr(r),
	       (unsigned long)nr_before);

	printf("\n  sl_set_retval on a dead tracee:\n");

	errno = 0;
	rc = sl_set_retval(pid, r, PROBE_RETVAL);
	err = errno;

	expect("return", (unsigned long)rc, (unsigned long)-1);
	expect("errno", (unsigned long)err, (unsigned long)ESRCH);
	expect("retval in snapshot", (unsigned long)sl_retval(r),
	       (unsigned long)rv_before);
}

int main(void)
{
	printf("arch-probe\n");
	printf("  arch layer : %s\n", sl_arch_name());
	printf("  sl_regs    : %zu bytes\n", sizeof(sl_regs));

	/* Opened before the fork so that both sides know its number. */
	int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);

	if (fd == -1) {
		perror("open(/dev/null)");
		return 1;
	}

	pid_t pid = fork();

	if (pid == -1) {
		perror("fork");
		return 1;
	}

	if (pid == 0) {
		/* PTRACE_TRACEME says "my parent is now my tracer". It does not
		 * stop us -- it only changes what happens on the next signal or
		 * exec. */
		if (ptrace(PTRACE_TRACEME, 0, 0, 0) == -1)
			_exit(127);

		/* The handshake. Between TRACEME and here, the parent has no
		 * way to know we are ready for it to set options; if it called
		 * PTRACE_SETOPTIONS too early it would get ESRCH. Stopping
		 * ourselves gives the parent a waitpid() it can synchronise on.
		 *
		 * (A real sandbox execs the target right after this, so that
		 * the very first syscall the policy sees is the execve itself.
		 * This probe runs its own code instead, because we want to
		 * choose the syscalls.) */
		raise(SIGSTOP);

		/* child_body() is _Noreturn, so there is deliberately no
		 * _exit() after it. Without that annotation the compiler would
		 * have to assume control could fall through into the parent's
		 * code below -- which is why the annotation is load-bearing
		 * rather than decorative. */
		child_body(fd);
	}

	int status;

	if (waitpid(pid, &status, 0) == -1) {
		perror("waitpid(initial)");
		return 1;
	}
	if (!(WIFSTOPPED(status) && WSTOPSIG(status) == SIGSTOP)) {
		fprintf(stderr,
			"arch-probe: child did not reach the expected SIGSTOP "
			"(status 0x%x)\n", status);
		return 1;
	}

	/* PTRACE_O_TRACESYSGOOD : tag syscall stops as SIGTRAP|0x80 (see above)
	 * PTRACE_O_EXITKILL     : if this probe dies, the kernel kills the
	 *                         tracee too, so a crashed tracer cannot leave
	 *                         an untraced child running loose. */
	if (ptrace(PTRACE_SETOPTIONS, pid, 0,
		   PTRACE_O_TRACESYSGOOD | PTRACE_O_EXITKILL) == -1) {
		perror("PTRACE_SETOPTIONS");
		return 1;
	}

	const struct expectation checks[] = {
		{
			.name        = "getppid",
			.nr          = SYS_getppid,
			.check_args  = false,
			.retval_kind = RETVAL_EXACT,
			.retval      = (long)getpid(),
		},
		{
			.name       = "mmap",
			.nr         = SYS_mmap,
			.check_args = true,
			.args = {
				0,
				PROBE_MMAP_LEN,
				PROT_READ | PROT_WRITE,
				MAP_PRIVATE | MAP_ANONYMOUS,
				(unsigned long)-1,
				0,
			},
			.retval_kind = RETVAL_SUCCESS,
		},
	};

	for (size_t i = 0; i < sizeof checks / sizeof checks[0]; i++)
		probe_one(pid, &checks[i]);

	sl_regs last = { 0 };

	probe_redirect(pid, &last);
	probe_retval(pid);
	probe_cancel(pid);

	const struct expectation still_open = {
		.name        = "close again, after the cancelled one",
		.nr          = SYS_close,
		.check_args  = false,
		.retval_kind = RETVAL_EXACT,
		.retval      = 0,
	};

	probe_one(pid, &still_open);

	/* Let the child run to completion so we reap it rather than relying on
	 * PTRACE_O_EXITKILL to clean up after us. */
	int gone;

	while ((gone = next_syscall_stop(pid, &status)) == 0)
		;
	if (gone != 1)
		return 1;

	probe_dead_tracee(pid, &last);

	printf("\n");
	if (failures > 0) {
		printf("arch-probe: %d check(s) FAILED -- the arch layer for %s "
		       "is wrong, do not build on it\n", failures, sl_arch_name());
		return 1;
	}
	printf("arch-probe: all checks passed for %s\n", sl_arch_name());
	return 0;
}
