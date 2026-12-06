#!/usr/bin/env python3
import struct
import sys
import os

if len(sys.argv) < 3:
    print("Usage: python3 pack.py <output_img> <input_file1> [input_file2 ...]")
    sys.exit(1)

output_img = sys.argv[1]
input_files = sys.argv[2:]

SECTOR_SIZE = 512
FS_SUPERBLOCK_LBA = 30
FS_INODE_TABLE_LBA = 31
FS_DATA_START_LBA = 39
FS_MAX_LBA = 65536

MIGHT_FS_MAGIC = 0x4D494748  # 'MIGH'
MIGHT_EOF = 0xFFFFFFFF
TYPE_DIR = 2
TYPE_FILE = 1
SYS_INODE = 1
WALLPAPERS_INODE = 2

# Увеличиваем размер образа до 32 МБ, чтобы 10-мегабайтный браузер гарантированно влез
img_size = 32 * 1024 * 1024
buffer = bytearray(img_size)

try:
    # 1. Запись Суперблока (LBA 30)
    total_blocks = img_size // SECTOR_SIZE
    sb_offset = FS_SUPERBLOCK_LBA * SECTOR_SIZE
    sb_bytes = struct.pack(
        "<IIIII",
        MIGHT_FS_MAGIC,
        total_blocks,
        FS_DATA_START_LBA,
        128,
        total_blocks - FS_DATA_START_LBA,
    )
    buffer[sb_offset : sb_offset + len(sb_bytes)] = sb_bytes

    def write_inode(slot, name, size, first_lba, inode_type, parent=0):
        encoded_name = name.encode("ascii")
        if len(encoded_name) > 15:
            raise ValueError(f"MIGHT FS inode name is too long: {name}")
        reserved = struct.pack("<H4s", parent, b"\x00" * 4)
        inode_bytes = struct.pack(
            "<16sIIBB6s",
            encoded_name.ljust(16, b"\x00"),
            size,
            first_lba,
            inode_type,
            1,
            reserved,
        )
        inode_offset = FS_INODE_TABLE_LBA * SECTOR_SIZE + slot * 32
        buffer[inode_offset : inode_offset + len(inode_bytes)] = inode_bytes

    # Keep the 32-byte inode layout and store directory IDs in its reserved bytes.
    write_inode(0, "/", 0, FS_DATA_START_LBA, TYPE_DIR)
    write_inode(SYS_INODE, "SYS", 0, 0, TYPE_DIR)
    write_inode(WALLPAPERS_INODE, "WALLPAPERS", 0, 0, TYPE_DIR, SYS_INODE)

    # Первым сектором данных отдаем пустой сектор для корня
    curr_lba = FS_DATA_START_LBA
    root_data_offset = curr_lba * SECTOR_SIZE
    buffer[root_data_offset : root_data_offset + 4] = struct.pack("<I", MIGHT_EOF)
    curr_lba += 1

    # 3. Pack files into root, /SYS, or /SYS/WALLPAPERS.
    inode_slot = 3
    for input_file in input_files:
        with open(input_file, "rb") as f:
            app_data = f.read()

        data_len = len(app_data)
        first_file_lba = curr_lba

        bytes_left = data_len
        data_offset = 0

        # Запись данных файла в цепочку секторов (508 байт данных + 4 байта next_lba)
        while bytes_left > 0 or data_len == 0:
            sector_offset = curr_lba * SECTOR_SIZE
            bytes_in_chunk = min(bytes_left, 508)

            next_lba = curr_lba + 1 if bytes_left > 508 else MIGHT_EOF
            buffer[sector_offset : sector_offset + 4] = struct.pack("<I", next_lba)

            if bytes_in_chunk > 0:
                buffer[
                    sector_offset + 4 : sector_offset + 4 + bytes_in_chunk
                ] = app_data[data_offset : data_offset + bytes_in_chunk]
                data_offset += bytes_in_chunk
                bytes_left -= bytes_in_chunk

            curr_lba += 1
            if next_lba == MIGHT_EOF:
                break

        basename = os.path.basename(input_file).upper()
        raw_name = basename.rsplit(".", 1)[0] if "." in basename else basename
        if os.path.basename(os.path.dirname(input_file)).upper() == "WALLPAPERS":
            inode_name = basename
            parent_inode = WALLPAPERS_INODE
            fs_path = "/SYS/WALLPAPERS/" + inode_name
        elif app_data.startswith(b"\x7fELF"):
            inode_name = raw_name
            parent_inode = SYS_INODE
            fs_path = "/SYS/" + inode_name
        else:
            inode_name = basename if basename.endswith((".BMP", ".RAW")) else raw_name
            parent_inode = 0
            fs_path = "/" + inode_name
        write_inode(inode_slot, inode_name, data_len, first_file_lba, TYPE_FILE, parent_inode)

        print(
            f"[pack.py] Packed '{input_file}' as '{fs_path}' ({data_len} B) at Inode #{inode_slot}, LBA {first_file_lba}"
        )
        inode_slot += 1

    if inode_slot > 128:
        raise ValueError("MIGHT FS inode table is full")
    if curr_lba > min(total_blocks, FS_MAX_LBA):
        raise ValueError("Packed files exceed the MIGHT FS data allocation range")

    # 4. Сохранение итогового образа data.img
    with open(output_img, "wb") as f:
        f.write(buffer)

    print(f"[pack.py] Successfully created image '{output_img}' ({img_size // (1024*1024)} MB) with {len(input_files)} file(s).")

except Exception as e:
    print(f"Error packing image: {e}")
    sys.exit(1)
