/* seccomp_install.c -- checks that this environment lets an ordinary process
 * install a seccomp-bpf filter and that the kernel then enforces it.
 *
 * SandboxLite's seccomp mode depends on that, and it is the part of the project
 * that a container could take away: a container runtime puts its own filter on
 * every process, and that filter may refuse seccomp(2). Nothing else in
 * `make check` would notice, so it is checked on its own here.
 *
 * The filter makes getppid fail with EPERM and allows everything else. It looks
 * only at the syscall number, which is enough for a process filtering itself. A
 * sandbox's filter must check seccomp_data.arch first, because the same number
 * can mean another syscall when a program uses a second ABI.
 */
#include <errno.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(void)
{
	struct sock_filter insns[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, nr)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getppid, 0, 1),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
	};
	struct sock_fprog prog = {
		.len    = sizeof insns / sizeof insns[0],
		.filter = insns,
	};

	/* Without CAP_SYS_ADMIN the kernel accepts a filter only from a process
	 * that has given up gaining privileges through execve. Otherwise a
	 * filter could make a setuid program misbehave while it runs as root. */
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == -1) {
		fprintf(stderr, "PR_SET_NO_NEW_PRIVS: %s\n", strerror(errno));
		return 1;
	}

	/* seccomp(2) itself, not prctl(PR_SET_SECCOMP), which does the same job
	 * but which a container's filter could treat differently. glibc has no
	 * wrapper for it. */
	if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) == -1) {
		fprintf(stderr, "seccomp(2): %s\n", strerror(errno));
		return 1;
	}

	errno = 0;
	long rv = syscall(SYS_getppid);

	if (rv != -1 || errno != EPERM) {
		fprintf(stderr, "filtered getppid returned %ld, %s; want -1, EPERM\n",
			rv, strerror(errno));
		return 1;
	}
	if (syscall(SYS_getpid) <= 0) {
		fprintf(stderr, "the filter blocked getpid too\n");
		return 1;
	}

	printf("seccomp filter installed and enforced\n");
	return 0;
}
