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

.PHONY: all run clean $(BROWSER_BIN)

all: $(IMAGE) $(DATA_DISK)

../hello.bin: ../hello.asm
	nasm -f bin $< -o $@

# Сборка браузера через его build.sh
$(BROWSER_BIN):
	cd ../browser && ./build.sh

# Сборка пользовательских приложений и WM
USER_BINS = ../user/bin/sh.elf ../user/bin/ls.elf ../user/bin/fetch.elf ../user/bin/calc.elf ../user/bin/run.elf ../user/wm/wm.elf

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

../user/wm/wm.elf: ../user/wm/wm.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/wm/wm.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/wm/wm.o -o $@

# Упаковка hello.bin, browser.bin, user tools и wm.elf в data.img
$(DATA_DISK): ../hello.bin $(BROWSER_BIN) $(USER_BINS)
	python3 ../pack.py $(DATA_DISK) ../hello.bin $(BROWSER_BIN) $(USER_BINS)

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

run: $(IMAGE) $(DATA_DISK)
	qemu-system-x86_64 \
		-drive file=$(DATA_DISK),format=raw,index=0,media=disk \
		-cdrom $(IMAGE) -m 256M -cpu qemu64 \
		-netdev user,id=net0 \
		-device e1000,netdev=net0 \
		-object filter-dump,id=f1,netdev=net0,file=net.pcap \
		-serial stdio

clean:
	rm -f *.bin *.o *.elf *.iso *.img ../hello.bin net.pcap
	rm -f ../browser/*.o ../browser/*.bin
	rm -rf isodir limine.conf
