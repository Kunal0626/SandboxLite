#!/usr/bin/env bash
#
# Checks that `make cross-x86_64` passes when it should and fails when it should.
#
# The target's whole job is to fail when the x86-64 arch layer rots, and nobody
# ever runs what it builds. So a target that always passed would look exactly
# like a working one. Each case below breaks a scratch copy of the source in one
# way and requires both a non-zero exit and the reason we expected, because a
# build that fails for some other reason proves nothing.
#
# Run it from the repo root in Linux: make cross-test

set -euo pipefail

CC_X86="${X86_64_CC:-x86_64-linux-gnu-gcc}"
BIN=build/x86_64/arch-probe

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
failures=0

pass() { printf '  %-44s ok\n' "$1"; }
fail() {
  printf '  %-44s FAIL: %s\n' "$1" "$2"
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
build() {
  env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL \
    make -C "$work/tree" cross-x86_64 "X86_64_CC=$1" >"$work/log" 2>&1
}

# expect_failure NAME COMPILER PATTERN
expect_failure() {
  if build "$2"; then
    fail "$1" "the build succeeded"
  elif ! grep -q -- "$3" "$work/log"; then
    fail "$1" "it failed, but without '$3'"
  elif [ -e "$work/tree/$BIN" ]; then
    fail "$1" "it left a binary behind"
  else
    pass "$1"
  fi
}

# Edit a source file, and stop if the edit matched nothing: a case that breaks
# nothing would otherwise be reported as a fault in the Makefile.
break_source() {
  sed "$2" "$work/tree/$1" >"$work/edited"
  if cmp -s "$work/edited" "$work/tree/$1"; then
    echo "cross_x86_64.sh: '$2' no longer matches $1" >&2
    exit 1
  fi
  cp "$work/edited" "$work/tree/$1"
}

fresh
if ! build "$CC_X86"; then
  fail "unmodified source builds" "the build failed"
elif ! LC_ALL=C readelf -h "$work/tree/$BIN" | grep -q 'Machine:.*X86-64'; then
  fail "unmodified source builds" "the output is not an x86-64 binary"
else
  pass "unmodified source builds an x86-64 binary"
fi

fresh
break_source src/arch_x86_64.c 's/r->r10;/r->x3;/'
expect_failure "a register x86-64 does not have" "$CC_X86" "no member named"

fresh
# static and unused, so that it compiles cleanly and only the link can fail.
break_source src/arch_x86_64.c \
  's/^long sl_retval(/__attribute__((unused)) static long old_retval(/'
expect_failure "a function missing from the layer" "$CC_X86" \
  "undefined reference to .sl_retval"

fresh
break_source src/arch.h 's/^long          sl_retval(const sl_regs \*r);/int sl_retval(const sl_regs *r);/'
expect_failure "a signature that disagrees with arch.h" "$CC_X86" "conflicting types"

fresh
break_source src/arch_x86_64.c 's/^	return SL_ARCH_NAME;/	int unused; return SL_ARCH_NAME;/'
expect_failure "a compiler warning" "$CC_X86" "Werror"

fresh
expect_failure "no cross-compiler installed" "no-such-gcc" "No x86-64 compiler"

# A compiler that is present but cannot find any header, which is what Ubuntu's
# cross-compiler package gives you without its recommended packages.
printf '#!/bin/sh\nexec %s -nostdinc "$@"\n' "$CC_X86" >"$work/bare-gcc"
chmod +x "$work/bare-gcc"
fresh
expect_failure "a cross-compiler without libc headers" "$work/bare-gcc" \
  "no x86-64 C library headers"

if [ "$failures" -gt 0 ]; then
  printf '\ncross-test: %d case(s) FAILED\n' "$failures"
  exit 1
fi
printf '\ncross-test: all cases passed\n'
