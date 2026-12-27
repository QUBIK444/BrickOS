# ============================================================================
# Makefile di BrickOS (sta in build/local.os.build.tools)
# ============================================================================
# Linux/WSL:  make -C build/local.os.build.tools
#             make -C build/local.os.build.tools run
# Windows:    usa build\local.os.build.tools\build.ps1 o, meglio, BrickOS\brickos.ps1
#
# Albero:
#   build/local.os.build.files/    contenuto che entra in disk.img
#   build/local.os.build.tools/  script e questo Makefile
#   disk.img             immagine prodotta (nella radice di BrickOS)
#
# Il kernel e' diviso per aree. Ogni cartella e' un percorso di include.
# ============================================================================

ROOT    = ../..
CONTENT = $(ROOT)/build/local.os.build.files
TOOLS   = $(ROOT)/build/local.os.build.tools
KERNEL  = $(CONTENT)/kernel

CC  = gcc
LD  = ld
OC  = objcopy
ASM = nasm
PY  = python3

KERNEL_DIRS = boot common video memory interrupt keyboard disk filesystem shell
INCLUDES    = $(addprefix -I$(KERNEL)/,$(KERNEL_DIRS))

CFLAGS  = -m32 -std=c11 -ffreestanding -fno-pic -fno-stack-protector \
          -Wall -Wextra -O2 -fno-builtin $(INCLUDES)
LDFLAGS = -m elf_i386 --no-warn-rwx-segments -T $(KERNEL)/link.ld

C_SRCS = boot/kernel.c common/string.c video/vga.c memory/gdt.c \
         interrupt/idt.c interrupt/isr.c interrupt/pic.c interrupt/timer.c \
         keyboard/keyboard.c disk/ata.c filesystem/fs.c shell/shell.c
ASM_SRCS = avvio/start.asm interrupt/isr_stubs.asm

KERNEL_OBJS = $(addprefix $(KERNEL)/,$(C_SRCS:.c=.o) $(ASM_SRCS:.asm=.o))

CONTENT_FILES = $(shell find $(KERNEL) $(CONTENT)/tools/shell-tools \
                          $(CONTENT)/files $(CONTENT)/docs $(CONTENT)/hardware \
                          $(CONTENT)/config -type f)

.PHONY: all run image clean

all: $(ROOT)/disk.img

$(KERNEL)/interrupt/isr_stubs.asm: $(TOOLS)/gen_isr.py
	$(PY) $<

$(CONTENT)/tools/boot-tools/stage1.bin: $(CONTENT)/tools/boot-tools/stage1.asm
	$(ASM) -f bin -o $@ $<

$(CONTENT)/tools/boot-tools/stage2.bin: $(CONTENT)/tools/boot-tools/stage2.asm
	$(ASM) -f bin -o $@ $<

$(KERNEL)/interrupt/isr_stubs.o: $(KERNEL)/interrupt/isr_stubs.asm
	$(ASM) -f elf32 -o $@ $<

$(KERNEL)/%.o: $(KERNEL)/%.asm
	$(ASM) -f elf32 -o $@ $<

$(KERNEL)/%.o: $(KERNEL)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(KERNEL)/kernel.elf: $(KERNEL_OBJS) $(KERNEL)/link.ld
	$(LD) $(LDFLAGS) -o $@ $(KERNEL_OBJS)

$(KERNEL)/kernel.bin: $(KERNEL)/kernel.elf
	$(OC) -O binary $< $@

# L'immagine raw e' l'unico disco: QEMU la usa direttamente.
$(ROOT)/disk.img: $(CONTENT)/tools/boot-tools/stage1.bin \
                  $(CONTENT)/tools/boot-tools/stage2.bin \
                  $(KERNEL)/kernel.bin $(CONTENT)/include.txt \
                  $(TOOLS)/mkimage.py $(CONTENT_FILES)
	$(PY) $(TOOLS)/mkimage.py $@

image: $(ROOT)/disk.img

run: $(ROOT)/disk.img
	qemu-system-i386 -drive file=$(ROOT)/disk.img,format=raw -boot c -monitor none

clean:
	find $(KERNEL) -name '*.o' -delete
	rm -f $(KERNEL)/kernel.elf $(KERNEL)/kernel.bin \
	      $(CONTENT)/tools/boot-tools/*.bin $(ROOT)/disk.img
