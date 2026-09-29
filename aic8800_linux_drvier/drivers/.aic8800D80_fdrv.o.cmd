savedcmd_aic8800D80_fdrv.o := ld -m elf_x86_64 -z noexecstack --no-warn-rwx-segments   -r -o aic8800D80_fdrv.o @aic8800D80_fdrv.mod  ; /usr/lib/modules/7.2.6-arch2-1/build/tools/objtool/objtool --hacks=jump_label --hacks=noinstr --hacks=skylake --ibt --prefix=16 --orc --retpoline --rethunk --sls --static-call --uaccess  --link  --module aic8800D80_fdrv.o

aic8800D80_fdrv.o: $(wildcard /usr/lib/modules/7.2.6-arch2-1/build/tools/objtool/objtool)
