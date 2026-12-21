#!/usr/bin/env bash
# tools/gpu/w0/hip.sh <5|7> <hipcc args...> -- one road to both compilers: 5 = the system's hipcc 5.7 (clang 17), 7 = AMD's ROCm 7.2.4 unpacked
# (not installed) in ROCM7. A program linked with 7 carries an rpath to that folder's runtime, so it runs with no environment.
set -euo pipefail
ROCM7="${ROCM7:-/mnt/gaming/modlists/Projects/_tools/rocm-7.2.4/root/opt/rocm-7.2.4}"
v="$1"; shift
case "$v" in
    5) exec /usr/bin/hipcc --offload-arch=gfx1101 "$@" ;;
    7) export HIP_LIB_PATH="$ROCM7/lib" ROCM_PATH="$ROCM7" HIP_PATH="$ROCM7" HIP_CLANG_PATH="$ROCM7/llvm/bin" DEVICE_LIB_PATH="$ROCM7/amdgcn/bitcode"
       link=(); for a in "$@"; do [[ "$a" == -c || "$a" == -S || "$a" == -E ]] && link=(skip); done; [[ ${#link[@]} == 0 ]] && link=("-L$ROCM7/lib" "-Wl,-rpath,$ROCM7/lib") || link=()
       exec "$ROCM7/bin/hipcc" --rocm-path="$ROCM7" -isystem "$ROCM7/include" --offload-arch=gfx1101 "$@" "${link[@]}" ;;
    *) echo "hip.sh: 5 or 7" >&2; exit 2 ;;
esac
