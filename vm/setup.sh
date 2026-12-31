#!/usr/bin/env bash
#
# Create and provision the Linux VM that SandboxLite is developed and tested in.
#
# Why a VM and not a container: SandboxLite installs its own seccomp-bpf filter.
# Docker's default seccomp profile only permits the seccomp(2) syscall for
# processes holding CAP_SYS_ADMIN, so inside a default container our Phase 5
# filter cannot be installed at all. A VM gives real root, a real kernel version
# to cite in benchmarks, working sysctls, and genuine isolation for the fork and
# mount escape tests. The Dockerfile still exists for anyone cloning the repo.
#
# This script is idempotent: re-running it is safe and is the normal way to
# repair a half-provisioned VM.

set -euo pipefail

VM_NAME="${VM_NAME:-sandboxlite}"
VM_CPUS="${VM_CPUS:-2}"
VM_MEM="${VM_MEM:-2G}"
VM_DISK="${VM_DISK:-10G}"
VM_IMAGE="${VM_IMAGE:-24.04}"

# Resolve the repo root from this script's location, so the script works no
# matter which directory it is invoked from.
REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MOUNT_POINT="/home/ubuntu/sandboxlite"

# build-essential  : gcc, make, libc headers
# libseccomp-dev   : headers + library for building the Phase 5 BPF filter and
#                    for resolving syscall names <-> numbers portably
# seccomp          : ships scmp_sys_resolver, handy for checking our name tables
# strace           : the oracle we validate the Phase 2 tracer against
# gcc-x86-64-linux-gnu : cross-compiler. We cannot RUN x86-64 code here, but we
#                    can prove the x86-64 arch layer still compiles, which
#                    catches most of the ways it would rot.
# libc6-dev-amd64-cross : the x86-64 libc headers and startup files. Only a
#                    recommended package of the compiler, so it has to be named
#                    here because we install with --no-install-recommends.
PACKAGES=(
  build-essential
  libseccomp-dev
  seccomp
  strace
  make
  git
  pkg-config
  python3
  gcc-x86-64-linux-gnu
  libc6-dev-amd64-cross
)

say()  { printf '\n==> %s\n' "$*"; }
warn() { printf '\n!!  %s\n' "$*" >&2; }
die()  { printf '\n!!  %s\n' "$*" >&2; exit 1; }

# ---------------------------------------------------------------- preflight ---

if ! command -v multipass >/dev/null 2>&1; then
  cat >&2 <<'MSG'

!!  multipass is not on your PATH.

    Install it first (one time, needs your admin password):

      sudo installer -pkg /path/to/multipass-1.17.0+mac-Darwin.pkg -target /

    Get the package from:
      https://github.com/canonical/multipass/releases/latest

    Verify it before installing:
      pkgutil --check-signature /path/to/multipass.pkg
    It should report: Canonical Group Limited (X4QN7LTP59)

    Then re-run this script.

MSG
  exit 1
fi

if ! multipass version >/dev/null 2>&1; then
  die "multipass is installed but the daemon is not responding.
    Try: sudo launchctl kickstart -k system/com.canonical.multipassd
    Then re-run this script."
fi

say "multipass $(multipass version | tr '\n' ' ')"

# ------------------------------------------------------------ create the VM ---

# `multipass info` exits non-zero for an unknown instance, which is how we test
# for existence without parsing human-readable output.
if multipass info "$VM_NAME" >/dev/null 2>&1; then
  state="$(multipass info "$VM_NAME" --format csv | awk -F, 'NR==2 {print $2}')"
  say "VM '$VM_NAME' already exists (state: $state)"
  if [ "$state" != "Running" ]; then
    say "starting '$VM_NAME'"
    multipass start "$VM_NAME"
  fi
else
  say "launching '$VM_NAME' (ubuntu $VM_IMAGE, ${VM_CPUS} cpu, $VM_MEM mem, $VM_DISK disk)"
  multipass launch "$VM_IMAGE" \
    --name "$VM_NAME" \
    --cpus "$VM_CPUS" \
    --memory "$VM_MEM" \
    --disk "$VM_DISK"
fi

# --------------------------------------------------------------- mount repo ---

# Keep editing on macOS with your normal editor; build and run inside Linux.
#
# Rather than inspecting `multipass info --format json` to see whether the mount
# already exists, just attempt it and read the error. Mounting twice is harmless
# and multipass says so plainly, whereas the JSON schema has moved between
# releases -- and getting that detection wrong would send you to System Settings
# to fix a problem you do not have.
say "mounting $REPO_DIR -> $VM_NAME:$MOUNT_POINT"
if mount_out="$(multipass mount "$REPO_DIR" "$VM_NAME:$MOUNT_POINT" 2>&1)"; then
  say "mounted"
elif printf '%s' "$mount_out" | grep -qiE 'already mounted|already exists'; then
  say "already mounted at $MOUNT_POINT"
else
  printf '%s\n' "$mount_out" >&2
  cat >&2 <<MSG

!!  The mount failed. This is the one predictable snag on macOS: multipassd
    needs permission to read your files.

    Fix it:
      System Settings -> Privacy & Security -> Full Disk Access
      Enable:  multipassd
      Then:    ./vm/setup.sh

    Fallback if that is not an option -- work against a clone inside the VM:
      multipass exec $VM_NAME -- git clone $REPO_DIR $MOUNT_POINT
    and push changes in with:
      multipass transfer <file> $VM_NAME:$MOUNT_POINT/<file>

MSG
  exit 1
fi

# A mount can succeed and still be unreadable: macOS may deny multipassd access to
# ~/Downloads, ~/Desktop or ~/Documents. `make vm-test` does not need it.
# Read a byte rather than using `test -r`, which reports success in that state.
# Capture the output instead of sending it to /dev/null: multipass 1.17.0 exec
# hangs on macOS when its stdout is /dev/null.
if ! mount_out="$(multipass exec "$VM_NAME" -- head -c 1 "$MOUNT_POINT/Makefile" 2>&1)"; then
  warn "the mount is not readable inside the VM. 'make vm-test' still works,
    because it copies the repo in. To work in the mount itself, give multipassd
    Full Disk Access in System Settings -> Privacy & Security."
fi

# ----------------------------------------------------------------- provision ---

say "installing packages (this takes a few minutes the first time)"
multipass exec "$VM_NAME" -- sudo DEBIAN_FRONTEND=noninteractive apt-get update -qq
multipass exec "$VM_NAME" -- sudo DEBIAN_FRONTEND=noninteractive \
  apt-get install -y -qq --no-install-recommends "${PACKAGES[@]}"

# ------------------------------------------------------------------- report ---

say "environment (record these next to any benchmark number)"
multipass exec "$VM_NAME" -- bash -lc '
  printf "  kernel      : %s\n" "$(uname -srm)"
  printf "  distro      : %s\n" "$(. /etc/os-release && echo "$PRETTY_NAME")"
  printf "  gcc         : %s\n" "$(gcc -dumpfullversion 2>/dev/null || gcc --version | head -1)"
  printf "  libseccomp  : %s\n" "$(pkg-config --modversion libseccomp 2>/dev/null || echo "not found")"
  printf "  python3     : %s\n" "$(python3 --version 2>&1)"
  printf "  ptrace_scope: %s\n" "$(cat /proc/sys/kernel/yama/ptrace_scope 2>/dev/null || echo "no yama")"
'

say "ready"
cat <<MSG

  Build and run the checks:
    make vm-test

  Or work inside the VM directly:
    make vm-shell
    cd $MOUNT_POINT && make check

MSG
