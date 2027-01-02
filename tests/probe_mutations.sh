#!/usr/bin/env bash
#
# Checks that `make check` fails when the arch layer reads or writes the wrong
# register, or when a test program finds a problem.
#
# CI trusts the exit status of `make check` and nobody reads the output of a
# passing run. So each case below puts one realistic mistake into a scratch copy
# of the source and requires both a non-zero exit and the check that should have
# caught it.
#
# Run it from the repo root in Linux: make probe-test

set -euo pipefail

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
failures=0

pass() { printf '  %-52s ok\n' "$1"; }
fail() {
  printf '  %-52s FAIL: %s\n' "$1" "$2"
  sed 's/^/      /' "$work/log"
  failures=$((failures + 1))
}

# Start each case from an unmodified copy, with nothing built.
fresh() {
  rm -rf "$work/tree"
  mkdir "$work/tree"
  cp -R Makefile src tests "$work/tree/"
}

# Drop MAKEFLAGS so options given to the outer make do not leak into these runs.
# The time limit is for a broken layer that leaves the probe waiting forever.
check() {
  env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL \
    timeout 60 make -C "$work/tree" check >"$work/log" 2>&1
}

# expect_failure NAME FILE SED_EXPRESSION PATTERN
expect_failure() {
  fresh
  # Stop if the edit matched nothing: a case that breaks nothing would otherwise
  # be reported as a fault in the probe.
  sed "$3" "$work/tree/$2" >"$work/edited"
  if cmp -s "$work/edited" "$work/tree/$2"; then
    echo "probe_mutations.sh: '$3' no longer matches $2" >&2
    exit 1
  fi
  cp "$work/edited" "$work/tree/$2"

  if check; then
    fail "$1" "make check passed"
  elif ! grep -q -- "$4" "$work/log"; then
    fail "$1" "it failed, but without '$4'"
  else
    pass "$1"
  fi
}

fresh
if check; then
  pass "unmodified source passes"
else
  fail "unmodified source passes" "make check failed"
fi

expect_failure "a test program that exits with an error" \
  tests/progs/hello.c 's/return 0;/return 3;/' 'hello\] Error 3\|check\] Error 3'

expect_failure "a seccomp filter that blocks nothing" \
  tests/progs/seccomp_install.c 's/SECCOMP_RET_ERRNO | EPERM/SECCOMP_RET_ALLOW/' \
  'filtered getppid returned'

expect_failure "a seccomp filter that the kernel rejects" \
  tests/progs/seccomp_install.c 's/SYS_getppid, 0, 1)/SYS_getppid, 0, 9)/' \
  'seccomp(2): Invalid argument'

case "$(uname -m)" in
x86_64)
  layer=src/arch_x86_64.c

  # The kernel puts -ENOSYS (-38) in rax before the entry stop, so this mistake
  # is already visible there and not only once the return value has arrived.
  expect_failure "the syscall number read from rax" "$layer" \
    's/return (long)r->orig_rax;/return (long)r->rax;/' \
    'nr @entry  *got 0xffffffffffffffda .*FAIL'

  expect_failure "argument 3 read from rcx" "$layer" \
    's/return r->r10;/return r->rcx;/' 'arg3 .*FAIL'

  expect_failure "a new syscall number written to rax" "$layer" \
    's/r->orig_rax = (unsigned long long)nr;/r->rax = (unsigned long long)nr;/' \
    '^    retval .*FAIL'

  # Cancelling still works here, so the child sees what the kernel returns for a
  # cancelled call when the tracer does not replace it: ENOSYS, which is 0x26.
  expect_failure "a new return value written to rdx" "$layer" \
    's/r->rax = (unsigned long long)v;/r->rdx = (unsigned long long)v;/' \
    'child saw errno  *got 0x26 .*FAIL'
  ;;
aarch64)
  layer=src/arch_aarch64.c

  expect_failure "the syscall number read from x0" "$layer" \
    's/return (long)r->regs\[8\];/return (long)r->regs[0];/' 'nr @exit .*FAIL'

  expect_failure "arguments read one register too high" "$layer" \
    's/return (unsigned long)r->regs\[n\];/return (unsigned long)r->regs[n + 1];/' \
    'arg3 .*FAIL'

  expect_failure "a new syscall number written only to x8" "$layer" \
    's/if (ptrace(PTRACE_SETREGSET, pid, (void \*)NT_ARM_SYSTEM_CALL, &iov) == -1)/r->regs[8] = (unsigned long long)nr; if (sl_regs_set(pid, r) == -1)/' \
    '^    retval .*FAIL'

  expect_failure "a new return value written to x1" "$layer" \
    's/r->regs\[0\] = (unsigned long long)v;/r->regs[1] = (unsigned long long)v;/' \
    'child saw retval .*FAIL'
  ;;
*)
  echo "probe_mutations.sh: no cases for $(uname -m)" >&2
  exit 1
  ;;
esac

if [ "$failures" -gt 0 ]; then
  printf '\nprobe-test: %d case(s) FAILED\n' "$failures"
  exit 1
fi
printf '\nprobe-test: all cases passed\n'
