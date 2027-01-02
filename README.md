# SandboxLite

**Syscall-level process sandbox**

> Status: In progress. The build setup and register layer exist; the tracer is next. No sandboxing works yet.

Runs an untrusted program, watches every system call it makes, and blocks anything outside a per-program allowlist.

## How it works
1. The parent forks a child that calls `ptrace(PTRACE_TRACEME)` and then `execve()`s the target.
2. The parent stops the child at every syscall and reads the syscall number from its registers.
3. A policy file lists allowed syscalls; a disallowed call kills the child and is logged.
4. seccomp-bpf moves the same filtering into the kernel so overhead can be compared with ptrace.
5. A Python report builds a baseline of syscall sequences from clean runs and flags deviations.

## Stack
- C
- Linux (ptrace, seccomp-bpf)
- Python (reporting)

## CS concepts
- Processes and signals (OS)
- System calls
- Kernel filtering with seccomp-bpf
- Anomaly detection

## Roadmap
Daily plan and release dates: [docs/ROADMAP.md](docs/ROADMAP.md).
Design and the reasons behind it: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
Test VM and baseline result: [docs/ENVIRONMENT.md](docs/ENVIRONMENT.md).

- [ ] ptrace tracer loop that logs every syscall
- [ ] Policy file format and parser
- [ ] Allow / deny enforcement with kill-and-log
- [ ] seccomp-bpf mode and ptrace-vs-seccomp overhead comparison
- [ ] Python baseline builder and anomaly report
- [ ] Self-written test programs that try file, network and process escapes
- [ ] Run instructions for Docker / a Linux VM (macOS cannot run ptrace this way)

## Usage
Coming soon.

---
Part of my portfolio: [github.com/Kunal0626](https://github.com/Kunal0626)
