#!/usr/bin/env python3
import os
import shutil
import sys


SOURCE_NAMES = ("NEWYORK", "YEREVAN", "SHANGHAI", "MOSCOW")


def main(output_directory):
    os.makedirs(output_directory, exist_ok=True)
    source_directory = os.path.join(os.path.dirname(__file__), "wallpapers")

    for name in SOURCE_NAMES:
        source_path = os.path.join(source_directory, name + ".BMP")
        if not os.path.isfile(source_path):
            raise SystemExit("Missing wallpaper source: " + source_path)
        output_path = os.path.join(output_directory, name + ".BMP")
        shutil.copyfile(source_path, output_path)
        print(f"[wallpapers] Copied {output_path}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: generate_wallpapers.py <output-directory>")
    main(sys.argv[1])
