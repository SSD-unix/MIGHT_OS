# Пути для поиска исходников
VPATH = ../kernel:../kernel/apps:../drivers:../boot:..

# Включаем все файлы C, исключая старый VGA screen.c
RAW_C_SOURCES = $(wildcard ../kernel/*.c ../kernel/apps/*.c ../drivers/*.c ../*.c)
C_SOURCES = $(filter-out ../drivers/screen.c ../drivers/window_manager.c ../kernel/apps/nano.c, $(RAW_C_SOURCES))

# В OBJ добавляем context_switch.o, syscall_isr.o
OBJ = kernel_entry.o logo.o context_switch.o syscall_isr.o $(notdir $(C_SOURCES:.c=.o))

CC = gcc
LD = gcc

# Заменили -mno-sse на -msse2 для поддержки SIMD/SSE2 в flip_framebuffer
# Добавили -mno-red-zone для предотвращения порчи стека прерываниями в x86_64
CFLAGS = -g -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-pie -msse2 -mno-red-zone
LDFLAGS = -m64 -nostdlib -no-pie -T ../linker.ld

IMAGE = might.iso
DATA_DISK = data.img
BROWSER_BIN = ../browser/browser.bin
WALLPAPER_DIR = wallpapers
WALLPAPER_BMPS = $(addprefix $(WALLPAPER_DIR)/,NEWYORK.BMP YEREVAN.BMP SHANGHAI.BMP MOSCOW.BMP)
WALLPAPER ?=
PACK_INPUTS = ../hello.bin $(BROWSER_BIN) $(USER_BINS) $(WALLPAPER_BMPS) $(if $(WALLPAPER),$(WALLPAPER))

.PHONY: all run clean $(BROWSER_BIN)

all: $(IMAGE) $(DATA_DISK) might-run-test.img might-run-final.img

../hello.bin: ../hello.asm
	nasm -f bin $< -o $@

# Сборка браузера через его build.sh
$(BROWSER_BIN):
	cd ../browser && ./build.sh

# Сборка пользовательских приложений и WM
USER_BINS = ../user/bin/sh.elf ../user/bin/ls.elf ../user/bin/fetch.elf ../user/bin/calc.elf \
	../user/bin/run.elf ../user/bin/about.elf ../user/bin/fm.elf ../user/bin/cat.elf \
	../user/bin/rm.elf ../user/bin/mkdir.elf ../user/bin/touch.elf ../user/bin/cp.elf \
	../user/bin/mv.elf ../user/bin/clear.elf ../user/wm/wm.elf

../user/lib/crt0.o: ../user/lib/crt0.asm
	nasm -f elf64 $< -o $@

../user/bin/sh.elf: ../user/bin/sh.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/sh.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/sh.o -o $@

../user/bin/ls.elf: ../user/bin/ls.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/ls.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/ls.o -o $@

../user/bin/fetch.elf: ../user/bin/fetch.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/fetch.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/fetch.o -o $@

../user/bin/calc.elf: ../user/bin/calc.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/calc.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/calc.o -o $@

../user/bin/run.elf: ../user/bin/run.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/run.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/run.o -o $@

../user/bin/about.elf: ../user/bin/about.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/about.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/about.o -o $@

../user/bin/fm.elf: ../user/bin/fm.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/fm.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/fm.o -o $@

../user/bin/%.elf: ../user/bin/%.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/$*.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/$*.o -o $@

../user/wm/wm.elf: ../user/wm/wm.c ../user/wm/icons.h ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/wm/wm.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/wm/wm.o -o $@

$(WALLPAPER_DIR)/.stamp: ../assets/generate_wallpapers.py
	mkdir -p $(WALLPAPER_DIR)
	python3 ../assets/generate_wallpapers.py $(WALLPAPER_DIR)
	touch $@

$(WALLPAPER_BMPS): $(WALLPAPER_DIR)/.stamp
	@test -f $@ || python3 ../assets/generate_wallpapers.py $(WALLPAPER_DIR)

# Упаковка пользовательских Ring 3 приложений и ресурсов в MIGHT FS.
$(DATA_DISK) might-run-test.img might-run-final.img: ../pack.py $(PACK_INPUTS)
	@test -f $@ || python3 ../pack.py $@ $(PACK_INPUTS)

kernel.bin: $(OBJ)
	$(LD) $(LDFLAGS) -o $@ $^

kernel_entry.o: ../boot/kernel_entry.asm
	nasm -f elf64 $< -o $@

logo.o: ../boot/logo.asm ../boot/logo.raw
	nasm -I../boot/ -f elf64 $< -o $@

context_switch.o: ../kernel/context_switch.asm
	nasm -f elf64 $< -o $@

syscall_isr.o: ../kernel/syscall_isr.asm
	nasm -f elf64 $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(IMAGE): kernel.bin
	@echo "=> Создаём ISO с графическим режимом..."
	mkdir -p isodir/boot/limine
	cp kernel.bin isodir/boot/
	cp /usr/share/limine/limine-bios.sys isodir/boot/limine/ 2>/dev/null || true
	cp /usr/share/limine/limine-bios-cd.bin isodir/boot/limine/ 2>/dev/null || true
	cp /usr/share/limine/limine-uefi-cd.bin isodir/boot/limine/ 2>/dev/null || true

	@echo 'timeout: 0' > limine.conf
	@echo '' >> limine.conf
	@echo '/MIGHT OS 1.1' >> limine.conf
	@echo '    protocol: multiboot2' >> limine.conf
	@echo '    kernel_path: boot():/boot/kernel.bin' >> limine.conf
	@echo '    resolution: 1366x768x32' >> limine.conf

	cp limine.conf isodir/limine.conf
	cp limine.conf isodir/boot/limine.conf
	cp limine.conf isodir/boot/limine/limine.conf
	rm -f limine.conf

	xorriso -as mkisofs -b boot/limine/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		--efi-boot boot/limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		isodir -o $(IMAGE)
	rm -rf isodir
	@echo "=> Внедряем MBR-загрузчик Limine..."
	limine bios-install $(IMAGE) 2>/dev/null || true
	@echo "=> Готово! Образ $(IMAGE) собран."

run: $(IMAGE) might-run-test.img
	qemu-system-x86_64 \
		-drive file=might-run-test.img,format=raw,index=0,media=disk \
		-cdrom $(IMAGE) -m 256M -cpu qemu64 \
		-netdev user,id=net0 \
		-device e1000,netdev=net0 \
		-object filter-dump,id=f1,netdev=net0,file=net.pcap \
		-serial stdio

clean:
	rm -f *.bin *.o *.elf *.iso *.img ../hello.bin net.pcap
	rm -f ../browser/*.o ../browser/*.bin ../user/bin/*.o ../user/bin/*.elf ../user/wm/*.o ../user/wm/*.elf
	rm -rf isodir limine.conf $(WALLPAPER_DIR)
