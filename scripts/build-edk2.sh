#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Build minimal Little Magic NX3 (S905X3 / SM1) EDK2 UEFI Shell image.
set -euo pipefail

project_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
target=${1:-RELEASE}
edk2_root="${project_root}/third_party/edk2"
edk2_platforms_root="${project_root}/third_party/edk2-platforms"
gen_dir="${project_root}/out/generated"
dts="${project_root}/Platform/LittleMagic/Nx3/DeviceTree/nx3-minimal.dts"
dtb="${gen_dir}/nx3-minimal.dtb"

case "${target}" in
  DEBUG|RELEASE) ;;
  *) echo "usage: $0 [DEBUG|RELEASE]" >&2; exit 2 ;;
esac

command -v dtc >/dev/null
command -v aarch64-linux-gnu-gcc >/dev/null

mkdir -p "${gen_dir}" "${project_root}/out/${target}"
dtc -I dts -O dtb -o "${dtb}" "${dts}"

export WORKSPACE="${edk2_root}"
export PACKAGES_PATH="${project_root}:${edk2_root}:${project_root}/third_party:${edk2_platforms_root}"
export GCC_AARCH64_PREFIX=aarch64-linux-gnu-

if [[ ! -x "${edk2_root}/BaseTools/Source/C/bin/GenFv" ]]; then
  make -C "${edk2_root}/BaseTools" -j"$(nproc)"
fi

# shellcheck disable=SC1091
set +u
source "${edk2_root}/edksetup.sh" BaseTools
set -u

build \
  -a AARCH64 \
  -t GCC \
  -b "${target}" \
  -p Platform/LittleMagic/Nx3/Nx3.dsc \
  -D "NX3_DTB_FILE=${dtb}" \
  -n "$(nproc)"

fd="${edk2_root}/Build/LittleMagicNx3-AARCH64/${target}_GCC/FV/NX3_EFI.fd"
test -s "${fd}"
cp "${fd}" "${project_root}/out/${target}/NX3_EFI.fd"
sha256sum "${project_root}/out/${target}/NX3_EFI.fd"
