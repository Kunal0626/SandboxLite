# Reference environment for SandboxLite.
#
# This is the environment a stranger cloning the repo gets, and the one CI
# builds, so it is the operational definition of "reproducible" for this project.
#
# Native architecture only, deliberately: there is no --platform here and you
# should not add one. ptrace(2) does not work under qemu-user emulation, so a
# linux/amd64 image on Apple Silicon fails in confusing ways rather than useful
# ones. On an arm64 host this builds an arm64 image; in CI on an x86-64 runner it
# builds an x86-64 image. That is how both arch layers get exercised.
#
# Running it needs two flags that are documented in the Makefile's docker-test
# target and in docs/ARCHITECTURE.md:
#   --cap-add=SYS_PTRACE
#   --security-opt seccomp=unconfined   (Docker's own profile blocks seccomp(2))
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

# libseccomp-dev : build the Phase 5 BPF filter, resolve syscall names portably
# seccomp        : scmp_sys_resolver, for cross-checking our name tables
# strace         : the oracle the Phase 2 tracer is validated against
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential \
      libseccomp-dev \
      seccomp \
      strace \
      make \
      python3 \
      pkg-config \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /work
COPY . /work

CMD ["make", "check"]
