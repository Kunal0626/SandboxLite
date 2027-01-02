# Roadmap

One small, tested step per day from 27 December 2026 to 27 June 2027.

## Working rules

- Two or three commits a day, each a real change that builds. Typical split:
  the change, its test, then the docs it affects.
- Tick the day's box in the same commit that finishes the work.
- Do not commit filler or change commit dates. If a day slips, continue from the
  first unticked box; week 26 and the bug-fix days have room to absorb it.
- Run `make check` in Linux before committing C code. If it fails, fix it first.

## Milestones

| Release | Date | What works |
|---|---|---|
| v0.1.0 | 28 Feb 2027 | ptrace sandbox: policies, kill and errno enforcement, logs |
| v0.2.0 | 11 Apr 2027 | Child processes, path rules, seccomp-bpf and hybrid modes |
| v1.0.0 | 27 Jun 2027 | Benchmarks, anomaly report, escape tests, full docs |

## Setup

- [x] Sun 27 Dec: Create the VM, run `make check`, record the result and fix any failure

## Week 1: Environment and arch layer (28 Dec to 3 Jan)

Goal: The probe passes on aarch64 in the VM and x86-64 in CI.

- [x] Mon 28 Dec: Add probe checks for sl_set_syscall_nr (redirect one syscall)
- [x] Tue 29 Dec: Add probe checks for sl_set_retval, including a cancelled call returning EPERM
- [ ] Wed 30 Dec: Finish the aarch64 arch layer exercise and promote it to src/
- [x] Thu 31 Dec: Add a Makefile target that cross-compiles the x86-64 arch layer
- [x] Fri 1 Jan: Add GitHub Actions: build and run make check on x86-64
- [x] Sat 2 Jan: Start docs/ARCHITECTURE.md: arch layer and why Docker needs no extra flags
- [ ] Sun 3 Jan: Write README build instructions for the VM and Docker

## Week 2: Tracer loop, one process (4 Jan to 10 Jan)

Goal: sandboxlite runs a program and prints every syscall number.

- [ ] Mon 4 Jan: Add src/main.c with argument parsing and a usage message
- [ ] Tue 5 Jan: Fork, PTRACE_TRACEME, SIGSTOP handshake and execvp of the target
- [ ] Wed 6 Jan: Set TRACESYSGOOD, EXITKILL and TRACEEXEC; handle the exec stop
- [ ] Thu 7 Jan: Track entry and exit state and print number and return value
- [ ] Fri 8 Jan: Forward the target's exit code and report death by signal
- [ ] Sat 9 Jan: Report a missing or non-executable target with a clear error
- [ ] Sun 10 Jan: Add a test script covering exit codes and failed exec

## Week 3: Syscall names and arguments (11 Jan to 17 Jan)

Goal: Output is readable without a syscall table.

- [ ] Mon 11 Jan: Generate the syscall name table from kernel headers for both architectures
- [ ] Tue 12 Jan: Add number-to-name and name-to-number lookup with tests
- [ ] Wed 13 Jan: Cross-check the name table against scmp_sys_resolver
- [ ] Thu 14 Jan: Read tracee strings safely with process_vm_readv
- [ ] Fri 15 Jan: Fall back to PTRACE_PEEKDATA and handle bad pointers
- [ ] Sat 16 Jan: Decode openat, execve, read, write and close arguments
- [ ] Sun 17 Jan: Decode errno names in return values

## Week 4: Signals and stop types (18 Jan to 24 Jan)

Goal: Tracing does not change how a program behaves.

- [ ] Mon 18 Jan: Deliver signals to the tracee instead of swallowing them
- [ ] Tue 19 Jan: Tell group-stops from signal-delivery stops; move to PTRACE_SEIZE if needed
- [ ] Wed 20 Jan: Add a test program that handles SIGUSR1 and SIGALRM
- [ ] Thu 21 Jan: Handle syscalls restarted after a signal
- [ ] Fri 22 Jan: Forward Ctrl-C and clean up the tracee when the tracer exits
- [ ] Sat 23 Jan: Compare syscall sequences with strace in an automated test
- [ ] Sun 24 Jan: Document every ptrace stop type the tracer handles

## Week 5: Run logs and CLI (25 Jan to 31 Jan)

Goal: Each run produces a log other tools can parse.

- [ ] Mon 25 Jan: Define the JSONL event schema in docs/LOG_FORMAT.md
- [ ] Tue 26 Jan: Write run-start and run-end events with arch and kernel version
- [ ] Wed 27 Jan: Write one event per syscall with correct JSON escaping
- [ ] Thu 28 Jan: Add --log, --quiet and --version options
- [ ] Fri 29 Jan: Add timestamps and per-syscall duration
- [ ] Sat 30 Jan: Buffer log writes and flush them on abnormal exit
- [ ] Sun 31 Jan: Validate logs against the schema with a Python test

## Week 6: Policy format and parser (1 Feb to 7 Feb)

Goal: A policy file loads into a rule set or gives a precise error.

- [ ] Mon 1 Feb: Specify the policy grammar in docs/POLICY.md
- [ ] Tue 2 Feb: Write the tokenizer with line and column tracking
- [ ] Wed 3 Feb: Parse allow, deny and default rules
- [ ] Thu 4 Feb: Parse the errno(E) and kill actions
- [ ] Fri 5 Feb: Resolve syscall names and suggest close matches for typos
- [ ] Sat 6 Feb: Report every error in a file, not only the first
- [ ] Sun 7 Feb: Add unit tests for valid and invalid policies

## Week 7: Policy completeness (8 Feb to 14 Feb)

Goal: Real programs have working policies.

- [ ] Mon 8 Feb: Add argument conditions: equality and bit masks
- [ ] Tue 9 Feb: Add named groups such as @file-read and @network
- [ ] Wed 10 Feb: Add include support with cycle detection
- [ ] Thu 11 Feb: Define rule precedence and test conflicting rules
- [ ] Fri 12 Feb: Add a --check-policy mode
- [ ] Sat 13 Feb: Write example policies for hello, cat and ls
- [ ] Sun 14 Feb: Add a --learn mode that drafts a policy from a clean run

## Week 8: Enforcement (15 Feb to 21 Feb)

Goal: A denied syscall never takes effect.

- [ ] Mon 15 Feb: Evaluate the policy at each syscall entry stop
- [ ] Tue 16 Feb: Implement kill: stop the target before the call runs
- [ ] Wed 17 Feb: Implement errno(E): cancel the call and rewrite its return value
- [ ] Thu 18 Feb: Implement log-only mode for trying out policies
- [ ] Fri 19 Feb: Log each violation with syscall, arguments and matching rule
- [ ] Sat 20 Feb: Prove by side effect that a denied write creates no file
- [ ] Sun 21 Feb: Verify errno cancellation on both architectures

## Week 9: Test matrix and v0.1 (22 Feb to 28 Feb)

Goal: First usable release.

- [ ] Mon 22 Feb: Write tests/run_matrix.sh: program, policy, expected outcome
- [ ] Tue 23 Feb: Add matrix cases for allow, kill and errno
- [ ] Wed 24 Feb: Add matrix cases for argument conditions and groups
- [ ] Thu 25 Feb: Run the matrix in CI and in the VM
- [ ] Fri 26 Feb: Fix the problems the matrix finds
- [ ] Sat 27 Feb: Add a README demo, usage section and limitations
- [ ] Sun 28 Feb: Write the changelog and tag v0.1.0

## Week 10: Following child processes (1 Mar to 7 Mar)

Goal: fork cannot be used to escape.

- [ ] Mon 1 Mar: Add a per-process state table keyed by pid
- [ ] Tue 2 Mar: Enable TRACEFORK, TRACEVFORK and TRACECLONE
- [ ] Wed 3 Mar: Handle a child's first stop arriving before the parent's event
- [ ] Thu 4 Mar: Apply the policy to every descendant
- [ ] Fri 5 Mar: Record pid and parent pid in the log
- [ ] Sat 6 Mar: Add fork, vfork and double-fork test programs
- [ ] Sun 7 Mar: Kill the whole process tree on a violation

## Week 11: Threads and exec (8 Mar to 14 Mar)

Goal: Multithreaded programs trace correctly.

- [ ] Mon 8 Mar: Track thread groups separately from processes
- [ ] Tue 9 Mar: Add a pthread test program and fix state handling
- [ ] Wed 10 Mar: Handle execve called from a non-leader thread
- [ ] Thu 11 Mar: Handle a thread exiting in the middle of a syscall
- [ ] Fri 12 Mar: Test posix_spawn and shell pipelines
- [ ] Sat 13 Mar: Stress test with many short-lived children
- [ ] Sun 14 Mar: Document the process model in ARCHITECTURE.md

## Week 12: Path rules (15 Mar to 21 Mar)

Goal: Policies can restrict which files are opened.

- [ ] Mon 15 Mar: Add path prefix conditions to the policy grammar
- [ ] Tue 16 Mar: Resolve relative paths through the tracee's cwd and dirfd
- [ ] Wed 17 Mar: Normalise .. and repeated slashes before matching
- [ ] Thu 18 Mar: Handle symlinks and document the chosen behaviour
- [ ] Fri 19 Mar: Cover openat2, creat, rename and unlink variants
- [ ] Sat 20 Mar: Write a demo of the check-then-use race on path arguments
- [ ] Sun 21 Mar: Document why path rules are advisory and what would fix them

## Week 13: seccomp-bpf filter (22 Mar to 28 Mar)

Goal: The kernel enforces a policy without ptrace.

- [ ] Mon 22 Mar: Write a minimal hand-built BPF filter and load it
- [ ] Tue 23 Mar: Check the architecture field first and reject mismatches
- [ ] Wed 24 Mar: Compile syscall allowlists from the policy to BPF
- [ ] Thu 25 Mar: Compile argument conditions, handling 64-bit values
- [ ] Fri 26 Mar: Set no_new_privs and explain why it is needed
- [ ] Sat 27 Mar: Add --mode=seccomp to the CLI
- [ ] Sun 28 Mar: Print the generated filter with --dump-bpf

## Week 14: seccomp correctness (29 Mar to 4 Apr)

Goal: Both modes agree on every policy.

- [ ] Mon 29 Mar: Compare the hand-built filter with a libseccomp version
- [ ] Tue 30 Mar: Run the full test matrix in seccomp mode
- [ ] Wed 31 Mar: Reject policies seccomp cannot express, such as path rules
- [ ] Thu 1 Apr: Log violations through SIGSYS details
- [ ] Fri 2 Apr: Allow the initial execve without leaving it open afterwards
- [ ] Sat 3 Apr: Test that filters survive fork and exec
- [ ] Sun 4 Apr: Document the differences between the two modes

## Week 15: Hybrid mode and v0.2 (5 Apr to 11 Apr)

Goal: seccomp filters, ptrace inspects only what it must.

- [ ] Mon 5 Apr: Use SECCOMP_RET_TRACE to stop only on selected syscalls
- [ ] Tue 6 Apr: Handle PTRACE_EVENT_SECCOMP in the tracer loop
- [ ] Wed 7 Apr: Route path rules to ptrace and the rest to BPF
- [ ] Thu 8 Apr: Run the test matrix in hybrid mode
- [ ] Fri 9 Apr: Fix differences between the three modes
- [ ] Sat 10 Apr: Update the README with a mode comparison
- [ ] Sun 11 Apr: Write the changelog and tag v0.2.0

## Week 16: Benchmark harness (12 Apr to 18 Apr)

Goal: Overhead can be measured repeatably.

- [ ] Mon 12 Apr: Write a getpid loop microbenchmark
- [ ] Tue 13 Apr: Write file I/O and process-spawn benchmarks
- [ ] Wed 14 Apr: Build the runner: warm-up, repetitions, random order
- [ ] Thu 15 Apr: Record CPU, kernel, arch and commit with each result
- [ ] Fri 16 Apr: Compute median and confidence interval
- [ ] Sat 17 Apr: Add a make bench target
- [ ] Sun 18 Apr: Check run-to-run variance and fix noise sources

## Week 17: Benchmark results (19 Apr to 25 Apr)

Goal: An honest overhead comparison.

- [ ] Mon 19 Apr: Collect native, ptrace, seccomp and hybrid results
- [ ] Tue 20 Apr: Measure cost against policy size
- [ ] Wed 21 Apr: Profile the ptrace path and find the largest cost
- [ ] Thu 22 Apr: Apply one optimisation and measure before and after
- [ ] Fri 23 Apr: Plot the results
- [ ] Sat 24 Apr: Write docs/BENCHMARKS.md with method and caveats
- [ ] Sun 25 Apr: Put the headline result in the README

## Week 18: Python report: baseline (26 Apr to 2 May)

Goal: Clean runs become a model of normal behaviour.

- [ ] Mon 26 Apr: Set up the report package with tests
- [ ] Tue 27 Apr: Load and validate JSONL run logs
- [ ] Wed 28 Apr: Build syscall frequency profiles
- [ ] Thu 29 Apr: Extract syscall n-grams per process
- [ ] Fri 30 Apr: Save and load a baseline file
- [ ] Sat 1 May: Add committed fixtures in report/testdata
- [ ] Sun 2 May: Add a command line for building a baseline

## Week 19: Python report: detection (3 May to 9 May)

Goal: Unusual runs are flagged with reasons.

- [ ] Mon 3 May: Score runs by unseen n-grams
- [ ] Tue 4 May: Score runs by frequency distance
- [ ] Wed 5 May: Choose thresholds from held-out clean runs
- [ ] Thu 6 May: Explain each alert with the sequence that caused it
- [ ] Fri 7 May: Handle short runs and programs without a baseline
- [ ] Sat 8 May: Add tests with known clean and altered runs
- [ ] Sun 9 May: Document the method in docs/ANOMALY.md

## Week 20: Report output and evaluation (10 May to 16 May)

Goal: Detection quality is measured.

- [ ] Mon 10 May: Write a text summary report
- [ ] Tue 11 May: Write a self-contained HTML report
- [ ] Wed 12 May: Add a timeline of violations and anomalies
- [ ] Thu 13 May: Collect a labelled set of clean and misbehaving runs
- [ ] Fri 14 May: Measure false positive and detection rates
- [ ] Sat 15 May: Compare n-gram lengths and keep the best
- [ ] Sun 16 May: Write up the results, including the misses

## Week 21: Escape tests: files and network (17 May to 23 May)

Goal: Self-written programs try to break out.

- [ ] Mon 17 May: Write docs/THREAT_MODEL.md
- [ ] Tue 18 May: Try reading protected files through alternate syscalls
- [ ] Wed 19 May: Try symlink and /proc/self path tricks
- [ ] Thu 20 May: Try creating TCP, UDP and Unix sockets
- [ ] Fri 21 May: Try io_uring to bypass syscall filtering
- [ ] Sat 22 May: Try memfd_create with execveat
- [ ] Sun 23 May: Fix the gaps found and add each as a regression test

## Week 22: Escape tests: processes (24 May to 30 May)

Goal: Process tricks are contained.

- [ ] Mon 24 May: Try ptrace and process_vm_writev against the tracer
- [ ] Tue 25 May: Try sending signals to the tracer
- [ ] Wed 26 May: Try clone with unusual flags and unshare
- [ ] Thu 27 May: Try outliving the sandbox by daemonising
- [ ] Fri 28 May: Try 32-bit and x32 syscall entry on x86-64
- [ ] Sat 29 May: Fix the gaps found and add regression tests
- [ ] Sun 30 May: Publish an escape results table by mode

## Week 23: Resource limits and isolation (31 May to 6 Jun)

Goal: A target cannot exhaust the machine.

- [ ] Mon 31 May: Add CPU time and memory limits to the policy
- [ ] Tue 1 Jun: Add process count and file size limits
- [ ] Wed 2 Jun: Add a wall-clock timeout
- [ ] Thu 3 Jun: Close inherited file descriptors
- [ ] Fri 4 Jun: Clean the environment passed to the target
- [ ] Sat 5 Jun: Test limits with fork bomb and memory hog programs
- [ ] Sun 6 Jun: Document what limits do and do not guarantee

## Week 24: Robustness (7 Jun to 13 Jun)

Goal: Bad input cannot crash the sandbox.

- [ ] Mon 7 Jun: Build and test with AddressSanitizer and UBSan
- [ ] Tue 8 Jun: Fuzz the policy parser
- [ ] Wed 9 Jun: Fix parser bugs and keep the crashing inputs as tests
- [ ] Thu 10 Jun: Run a static analyser and fix real findings
- [ ] Fri 11 Jun: Test ptrace and allocation failure paths
- [ ] Sat 12 Jun: Run a long soak test and check for leaks
- [ ] Sun 13 Jun: Run sanitizers in CI

## Week 25: Documentation (14 Jun to 20 Jun)

Goal: Someone new can understand and run it.

- [ ] Mon 14 Jun: Finish ARCHITECTURE.md with a diagram
- [ ] Tue 15 Jun: Write a tutorial: sandbox a program in ten minutes
- [ ] Wed 16 Jun: Write a man page
- [ ] Thu 17 Jun: Review every example command on a clean VM
- [ ] Fri 18 Jun: Write a design decisions document
- [ ] Sat 19 Jun: Rewrite the README around the results
- [ ] Sun 20 Jun: Record a terminal demo

## Week 26: Release v1.0 (21 Jun to 27 Jun)

Goal: Finished, checked and tagged.

- [ ] Mon 21 Jun: Triage the remaining issues and choose what ships
- [ ] Tue 22 Jun: Fix the remaining release blockers
- [ ] Wed 23 Jun: Run the full matrix on both architectures
- [ ] Thu 24 Jun: Re-run benchmarks on the release candidate
- [ ] Fri 25 Jun: Tag v1.0.0-rc1 and test it from a fresh clone
- [ ] Sat 26 Jun: Fix release candidate problems and finish the changelog
- [ ] Sun 27 Jun: Tag v1.0.0 and list future work
