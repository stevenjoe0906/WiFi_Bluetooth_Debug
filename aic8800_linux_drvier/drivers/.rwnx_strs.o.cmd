savedcmd_rwnx_strs.o := gcc -Wp,-MMD,./.rwnx_strs.o.d -nostdinc -I/usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include -I/usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/generated -I/usr/lib/modules/7.2.6-arch2-1/build/include -I/usr/lib/modules/7.2.6-arch2-1/build/include -I/usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/uapi -I/usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/generated/uapi -I/usr/lib/modules/7.2.6-arch2-1/build/include/uapi -I/usr/lib/modules/7.2.6-arch2-1/build/include/generated/uapi -include /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler-version.h -include /usr/lib/modules/7.2.6-arch2-1/build/include/linux/kconfig.h -include /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler_types.h -D__KERNEL__ -fshort-wchar -funsigned-char -fno-common -fno-PIE -fno-strict-aliasing -std=gnu11 -fms-extensions -mno-sse -mno-mmx -mno-sse2 -mno-3dnow -mno-avx -mno-sse4a -fcf-protection=branch -fno-jump-tables -m64 -falign-jumps=1 -falign-loops=1 -mno-80387 -mno-fp-ret-in-387 -mpreferred-stack-boundary=3 -mskip-rax-setup -march=x86-64 -mtune=generic -mno-red-zone -mcmodel=kernel -mstack-protector-guard-reg=gs -mstack-protector-guard-symbol=__ref_stack_chk_guard -Wno-sign-compare -fno-asynchronous-unwind-tables -mindirect-branch=thunk-extern -mindirect-branch-register -mindirect-branch-cs-prefix -mfunction-return=thunk-extern -fno-jump-tables -mharden-sls=all -fpatchable-function-entry=16,16 -fno-delete-null-pointer-checks -O2 -fno-allow-store-data-races -fstack-protector-strong -ftrivial-auto-var-init=zero -fzero-init-padding-bits=all -fno-stack-clash-protection -fdiagnostics-show-context=2 -pg -mrecord-mcount -mfentry -DCC_USING_FENTRY -fmin-function-alignment=16 -fstrict-flex-arrays=3 -fno-strict-overflow -fno-stack-check -fconserve-stack -fno-builtin-wcslen -Wall -Wextra -Wundef -Werror=implicit-function-declaration -Werror=implicit-int -Werror=return-type -Werror=strict-prototypes -Wno-format-security -Wno-trigraphs -Wno-frame-address -Wno-address-of-packed-member -Wmissing-declarations -Wmissing-prototypes -Wframe-larger-than=2048 -Wno-main -Wno-type-limits -Wno-dangling-pointer -Wvla-larger-than=1 -Wno-pointer-sign -Wcast-function-type -Wno-unterminated-string-initialization -Wno-array-bounds -Wno-stringop-overflow -Wno-alloc-size-larger-than -Wimplicit-fallthrough=5 -Werror=date-time -Werror=incompatible-pointer-types -Werror=designated-init -Wenum-conversion -Wunused -Wno-unused-but-set-variable -Wno-unused-const-variable -Wno-packed-not-aligned -Wno-format-overflow -Wno-format-truncation -Wno-stringop-truncation -Wno-override-init -Wno-missing-field-initializers -Wno-shift-negative-value -Wno-maybe-uninitialized -Wno-sign-compare -Wno-unused-parameter -g -gdwarf-5 -DCONFIG_RWNX_DEBUGFS -DCONFIG_RWNX_UM_HELPER_DFLT=\""/dini/dini_bin/rwnx_umh.sh"\" -DNX_VIRT_DEV_MAX=4 -DNX_REMOTE_STA_MAX_FOR_OLD_IC=32 -DNX_REMOTE_STA_MAX=32 -DNX_MU_GROUP_MAX=62 -DNX_TXDESC_CNT=64 -DNX_TX_MAX_RATES=4 -DNX_CHAN_CTXT_CNT=3 -DCONFIG_START_FROM_BOOTROM -DCONFIG_VRF_DCDC_MODE -DCONFIG_COEX -DCONFIG_RWNX_FULLMAC -I/usr/lib/modules/7.2.6-arch2-1/build -I/usr/lib/modules/7.2.6-arch2-1/build/./. -I/usr/lib/modules/7.2.6-arch2-1/build/././../aic8800_bsp -DCONFIG_AIC_FW_PATH=\"\" -DCONFIG_RWNX_RADAR -DCONFIG_RWNX_MON_DATA -DCONFIG_RWNX_DBG -DCONFIG_RFTEST -DDEFAULT_COUNTRY_CODE=""\"00""\" -DUSE_5G -DCONFIG_SUPPORT_REALTIME_CHANGE_MAC -DCONFIG_FILTER_TCP_ACK -DCONFIG_ONE_TXQ -DCONFIG_CACHE_GUARD -DAICWF_PCIE_SUPPORT -DCONFIG_USER_MAX=1 -DNX_TXQ_CNT=5 -DAICWF_RX_REORDER -DAICWF_ARP_OFFLOAD -DCONFIG_DOWNLOAD_FW -DCONFIG_RX_NETIF_RECV_SKB -DCONFIG_USB_BT -DAIC_TRACE_INCLUDE_PATH=./.  -DMODULE  -DKBUILD_BASENAME='"rwnx_strs"' -DKBUILD_MODNAME='"aic8800D80_fdrv"' -D__KBUILD_MODNAME=aic8800D80_fdrv -c -o rwnx_strs.o rwnx_strs.c  

source_rwnx_strs.o := rwnx_strs.c

deps_rwnx_strs.o := \
    $(wildcard include/config/RWNX_FULLMAC) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler-version.h \
    $(wildcard include/config/CC_VERSION_TEXT) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/kconfig.h \
    $(wildcard include/config/CPU_BIG_ENDIAN) \
    $(wildcard include/config/BOOGER) \
    $(wildcard include/config/FOO) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler_types.h \
    $(wildcard include/config/DEBUG_INFO_BTF) \
    $(wildcard include/config/PAHOLE_HAS_BTF_TAG) \
    $(wildcard include/config/FUNCTION_ALIGNMENT) \
    $(wildcard include/config/CC_HAS_SANE_FUNCTION_ALIGNMENT) \
    $(wildcard include/config/X86_64) \
    $(wildcard include/config/ARM64) \
    $(wildcard include/config/LD_DEAD_CODE_DATA_ELIMINATION) \
    $(wildcard include/config/LTO_CLANG) \
    $(wildcard include/config/HAVE_ARCH_COMPILER_H) \
    $(wildcard include/config/KCSAN) \
    $(wildcard include/config/CC_HAS_ASSUME) \
    $(wildcard include/config/CC_HAS_COUNTED_BY) \
    $(wildcard include/config/FORTIFY_SOURCE) \
    $(wildcard include/config/UBSAN_BOUNDS) \
    $(wildcard include/config/CC_HAS_COUNTED_BY_PTR) \
    $(wildcard include/config/CC_HAS_MULTIDIMENSIONAL_NONSTRING) \
    $(wildcard include/config/CFI) \
    $(wildcard include/config/ARCH_USES_CFI_GENERIC_LLVM_PASS) \
    $(wildcard include/config/CC_HAS_BROKEN_COUNTED_BY_REF) \
    $(wildcard include/config/CC_HAS_ASM_INLINE) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler-context-analysis.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler_attributes.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler-gcc.h \
    $(wildcard include/config/ARCH_USE_BUILTIN_BSWAP) \
    $(wildcard include/config/SHADOW_CALL_STACK) \
    $(wildcard include/config/KCOV) \
    $(wildcard include/config/CC_HAS_TYPEOF_UNQUAL) \
  /usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/asm/percpu_types.h \
    $(wildcard include/config/SMP) \
    $(wildcard include/config/CC_HAS_NAMED_AS) \
    $(wildcard include/config/USE_X86_SEG_SUPPORT) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/asm-generic/percpu_types.h \
  lmac_msg.h \
    $(wildcard include/config/RWNX_FHOST) \
    $(wildcard include/config/MCU_MESSAGE) \
  lmac_mac.h \
    $(wildcard include/config/HE_FOR_OLD_KERNEL) \
    $(wildcard include/config/VHT_FOR_OLD_KERNEL) \
  lmac_types.h \
    $(wildcard include/config/RWNX_TL4) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/generated/uapi/linux/version.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/types.h \
    $(wildcard include/config/HAVE_UID16) \
    $(wildcard include/config/UID16) \
    $(wildcard include/config/ARCH_DMA_ADDR_T_64BIT) \
    $(wildcard include/config/PHYS_ADDR_T_64BIT) \
    $(wildcard include/config/64BIT) \
    $(wildcard include/config/ARCH_32BIT_USTAT_F_TINODE) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/linux/types.h \
  /usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/generated/uapi/asm/types.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/asm-generic/types.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/asm-generic/int-ll64.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/asm-generic/int-ll64.h \
  /usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/uapi/asm/bitsperlong.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/asm-generic/bitsperlong.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/asm-generic/bitsperlong.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/linux/posix_types.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/stddef.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/linux/stddef.h \
  /usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/asm/posix_types.h \
    $(wildcard include/config/X86_32) \
  /usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/uapi/asm/posix_types_64.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/asm-generic/posix_types.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/bits.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/vdso/bits.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/vdso/const.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/linux/const.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/linux/bits.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/build_bug.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/compiler.h \
    $(wildcard include/config/TRACE_BRANCH_PROFILING) \
    $(wildcard include/config/PROFILE_ALL_BRANCHES) \
    $(wildcard include/config/OBJTOOL) \
  /usr/lib/modules/7.2.6-arch2-1/build/arch/x86/include/generated/asm/rwonce.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/asm-generic/rwonce.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/kasan-checks.h \
    $(wildcard include/config/KASAN_GENERIC) \
    $(wildcard include/config/KASAN_SW_TAGS) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/kcsan-checks.h \
    $(wildcard include/config/KCSAN_WEAK_MEMORY) \
    $(wildcard include/config/KCSAN_IGNORE_ATOMICS) \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/overflow.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/limits.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/uapi/linux/limits.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/vdso/limits.h \
  /usr/lib/modules/7.2.6-arch2-1/build/include/linux/const.h \

rwnx_strs.o: $(deps_rwnx_strs.o)

$(deps_rwnx_strs.o):
