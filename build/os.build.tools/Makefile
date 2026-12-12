# ============================================================================
# Makefile di BrickOS (sta in build/os.build.tools)
# ============================================================================
# Linux/WSL:  make -C build/os.build.tools
#             make -C build/os.build.tools run
# Windows:    usa build\os.build.tools\build.ps1 o, meglio, BrickOS\brickos.ps1
#
# Albero:
#   build/buildfiles/    contenuto che entra in disk.img
#   build/os.build.tools/  script e questo Makefile
#   disk.img             immagine prodotta (nella radice di BrickOS)
# ============================================================================

ROOT    = ../..
CONTENT = $(ROOT)/build/buildfiles
TOOLS   = $(ROOT)/build/os.build.tools

CC  = gcc
LD  = ld
OC  = objcopy
ASM = nasm
PY  = python3

CFLAGS  = -m32 -std=c11 -ffreestanding -fno-pic -fno-stack-protector \
          -Wall -Wextra -O2 -fno-builtin
LDFLAGS = -m elf_i386 -T $(CONTENT)/kernel/link.ld

KERNEL_NAMES = kernel isr vga string gdt idt pic timer keyboard ata fs shell
KERNEL_OBJS  = $(CONTENT)/kernel/start.o $(CONTENT)/kernel/isr_stubs.o \
               $(addprefix $(CONTENT)/kernel/,$(addsuffix .o,$(KERNEL_NAMES)))

CONTENT_FILES = $(shell find $(CONTENT)/kernel $(CONTENT)/tools/shell-tools \
                          $(CONTENT)/files $(CONTENT)/docs $(CONTENT)/hardware \
                          $(CONTENT)/config -type f)

.PHONY: all run image clean

all: $(ROOT)/disk.img

$(CONTENT)/kernel/isr.asm: $(TOOLS)/gen_isr.py
	$(PY) $<

$(CONTENT)/tools/boot-tools/stage1.bin: $(CONTENT)/tools/boot-tools/stage1.asm
	$(ASM) -f bin -o $@ $<

$(CONTENT)/tools/boot-tools/stage2.bin: $(CONTENT)/tools/boot-tools/stage2.asm
	$(ASM) -f bin -o $@ $<

$(CONTENT)/kernel/isr_stubs.o: $(CONTENT)/kernel/isr.asm
	$(ASM) -f elf32 -o $@ $<

$(CONTENT)/kernel/%.o: $(CONTENT)/kernel/%.asm
	$(ASM) -f elf32 -o $@ $<

$(CONTENT)/kernel/%.o: $(CONTENT)/kernel/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(CONTENT)/kernel/kernel.elf: $(KERNEL_OBJS) $(CONTENT)/kernel/link.ld
	$(LD) $(LDFLAGS) -o $@ $(KERNEL_OBJS)

$(CONTENT)/kernel/kernel.bin: $(CONTENT)/kernel/kernel.elf
	$(OC) -O binary $< $@

# L'immagine raw e' l'unico disco: QEMU la usa direttamente.
$(ROOT)/disk.img: $(CONTENT)/tools/boot-tools/stage1.bin \
                  $(CONTENT)/tools/boot-tools/stage2.bin \
                  $(CONTENT)/kernel/kernel.bin $(CONTENT)/include.txt \
                  $(TOOLS)/mkimage.py $(CONTENT_FILES)
	$(PY) $(TOOLS)/mkimage.py $@

image: $(ROOT)/disk.img

run: $(ROOT)/disk.img
	qemu-system-i386 -drive file=$(ROOT)/disk.img,format=raw -boot c -monitor none

clean:
	rm -f $(CONTENT)/kernel/*.o $(CONTENT)/kernel/kernel.elf $(CONTENT)/kernel/kernel.bin \
	      $(CONTENT)/tools/boot-tools/*.bin $(ROOT)/disk.img
