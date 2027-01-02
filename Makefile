# SandboxLite build rules.
#
# Scope note: Phase 1 builds only the arch probe and the toy test programs. The
# `sandboxlite` binary itself arrives in Phase 2. This file is kept honest about
# what actually exists rather than listing targets that do not build yet.
#
# Why the platform guard exists: this project is ptrace(2) and seccomp-bpf from
# top to bottom, and neither of those exists on Darwin. One clear sentence beats
# forty "sys/ptrace.h: No such file or directory" errors.

CC       ?= cc
CFLAGS   ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic -Wshadow -Wvla \
            -Wstrict-prototypes -Wmissing-prototypes
CPPFLAGS += -D_GNU_SOURCE
LDFLAGS  ?=

BUILD := build
BIN   := $(BUILD)/bin

# Darwin spells this silicon "arm64"; Linux spells it "aarch64". Normalise to
# one name, because the arch layer filename and the docs are keyed off it.
MACHINE := $(shell uname -m)
ifeq ($(MACHINE),x86_64)
ARCH := x86_64
else ifeq ($(MACHINE),aarch64)
ARCH := aarch64
else ifeq ($(MACHINE),arm64)
ARCH := aarch64
else
ARCH := unsupported
endif

ARCH_SRC  := src/arch_$(ARCH).c
PROBE_SRC := src/arch_probe.c $(ARCH_SRC)
PROBE_BIN := $(BIN)/arch-probe

PROG_SRC := $(wildcard tests/progs/*.c)
PROG_BIN := $(patsubst tests/progs/%.c,$(BIN)/%,$(PROG_SRC))

# The x86-64 arch layer cannot run on an aarch64 machine, but it can be built
# there. X86_64_CC is separate from CC so that overriding one leaves the other
# alone. On an x86-64 Ubuntu host the same name is the native compiler.
X86_64_CC        ?= x86_64-linux-gnu-gcc
X86_64_PROBE_SRC := src/arch_probe.c src/arch_x86_64.c
X86_64_PROBE_BIN := $(BUILD)/x86_64/arch-probe

# Host-side VM plumbing. These targets run on macOS, so they must not depend on
# the platform guard below.
VM_NAME ?= sandboxlite

.DEFAULT_GOAL := all

.PHONY: all check clean help arch platform cross-x86_64 x86_64-cc cross-test probe-test \
        vm-up vm-shell vm-test vm-destroy docker-build docker-test

all: platform $(PROBE_BIN) $(PROG_BIN)
	@echo "built: $(PROBE_BIN) $(PROG_BIN)"

# Refuse early and legibly rather than failing deep inside the compiler.
platform:
	@if [ "$$(uname -s)" != "Linux" ]; then \
	  printf '\n  SandboxLite does not build on %s.\n\n' "$$(uname -s)"; \
	  printf '  It is built on ptrace(2) and seccomp-bpf, which are Linux-only.\n'; \
	  printf '  Everything runs inside the Linux VM instead:\n\n'; \
	  printf '    ./vm/setup.sh     # one-time: create and provision the VM\n'; \
	  printf '    make vm-test      # build and run the checks inside it\n'; \
	  printf '    make vm-shell     # get a shell inside it\n\n'; \
	  exit 1; \
	fi
	@if [ "$(ARCH)" = "unsupported" ]; then \
	  printf '\n  No arch layer for machine "%s".\n' "$(MACHINE)"; \
	  printf '  Supported: x86_64, aarch64. See src/arch.h.\n\n'; \
	  exit 1; \
	fi

arch:
	@echo "uname -m  : $(MACHINE)"
	@echo "arch layer: $(ARCH_SRC)"

$(BIN):
	mkdir -p $(BIN)

$(PROBE_BIN): $(PROBE_SRC) src/arch.h | $(BIN)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(PROBE_SRC) $(LDFLAGS)

$(BIN)/%: tests/progs/%.c | $(BIN)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $< $(LDFLAGS)

# Phase 1's definition of "working": the arch layer reads the registers it
# claims to, a toy program runs to completion, and seccomp-bpf filters work here.
check: all
	@echo "== arch-probe =="
	./$(PROBE_BIN)
	@echo
	@echo "== hello (untraced) =="
	./$(BIN)/hello
	@echo
	@echo "== seccomp_install =="
	./$(BIN)/seccomp_install
	@echo
	@echo "all Phase 1 checks passed"

# Check that `make check` fails when the arch layer is wrong, not just that it passes.
probe-test: platform
	@echo "== probe-test =="
	./tests/probe_mutations.sh

# Compile and link the probe against the x86-64 arch layer, without running it.
#
# This proves that the layer still matches arch.h and the x86-64 system headers.
# It does not prove that it reads the right registers: only running the probe on
# x86-64 does that. ptrace does not work under qemu-user, so emulating it here
# is not an option.
#
# -Werror because nobody reads the output of a build whose program never runs.
cross-x86_64: platform $(X86_64_PROBE_BIN)
	@echo "cross-built, not run: $(X86_64_PROBE_BIN)"

x86_64-cc:
	@command -v $(X86_64_CC) >/dev/null 2>&1 || { \
	  printf '\n  No x86-64 compiler: %s not found.\n' "$(X86_64_CC)"; \
	  printf '  Re-run ./vm/setup.sh, or on Ubuntu:\n'; \
	  printf '    sudo apt-get install gcc-x86-64-linux-gnu libc6-dev-amd64-cross\n\n'; \
	  exit 1; \
	}
	@echo '#include <sys/types.h>' | $(X86_64_CC) -E -x c - >/dev/null 2>&1 || { \
	  printf '\n  %s has no x86-64 C library headers.\n' "$(X86_64_CC)"; \
	  printf '  Re-run ./vm/setup.sh, or on Ubuntu:\n'; \
	  printf '    sudo apt-get install libc6-dev-amd64-cross\n\n'; \
	  exit 1; \
	}

$(X86_64_PROBE_BIN): $(X86_64_PROBE_SRC) src/arch.h | x86_64-cc
	mkdir -p $(@D)
	$(X86_64_CC) $(CFLAGS) -Werror $(CPPFLAGS) -o $@ $(X86_64_PROBE_SRC) $(LDFLAGS)

# Check that cross-x86_64 fails when the layer is broken, not just that it passes.
cross-test: platform x86_64-cc
	@echo "== cross-x86_64 =="
	X86_64_CC='$(X86_64_CC)' ./tests/cross_x86_64.sh

clean:
	$(RM) -r $(BUILD)

vm-up:
	./vm/setup.sh

vm-shell:
	multipass shell $(VM_NAME)

# Copies the working tree into a fresh temporary directory in the VM rather than
# using the multipass mount: macOS privacy controls can leave the mount present
# but unreadable when the repo is under ~/Downloads, ~/Desktop or ~/Documents.
# Ubuntu clears /tmp when the VM boots.
vm-test:
	COPYFILE_DISABLE=1 tar --no-xattrs --exclude ./.git --exclude ./build -cf - . | \
	  multipass exec $(VM_NAME) -- bash -c 'set -e; \
	    dir=$$(mktemp -d /tmp/sandboxlite.XXXXXX); tar -xf - -C "$$dir"; \
	    echo "testing in $$dir"; make -C "$$dir" check probe-test cross-test'

vm-destroy:
	multipass delete --purge $(VM_NAME)

docker-build:
	docker build -t sandboxlite:dev .

# --cap-add=SYS_PTRACE: lets the tracer attach to its own children under
#   Docker's reduced capability set.
# --security-opt seccomp=unconfined: Docker's own default seccomp profile only
#   permits the seccomp(2) syscall for processes holding CAP_SYS_ADMIN, so
#   without this our Phase 5 filter cannot be installed at all. Documented in
#   docs/ARCHITECTURE.md -- it is the price of demonstrating a sandbox inside a
#   sandbox.
docker-test: docker-build
	docker run --rm --cap-add=SYS_PTRACE --security-opt seccomp=unconfined \
	  sandboxlite:dev make check

help:
	@printf 'Targets (run on the macOS host):\n'
	@printf '  vm-up        create + provision the Ubuntu VM (one time)\n'
	@printf '  vm-test      build and run checks inside the VM\n'
	@printf '  vm-shell     shell into the VM\n'
	@printf '  vm-destroy   delete the VM\n'
	@printf '  docker-test  build and run checks in a container\n'
	@printf '\nTargets (run inside Linux):\n'
	@printf '  all          build arch-probe and the test programs\n'
	@printf '  check        run the Phase 1 checks\n'
	@printf '  probe-test   check that make check catches a wrong arch layer\n'
	@printf '  arch         show which arch layer was selected\n'
	@printf '  cross-x86_64 compile the x86-64 arch layer without running it\n'
	@printf '  cross-test   check that cross-x86_64 catches a broken arch layer\n'
	@printf '  clean        remove build output\n'
