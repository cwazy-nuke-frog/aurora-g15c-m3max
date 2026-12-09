# AArch64 Apple Silicon (Aurora Silicon)
# Based on the asahi-alarm linux-asahi package by Jos Dehaes and Matthias Kurz.
#
# Aurora Silicon maintain a fork of the Asahi kernel carrying DisplayPort
# alt-mode and USB4 support for external monitors, variable refresh rate, and
# the ISP and AOP drivers. Those changes touch device trees, the type-C stack
# and DRM, so they cannot ship as a module: this is a whole alternative kernel
# for Macs on the Omarchy edge channel. It reaches rc and stable only after
# cold-boot qualification on M1 and M2.

# 7.3 on the aurora-silicon base, for the edge channel only. The first real
# 7.3 release number: it sorts above the 0testedge builds and above
# 7.2.11.aurora16. The kernel release is 7.3.0-1-1-ARCH.
_auroraver=7.3.0
_aurorarel=1
pkgrel=21

# Immutable pin on omacom/linux-aurora, tag aurora-7.3.0-1 (branch
# carry/aurora-7.3): aurora-silicon/linux integration/aurora at 00cbc67d1a0c,
# plus our open aurora-silicon/linux PRs #2145 to #2156 and #2199, and the
# omacom carries listed in carry.toml at omacom/linux-aurora 8ca67c75ff52
# (integration/aurora-7.3): the M3 Air Touch ID data-ready line, brcmfmac ring
# completions, and the M1 xART-pin port of omacom/linux-aurora #486 and #506.
# aurora-silicon/linux#1598 is upstream now. Each carry drops out when its
# upstream PR merges. The GPU driver is named "aurora", so it needs the
# matching mesa-aurora.
_commit=3058cc5cccb9764f7c1a664e1a3b3ae8920d23b9

# Any m1n1 1.6.1 loads these device trees. The Neo's own Stage 2 comes from the
# image, so the floor stays where M1 and M2 users' m1n1-aurora already meets it.
_m1n1_version=1.6.1

# The oldest Mesa that opens this kernel's "aurora" GPU driver (edgeC); the
# tested pairing is mesa-aurora 26.3.0_devel.20261122.232644.e705eca833f. Without
# aurora_dri.so, which mesa-aurora before edgeB2 lacks, the desktop cannot
# start. A conflict, not a dependency, so a headless install is not made to
# pull Mesa in.
_mesa_version=1:26.3.0_devel.20261120.232519.fb3b11e121c

pkgbase=linux-aurora
_srcname=linux
_kernelname=${pkgbase#linux}
_desc="AArch64 Apple Silicon (Aurora kernel)"
pkgver="${_auroraver}.aurora${_aurorarel}"
arch=('aarch64')
groups=('omarchy-platform-apple-silicon')
url="https://github.com/omacom/linux-aurora"
license=('GPL2')

makedepends=(
  base-devel bc dtc kmod libelf pahole cpio perl rustup clang llvm lld clang18 llvm18 lld18
  tar xz xmlto python git patch
)
options=('!strip')
source=(validate-config.py configure.sh "linux::git+https://github.com/omacom/linux-aurora.git#commit=${_commit}"
        rust-toolchain.toml bindgen-kernel.py config
        0001-t6034-pmp-agx-request.patch
        0002-j516m-fan-manual-control.patch
        0003-j516m-speaker-amp-config.patch
        0004-g15-hang-owner-and-recovery-stats.patch
        0005-g15-failed-vm-and-collateral-recovery.patch
        0006-g15-alternate-uncached-allocator-sets.patch
        0007-g15-answer-pb-growth-during-recovery-drain.patch
        0008-g15-drain-kill-before-failstop.patch
        0009-g15-no-publish-after-same-pass-vm-failure.patch
        0010-g15-recovery-keeps-posted-pb-blocks.patch
        0011-g15-diag-pb-dump.patch
        0012-g15-diag-runtime-settle.patch
        0014-g15-reinit-gap-after-recovery-drain.patch
        0015-g15-pb-refuse-above-experiment.patch
        0016-g15-pb-refuse-above-default-on.patch
        0017-g15-diag-compute-dump-and-reseed.patch
        0018-g15-test-globals-set-and-compute-deadline.patch
        0019-g15-test-runtime-deadline.patch
        0020-g15-compute-pool-table-entry-count.patch
        0021-g15-host-halt-for-unended-hangs.patch
        0022-g15-host-halt-timeout-and-test-switch-scope.patch)
sha256sums=('aca7420a18139474da62a81c77fc6e5c3f25001f872b6e11e18605cd892aa4c3'
            'b95c0f0ddf106f3861e0e62a746af6a881fb8e0f356a892961f9e86062877400'
            'SKIP'
            '443a9c4613172ea352f49b114818a1d75ab048ec4bd2d75b388a7ab3a8a1f046'
            '84a03d5fea19cae243c89f50c1736c639622d25d4d1de8d7d53ebd8f603c0f62'
            '79b7568178529c796850389bd49781e76b22c9209dba7ea993a76a8208cfdc03'
            'eeb1d47957125091cf41574053f56d0310a34be36478fab663ad9209c9ff564f'
            '491d3360590424a09ea8249bedb8bb1c1483ba2e83b2f15682b1b4e1f508db66'
            'ad7bb6eaa519e535610ca9527d453339a2fdec63602d69e3013ef7926fef73ec'
            '31f451917357a72896542fabafa47c2ad9ef4b064d03975b7c0d56bdd59d9a42'
            'aa56ef5167cd376aa8bb2303c78d4f05e9a62e67fbc184ec4eff7e71939f87cf'
            '841663c1d30f5fd505d4085ad5c300d099d52712d6c0978de05a8427889f62b1'
            'cee5ede47d0bed92ce289ac0254d276ebe05dfe09da5aa456de0cce8bb7a9d6d'
            '3e717f150eb657252076dc0fbf136378b613e36cc1b37e0f342d5605bd4ab5c6'
            '56d9e445e691993996fd21835bfe016dfe9bc17f7e47c2e352a5777066d2d64d'
            'fd336a9891bbb0334e2325e796e40644307a6ac4fac17437586e2e74cae1bfe9'
            'd5a8ec92b8196ae90f4a41f22dcb548874218a692793bc26ffe822c218683e3a'
            '0c5f5f17cf8be539cd218f3f1349abbd3c7a2854301eb31c802d44f7f70ec99b'
            'd6401a536d1df1163d8601f15a3156a7800dc811b922e1e4c8c98b04f40c80a3'
            '1688aa4b2e69f2287a8f87ef5d379611d6266025d152ccdc9302fe61130f687d'
            '6cc6de239c793b256cfb9fee95ac4fad8de9f6d9ca63fefa4259f03f2c00d8aa'
            'f845ecc799e213c19aa87d3ecd420b9cda86c9ac171ea779b6da4e37c620e8c1'
            'c81cfb3ad9f84c45cb89a5dac52b847033f50896d1b63a420d46d713a178e0e4'
            '022416ae8741fab64a9a3d822c14559bd765dac2b180df41fd8d99c8acc1a4e6'
            '02af7e53d748c26755fc4738a2517df48dce3a517e199cf6b0911c9e0eb38506'
            '7340e280999474ac1149438737878d2e91bd085ed4b2cb4896d910a2f1be0e01'
            'f05cef8fe3517bac097840c764588a9a4895d3cf3dfb6e96915db44c81e90cef')

# Kbuild takes ARCH literally and knows arm64, not aarch64.
export ARCH=arm64
export KBUILD_BUILD_HOST=archlinux
export KBUILD_BUILD_USER=$pkgbase
export KBUILD_BUILD_TIMESTAMP="$(date -Ru${SOURCE_DATE_EPOCH:+d @$SOURCE_DATE_EPOCH})"

# Kbuild assigns BINDGEN itself, so an environment-only value is ignored.
# Supply the wrapper and its real tool in every makepkg phase, not just prepare.
_make() {
  AURORA_BINDGEN_REAL="$srcdir/private-bindgen/rust-bindgen-0.73.2/target/release/bindgen" \
    RUSTFMT="$(rustup which --toolchain 1.99.0 rustfmt)" \
    LIBCLANG_PATH="${AURORA_LIBCLANG_PATH:-/usr/lib/llvm18/lib}" \
    RUSTUP_TOOLCHAIN=1.85.0 make LLVM="${AURORA_LLVM:-/usr/lib/llvm18/bin/}" \
    BINDGEN="$srcdir/bindgen-kernel.py" LOCALVERSION= "$@"
}

_check_kernelrelease() {
  [[ $1 == *-ARCH ]] || {
    echo "Kernel release must end in -ARCH for boot-bundle DTB discovery: $1" >&2
    return 1
  }
}

prepare() {
  cd $_srcname

  echo "Setting version..."
  echo "-$_aurorarel-$pkgrel" > localversion.10-pkgrel

  local src
  for src in "${source[@]}"; do
    src="${src%%::*}"
    src="${src##*/}"
    [[ $src = *.patch ]] || continue
    echo "Applying patch $src..."
    patch -Np1 < "../$src"
  done

  echo "Pinning the Rust toolchain..."
  cp ../rust-toolchain.toml .

  # ALARM's clang18, llvm18 and lld18 install their tools under this prefix only.
  export LLVM="${AURORA_LLVM:-/usr/lib/llvm18/bin/}"
  local clang_command="clang${LLVM}"
  [[ $LLVM != */ ]] || clang_command="${LLVM}clang"
  "$clang_command" --version | head -1 | grep -Eq 'clang version 18\.' || {
    echo 'linux-aurora requires the qualified LLVM 18 build environment' >&2; return 1;
  }
  # Bindgen's checked output and the compatibility adapter need formatted Rust.
  rustup toolchain install 1.99.0 --profile minimal --component rustfmt
  RUSTUP_TOOLCHAIN=1.99.0 RUSTFMT="$(rustup which --toolchain 1.99.0 rustfmt)" \
    python3 tools/aurora-bindgen/build.py --output-dir "$srcdir/private-bindgen"
  export AURORA_BINDGEN_REAL="$srcdir/private-bindgen/rust-bindgen-0.73.2/target/release/bindgen"
  export RUSTUP_TOOLCHAIN=1.85.0
  rustup toolchain install 1.85.0 --profile minimal --component rust-src
  # Keep shared kexec support: apple_piodma_lock_transition() in
  # pcie-apple-piodma-diag.c acquires the kernel kexec blocker before Neo radio
  # admission retains DMA/firmware ownership. Both kexec
  # load APIs and execution reject while that blocker is held.
  # Keep config's -ARCH suffix: omarchy-mac-boot and update-m1n1 discover
  # device trees under /lib/modules/*-ARCH.
  source ../configure.sh
  configure_kernel "$PWD/.." "$PWD/build/base" || return
  _make O="$PWD/build/base" prepare
  _make -s O="$PWD/build/base" kernelrelease > build/base/version

  _check_kernelrelease "$(<build/base/version)"
  echo "Prepared $pkgbase version $(<build/base/version)"
}

build() {
  cd $_srcname
  echo "Building base..."
  export LLVM="${AURORA_LLVM:-/usr/lib/llvm18/bin/}" RUSTUP_TOOLCHAIN=1.85.0
  export AURORA_BINDGEN_REAL="$srcdir/private-bindgen/rust-bindgen-0.73.2/target/release/bindgen"
  _make O="$PWD/build/base" -j"${OMARCHY_BUILD_JOBS:-10}" Image modules dtbs
}

check() {
  cd $_srcname
  python -I tools/aurora-sep/tests/test_extract_mesa_calibration.py
}

_package_kernel() {
  pkgdesc="The $pkgdesc kernel and modules"
  depends=(coreutils kmod initramfs $2 "m1n1>=$_m1n1_version")
  optdepends=('crda: to set the correct wireless channels of your country'
              'linux-firmware: firmware images needed for some devices'
              'python: extract-mesa-calibration, for Touch ID')
  # No generic linux provide: on a shared aarch64 repository it would compete
  # with linux-aarch64 for any dependency on linux.
  provides=(WIREGUARD-MODULE linux-asahi=${pkgver})
  conflicts=(linux-asahi "mesa-aurora<$_mesa_version" "vulkan-aurora<$_mesa_version")

  local kernver="$(<$O/version)"
  local modulesdir="$pkgdir/usr/lib/modules/$kernver"

  echo "Installing boot image..."
  # systemd expects to find the kernel here to allow hibernation
  # https://github.com/systemd/systemd/commit/edda44605f06a41fb86b7ab8128dcf99161d2344
  install -Dm644 "$O"/arch/arm64/boot/Image "$modulesdir/vmlinuz"

  # Used by mkinitcpio to name the kernel
  echo "$1" | install -Dm644 /dev/stdin "$modulesdir/pkgbase"

  echo "Installing modules..."
  _make O="$O" INSTALL_MOD_PATH="$pkgdir/usr" INSTALL_MOD_STRIP=1 modules_install

  echo "Installing device trees..."
  install -Dt "$modulesdir/dtbs" "$O"/arch/arm64/boot/dts/apple/*.dtb

  # Touch ID needs this Mac's Mesa calibration, which the SEP driver loads as
  # firmware. The extractor ships with the kernel it was written for, at a path
  # of its own, so the platform package can run it without carrying a copy.
  echo "Installing the Mesa calibration extractor..."
  install -Dm755 tools/aurora-sep/extract-mesa-calibration.py \
    "$pkgdir/usr/lib/linux-aurora/extract-mesa-calibration"

  # remove build and source links
  rm -f "$modulesdir"/{source,build}
}

_package() {
  cd $_srcname
  export O="$PWD/build/base"
  _package_kernel "$pkgbase"
}

_package-headers() {
  pkgdesc="Headers and scripts for building modules for the $pkgdesc kernel"
  depends=(pahole)
  provides=(linux-asahi-headers=${pkgver})
  conflicts=(linux-asahi-headers)

  KARCH=arm64

  cd $_srcname
  O=build/base
  local builddir="$pkgdir/usr/lib/modules/$(<${O}/version)/build"

  echo "Installing build files..."
  install -Dt "$builddir" -m644 $O/.config Makefile $O/Module.symvers $O/System.map \
    localversion.* $O/version $O/vmlinux
  install -Dt "$builddir/kernel" -m644 kernel/Makefile
  cp -t "$builddir" -a scripts $O/scripts

  # required when STACK_VALIDATION is enabled
  #install -Dt "$builddir/tools/objtool" tools/objtool/objtool

  # required when DEBUG_INFO_BTF_MODULES is enabled
  if grep -qx 'CONFIG_DEBUG_INFO_BTF=y' "$O/.config"; then
    [[ -x $O/tools/bpf/resolve_btfids/resolve_btfids ]] || {
      echo 'BTF is enabled but resolve_btfids was not built' >&2; return 1;
    }
    install -Dt "$builddir/tools/bpf/resolve_btfids" "$O/tools/bpf/resolve_btfids/resolve_btfids"
  fi

  echo "Installing headers..."
  cp -t "$builddir" -a include $O/include

  install -Dt "${builddir}/arch/${KARCH}" -m644 arch/${KARCH}/Makefile
  install -Dt "${builddir}/arch/${KARCH}/kernel" -m644 $O/arch/${KARCH}/kernel/asm-offsets.s
  cp -t "${builddir}/arch/${KARCH}" -a arch/${KARCH}/include $O/arch/${KARCH}/include

  install -Dt "$builddir/drivers/md" -m644 drivers/md/*.h
  install -Dt "$builddir/net/mac80211" -m644 net/mac80211/*.h

  # https://bugs.archlinux.org/task/13146
  install -Dt "$builddir/drivers/media/i2c" -m644 drivers/media/i2c/msp3400-driver.h

  # https://bugs.archlinux.org/task/20402
  install -Dt "$builddir/drivers/media/usb/dvb-usb" -m644 drivers/media/usb/dvb-usb/*.h
  install -Dt "$builddir/drivers/media/dvb-frontends" -m644 drivers/media/dvb-frontends/*.h
  install -Dt "$builddir/drivers/media/tuners" -m644 drivers/media/tuners/*.h

  # https://bugs.archlinux.org/task/71392
  install -Dt "$builddir/drivers/iio/common/hid-sensors" -m644 drivers/iio/common/hid-sensors/*.h

  echo "Installing KConfig files..."
  find . -name 'Kconfig*' -exec install -Dm644 {} "$builddir/{}" \;

  echo "Installing unstripped VDSO..."
  _make O="$O" INSTALL_MOD_PATH="$pkgdir/usr" vdso_install link=

  echo "Removing unneeded architectures..."
  local arch
  for arch in "$builddir"/arch/*/; do
    [[ $arch = */${KARCH}/ ]] && continue
    echo "Removing $(basename "$arch")"
    rm -r "$arch"
  done

  echo "Removing documentation..."
  rm -r "$builddir/Documentation"

  echo "Removing broken symlinks..."
  find -L "$builddir" -type l -printf 'Removing %P\n' -delete

  echo "Removing loose objects..."
  find "$builddir" -type f -name '*.o' -printf 'Removing %P\n' -delete

  echo "Removing cmd files..."
  find "$builddir" -type f -name '*.cmd' -printf 'Removing %P\n' -delete

  echo "Stripping build tools..."
  local file
  while read -rd '' file; do
    case "$(file --no-sandbox -bi "$file")" in
      application/x-sharedlib\;*)      # Libraries (.so)
        strip -v $STRIP_SHARED "$file" ;;
      application/x-archive\;*)        # Libraries (.a)
        strip -v $STRIP_STATIC "$file" ;;
      application/x-executable\;*)     # Binaries
        strip -v $STRIP_BINARIES "$file" ;;
      application/x-pie-executable\;*) # Relocatable binaries
        strip -v $STRIP_SHARED "$file" ;;
    esac
  done < <(find "$builddir" -type f -perm -u+x ! -name vmlinux -print0)

  echo "Stripping vmlinux..."
  strip -v $STRIP_STATIC "$builddir/vmlinux"

  echo "Adding symlink..."
  mkdir -p "$pkgdir/usr/src"
  ln -sr "$builddir" "$pkgdir/usr/src/$pkgbase"

}

pkgname=("$pkgbase" "$pkgbase-headers")
for _p in "${pkgname[@]}"; do
  eval "package_$_p() {
    $(declare -f "_package${_p#$pkgbase}")
    _package${_p#$pkgbase}
  }"
done

# vim:set ts=8 sts=2 sw=2 et:
