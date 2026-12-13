#ifndef MIGHT_DESKTOP_ICONS_H
#define MIGHT_DESKTOP_ICONS_H

static const char icon_terminal[16][17] = {
    "................",
    "....KKKKKKKK....",
    "...KMMMMMMMMK...",
    "..KMMBBBBBBBBMK.",
    ".KMMBBDDDDBBMMK.",
    ".KMMBDGDDDDDBMK.",
    ".KMMBDDDDDDDDMK.",
    ".KMMBDGDDDDDDMK.",
    ".KMMBDDDDDDDDMK.",
    ".KMMBBBBBBBBMMK.",
    "..KMMMMMMMMMMK..",
    "....KKKKKKKK....",
    "......KMMK......",
    "....KKMMMMKK....",
    "...KMMMMMMMMK...",
    "................"
};

static const char icon_files[16][17] = {
    "................",
    "....KYYYYYYK....",
    "...KYYYYYYYYK...",
    "..KYYYYYYYYYYK..",
    ".KYYYYYYYYYYYYK.",
    "KYYYYYYYYYYYYYYK",
    "KYYYYYYYYYYYYYYK",
    "KYYYYYYYYYYYYYYK",
    "KYYYYYYYYYYYYYYK",
    "KYYYYYYYYYYYYYYK",
    "KYYYWYYYYYYYYYYK",
    "KYYYYYYYYYYYYYYK",
    ".KYYYYYYYYYYYYK.",
    "..KKYYYYYYYYKK..",
    "....KKKKKKKK....",
    "................"
};

static const char icon_system[16][17] = {
    "................",
    "...KKKKKKKKKK...",
    "..KMMMMMMMMMMK..",
    ".KMMCCCCCCCCMMK.",
    "KMMCCBBBBBBCCMMK",
    "KMMCCBWWBBBBCMMK",
    "KMMCCBBBBBBCCMMK",
    "KMMCCBWWBBBBCMMK",
    "KMMCCBBBBBBCCMMK",
    ".KMMCCCCCCCCMMK.",
    "..KMMMMMMMMMMK..",
    ".....KMMMMK.....",
    "...KKKMMMMKKK...",
    "..KMMMMMMMMMMK..",
    "...KKKKKKKKKK...",
    "................"
};

static const char icon_calculator[16][17] = {
    "................",
    "...KKKKKKKKKK...",
    "..KMMMMMMMMMMK..",
    ".KMMMPPPPPPMMMK.",
    ".KMMMPWWWWPMMMK.",
    ".KMMMMMMMMMMMK.",
    ".KMMKWWKWWKMMK.",
    ".KMMKWWKWWKMMK.",
    ".KMMKWWKWWKMMK.",
    ".KMMKWWKWWKMMK.",
    ".KMMKWWKWWKMMK.",
    ".KMMKWWKWWKMMK.",
    ".KMMKWWKWWKMMK.",
    "..KMMMMMMMMMMK..",
    "...KKKKKKKKKK...",
    "................"
};

static const char icon_wallpaper[16][17] = {
    "................",
    ".....KKKKKK.....",
    "...KYYKKKKYYK...",
    "..KYYYYYYYYYYK..",
    "...KYYYYYYYYK...",
    "......KKKK......",
    "..KCCCCCCCCCCK..",
    ".KCCCKKKKKCCCK..",
    "KCCCKKKKKKKKCCCK",
    "KCCKKKKKKKKKCCCK",
    "KCCCCCCKKCCCCCCK",
    "KCCCKKKKKKKKCCCK",
    ".KCCKKKKKKKKCCK.",
    "..KMMMMMMMMMMK..",
    "...KKKKKKKKKK...",
    "................"
};

static const char icon_tasks[16][17] = {
    "................",
    "...KKKKKKKKKK...",
    "..KWWWWWWWWWWK..",
    ".KWWKKKKKKKKWWK.",
    ".KWWWWWWWWWWWWK.",
    ".KWWKKKKKKKKWWK.",
    ".KWWWWWWWWWWWWK.",
    ".KWWKKKKKKKKWWK.",
    ".KWWWWWWWWWWWWK.",
    ".KWWKKKKKKKKWWK.",
    ".KWWWWWWWWWWWWK.",
    ".KWWKKKKKKKKWWK.",
    ".KWWWWWWWWWWWWK.",
    "..KWWWWWWWWWWK..",
    "...KKKKKKKKKK...",
    "................"
};

static const char icon_browser[16][17] = {
    "................",
    "...KKKKKKKKKK...",
    "..KCCCCCCCCCCK..",
    ".KCCBBBBBBBBCCK.",
    ".KCCBWWBBWWBCCK.",
    ".KCCBBBBBBBBCCK.",
    ".KCCBBCCCCBBCCK.",
    ".KCCBBCCCCBBCCK.",
    ".KCCBBBBBBBBCCK.",
    ".KCCBWWBBWWBCCK.",
    ".KCCBBBBBBBBCCK.",
    "..KCCCCCCCCCCK..",
    "...KKKKKKKKKK...",
    "....KMMMMMMK....",
    "................",
    "................"
};

static uint32_t icon_palette(char pixel) {
    switch (pixel) {
        case 'K': return 0x08111F;
        case 'D': return 0x26374E;
        case 'M': return 0x73859D;
        case 'W': return 0xF5F7FB;
        case 'B': return 0x397FC8;
        case 'C': return 0x41C7D9;
        case 'G': return 0x64D39A;
        case 'Y': return 0xE9AE49;
        case 'P': return 0x9E72D5;
        default: return 0;
    }
}

#endif
