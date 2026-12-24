# Пути для поиска исходников
VPATH = ../kernel:../kernel/apps:../drivers:../net:../boot:..

# Включаем все файлы C, исключая старый VGA screen.c
RAW_C_SOURCES = $(wildcard ../kernel/*.c ../kernel/apps/*.c ../drivers/*.c ../*.c)
C_SOURCES = $(filter-out ../drivers/screen.c ../drivers/window_manager.c ../kernel/apps/nano.c, $(RAW_C_SOURCES))

# В OBJ добавляем context_switch.o, syscall_isr.o
OBJ = kernel_entry.o logo.o context_switch.o syscall_isr.o $(notdir $(C_SOURCES:.c=.o))

LWIP_DIR = ../lib/lwip/src
LWIP_SOURCES = \
	$(LWIP_DIR)/core/def.c $(LWIP_DIR)/core/dns.c $(LWIP_DIR)/core/inet_chksum.c \
	$(LWIP_DIR)/core/init.c $(LWIP_DIR)/core/ip.c $(LWIP_DIR)/core/mem.c \
	$(LWIP_DIR)/core/memp.c $(LWIP_DIR)/core/netif.c $(LWIP_DIR)/core/pbuf.c \
	$(LWIP_DIR)/core/raw.c $(LWIP_DIR)/core/stats.c $(LWIP_DIR)/core/sys.c \
	$(LWIP_DIR)/core/tcp.c $(LWIP_DIR)/core/tcp_in.c $(LWIP_DIR)/core/tcp_out.c \
	$(LWIP_DIR)/core/timeouts.c $(LWIP_DIR)/core/udp.c \
	$(LWIP_DIR)/core/ipv4/dhcp.c $(LWIP_DIR)/core/ipv4/etharp.c \
	$(LWIP_DIR)/core/ipv4/icmp.c $(LWIP_DIR)/core/ipv4/ip4.c \
	$(LWIP_DIR)/core/ipv4/ip4_addr.c $(LWIP_DIR)/core/ipv4/ip4_frag.c \
	$(LWIP_DIR)/netif/ethernet.c
NETD_LWIP_OBJ = $(foreach source,$(LWIP_SOURCES),../user/bin/netd_lwip_$(notdir $(source:.c=.o)))

CC = gcc
LD = gcc

# Заменили -mno-sse на -msse2 для поддержки SIMD/SSE2 в flip_framebuffer
# Добавили -mno-red-zone для предотвращения порчи стека прерываниями в x86_64
CFLAGS = -g -ffreestanding -std=c99 -Wall -m64 -nostdlib -fstack-protector-strong -mstack-protector-guard=global -fno-pie -msse2 -mno-red-zone \
	-I../net -I$(LWIP_DIR)/include
LDFLAGS = -m64 -nostdlib -no-pie -T ../linker.ld

IMAGE = might.iso
DATA_DISK = data.img
BROWSER_BIN = ../browser/browser.elf
WALLPAPER_DIR = wallpapers
WALLPAPER_BMPS = $(addprefix $(WALLPAPER_DIR)/,NEWYORK.BMP YEREVAN.BMP SHANGHAI.BMP MOSCOW.BMP)
WALLPAPER ?=
PACK_INPUTS = ../hello.bin $(BROWSER_BIN) $(USER_BINS) $(WALLPAPER_BMPS) $(if $(WALLPAPER),$(WALLPAPER))

.PHONY: all run clean $(BROWSER_BIN)

all: $(IMAGE) $(DATA_DISK) might-run-test.img might-run-final.img

../hello.bin: ../hello.asm
	nasm -f bin $< -o $@

# Сборка пользовательских приложений и WM
USER_BINS = ../user/bin/sh.elf ../user/bin/ls.elf ../user/bin/fetch.elf ../user/bin/calc.elf \
	../user/bin/run.elf ../user/bin/about.elf ../user/bin/fm.elf ../user/bin/cat.elf ../user/bin/wc.elf \
	../user/bin/echo.elf ../user/bin/kill.elf ../user/bin/host.elf \
	../user/bin/sha256sum.elf ../user/bin/whoami.elf ../user/bin/hexdump.elf ../user/bin/editor.elf \
	../user/bin/free.elf ../user/bin/uptime.elf ../user/bin/uname.elf ../user/bin/dmesg.elf \
	../user/bin/rm.elf ../user/bin/mkdir.elf ../user/bin/touch.elf ../user/bin/cp.elf \
	../user/bin/mv.elf ../user/bin/clear.elf ../user/bin/init.elf ../user/bin/taskmgr.elf \
	../user/bin/netd.elf ../user/bin/wget.elf ../user/bin/car.elf ../user/wm/wm.elf

../user/lib/crt0.o: ../user/lib/crt0.asm
	nasm -f elf64 $< -o $@

$(BROWSER_BIN): ../browser/launcher.c ../user/lib/crt0.o ../user/lib/libmight.h \
		../user/lib/syscall_def.h
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie \
		-I../user/lib -I.. -c ../browser/launcher.c -o ../browser/launcher.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o \
		../browser/launcher.o -o $@

../user/bin/sh.elf: ../user/bin/sh.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/sh.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/sh.o -o $@

../user/bin/ls.elf: ../user/bin/ls.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/ls.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/ls.o -o $@

../user/bin/fetch.elf: ../user/bin/fetch.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/fetch.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/fetch.o -o $@

../user/bin/wget.elf: ../user/bin/wget.c ../user/lib/socket.h \
		../user/lib/libmight.h ../user/lib/syscall_def.h ../common_net.h \
		../user/lib/crt0.o
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector \
		-fno-builtin -fPIE -pie -mno-red-zone -I../user/lib -I.. -c $< \
		-o ../user/bin/wget.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o \
		../user/bin/wget.o -o $@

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

../user/bin/sha256sum.elf: ../user/bin/sha256sum.c ../lib/sha256.c ../lib/sha256.h ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fPIE -pie -c ../lib/sha256.c -o ../user/bin/sha256_user.o
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fPIE -pie -c ../user/bin/sha256sum.c -o ../user/bin/sha256sum.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/sha256sum.o ../user/bin/sha256_user.o -o $@

../user/bin/%.elf: ../user/bin/%.c ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/bin/$*.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/bin/$*.o -o $@

NETD_CFLAGS = -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector \
	-fno-builtin -fPIE -mno-red-zone -I../user/lib -I../net -I$(LWIP_DIR)/include -I..

../user/bin/netd.o: ../user/bin/netd.c ../user/lib/net_service.h ../user/lib/libmight.h \
		../user/lib/syscall_def.h ../common_net.h ../net/socket_kernel.h
	$(CC) $(NETD_CFLAGS) -c $< -o $@

../user/bin/net_stack_user.o: ../net/net_stack.c ../net/net_stack.h \
		../user/lib/net_service.h ../user/lib/libmight.h ../user/lib/syscall_def.h \
		../common_net.h
	$(CC) $(NETD_CFLAGS) -c $< -o $@

../user/bin/net_socket_service.o: ../net/socket_kernel.c ../net/socket_kernel.h \
		../net/net_stack.h ../common.h
	$(CC) $(NETD_CFLAGS) -c $< -o $@

../user/bin/netd_common.o: ../common.c ../common.h
	$(CC) $(NETD_CFLAGS) -c $< -o $@

../user/bin/netd.elf: ../user/bin/netd.o ../user/bin/net_stack_user.o \
		../user/bin/net_socket_service.o ../user/bin/netd_common.o \
		../user/lib/crt0.o $(NETD_LWIP_OBJ)
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o \
		../user/bin/netd.o ../user/bin/net_stack_user.o ../user/bin/net_socket_service.o \
		../user/bin/netd_common.o $(NETD_LWIP_OBJ) -o $@

../browser/tls_client.o: ../browser/tls_client.c ../browser/tls_client.h ../user/lib/socket.h ../user/lib/libmight.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone \
		-I../user/lib -I.. -c $< -o $@

../browser/browser.o: ../browser/browser.c ../browser/browser.h ../browser/tls_client.h ../browser/stb_image.h ../user/lib/socket.h ../user/lib/syscall_def.h ../common_net.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone \
		-I../user/lib -I.. -c $< -o $@

../user/games/car_main.o: ../user/games/car_main.c ../user/games/car_game.h ../user/lib/libmight.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone -c $< -o $@

../user/games/car_game.o: ../user/games/car_game.c ../user/games/car_game.h ../user/lib/libmight.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone -c $< -o $@

../user/bin/car.elf: ../user/games/car_main.o ../user/games/car_game.o ../user/lib/crt0.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/games/car_main.o ../user/games/car_game.o -o $@

../browser/inflate.o: ../lib/inflate.c ../lib/inflate.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone \
		-I../lib -c $< -o $@

../user/wm/font8x16_aa.o: ../user/wm/font8x16_aa.c ../user/wm/font8x16_aa.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone \
		-I../user/wm -c $< -o $@

../user/wm/vnc_server.o: ../user/wm/vnc_server.c ../user/wm/vnc_server.h ../user/lib/socket.h ../user/lib/libmight.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone \
		-I../user/lib -I.. -c $< -o $@

../user/wm/sha256_wm.o: ../lib/sha256.c ../lib/sha256.h
	gcc -ffreestanding -std=c99 -Wall -m64 -nostdlib -fno-stack-protector -fno-builtin -fPIE -pie -mno-red-zone \
		-I../lib -c $< -o $@

../user/wm/wm.elf: ../user/wm/wm.c ../user/wm/icons.h ../user/wm/font8x16_aa.o ../user/wm/vnc_server.o ../user/wm/sha256_wm.o ../user/games/car_game.o ../browser/browser.o ../browser/tls_client.o ../browser/inflate.o bearssl.a ../user/lib/libmight.h ../user/lib/syscall_def.h ../user/lib/crt0.o
	gcc -ffreestanding -m64 -nostdlib -fno-stack-protector -fPIE -pie -c $< -o ../user/wm/wm.o
	ld -m elf_x86_64 -nostdlib -pie -T ../user/user.ld ../user/lib/crt0.o ../user/wm/wm.o ../user/wm/font8x16_aa.o ../user/wm/vnc_server.o ../user/wm/sha256_wm.o ../user/games/car_game.o ../browser/browser.o ../browser/tls_client.o ../browser/inflate.o bearssl.a -o $@

$(WALLPAPER_DIR)/.stamp: ../assets/generate_wallpapers.py \
		../assets/wallpapers/NEWYORK.BMP ../assets/wallpapers/YEREVAN.BMP \
		../assets/wallpapers/SHANGHAI.BMP ../assets/wallpapers/MOSCOW.BMP
	mkdir -p $(WALLPAPER_DIR)
	python3 ../assets/generate_wallpapers.py $(WALLPAPER_DIR)
	touch $@

$(WALLPAPER_BMPS): $(WALLPAPER_DIR)/.stamp
	@test -f $@ || python3 ../assets/generate_wallpapers.py $(WALLPAPER_DIR)

# Упаковка пользовательских Ring 3 приложений и ресурсов в MIGHT FS.
$(DATA_DISK) might-run-test.img might-run-final.img: ../pack.py $(PACK_INPUTS) Makefile
	python3 ../pack.py $@ $(PACK_INPUTS)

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

elf_loader.o: ../kernel/task.h

define NETD_LWIP_COMPILE_RULE
../user/bin/netd_lwip_$(notdir $(1:.c=.o)): $(1) ../net/lwipopts.h ../net/arch/cc.h
	$$(CC) $$(NETD_CFLAGS) -c $$< -o $$@
endef
$(foreach source,$(LWIP_SOURCES),$(eval $(call NETD_LWIP_COMPILE_RULE,$(source))))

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
		-cdrom $(IMAGE) -m 256M -cpu qemu64,+rdrand \
		-netdev user,id=net0 \
		-device e1000,netdev=net0 \
		-device piix3-usb-uhci -device usb-mouse \
		-object filter-dump,id=f1,netdev=net0,file=net.pcap \
		-serial stdio

clean:
	rm -f *.bin *.o *.elf *.iso might-run-test.img might-run-final.img ../hello.bin net.pcap
	rm -f ../browser/*.o ../browser/*.bin ../browser/*.elf ../user/bin/*.o ../user/bin/*.elf ../user/wm/*.o ../user/wm/*.elf
	rm -rf isodir limine.conf $(WALLPAPER_DIR)
