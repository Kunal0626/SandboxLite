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

# Host-side VM plumbing. These targets run on macOS, so they must not depend on
# the platform guard below.
VM_NAME ?= sandboxlite

.DEFAULT_GOAL := all

.PHONY: all check clean help arch platform \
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
# claims to, and a traced toy program still runs to completion.
check: all
	@echo "== arch-probe =="
	./$(PROBE_BIN)
	@echo
	@echo "== hello (untraced) =="
	./$(BIN)/hello
	@echo
	@echo "all Phase 1 checks passed"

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
	    echo "testing in $$dir"; make -C "$$dir" check'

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
	@printf '  arch         show which arch layer was selected\n'
	@printf '  clean        remove build output\n'
