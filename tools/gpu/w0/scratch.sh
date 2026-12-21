# prints a kernel's private memory, registers, spills: scratch.sh <binary>
set -e; D=$(mktemp -d /mnt/gaming/modlists/Projects/_tuning/gpu-plan/w0/tmp/sc.XXXX); cp "$1" $D/b; cd $D
/mnt/gaming/modlists/Projects/_tools/rocm-7.2.4/root/opt/rocm-7.2.4/llvm/bin/llvm-objcopy --dump-section .hip_fatbin=fat b /dev/null 2>/dev/null || true
/mnt/gaming/modlists/Projects/_tools/rocm-7.2.4/root/opt/rocm-7.2.4/llvm/bin/clang-offload-bundler --type=o --targets=hipv4-amdgcn-amd-amdhsa--gfx1101 --input=fat --output=dev.o --unbundle
/mnt/gaming/modlists/Projects/_tools/rocm-7.2.4/root/opt/rocm-7.2.4/llvm/bin/llvm-readelf --notes dev.o | awk '/\.name: +[_a-zA-Z0-9]+$/{n=$2} /private_segment_fixed_size/{p=$2} /sgpr_spill/{ss=$2} /\.symbol:/{sy=$2} /vgpr_count/{v=$2} /vgpr_spill/{print sy, "private", p, "vgpr", v, "vspill", $2}'
rm -r $D
