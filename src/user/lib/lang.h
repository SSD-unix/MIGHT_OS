#ifndef MIGHT_LANG_H
#define MIGHT_LANG_H

#include <stdint.h>

enum might_lang {
    LANG_EN = 0,
    LANG_HY = 1
};

enum might_tr_key {
    TR_WELCOME_TITLE = 0,
    TR_WELCOME_SUBTITLE,
    TR_WELCOME_DESC1,
    TR_WELCOME_DESC2,
    TR_SYSTEM_STATUS,
    TR_ONLINE,
    TR_MODE,
    TR_DISPLAY,
    TR_MIGHT_OS_SYSTEM,
    TR_ARCHITECTURE,
    TR_MEMORY,
    TR_TERMINAL,
    TR_FILES,
    TR_BROWSER,
    TR_EDITOR,
    TR_VAULT,
    TR_ABOUT,
    TR_TASKMGR,
    TR_CLIPBOARD_COPIED,
    TR_COUNT
};

static int g_might_lang = LANG_EN;

static inline int might_lang_get(void) {
    return g_might_lang;
}

static inline void might_lang_set(int lang) {
    g_might_lang = (lang == LANG_HY) ? LANG_HY : LANG_EN;
}

static inline const char* tr(int key) {
    static const char* const table[TR_COUNT][2] = {
        /* TR_WELCOME_TITLE */    { "WELCOME", "ԲԱՐԻ ԳԱԼՈՒՍՏ" },
        /* TR_WELCOME_SUBTITLE */ { "YOUR RING 3 WORKSPACE", "ՁԵՐ RING 3 ԱՇԽԱՏԱՏԵՂԸ" },
        /* TR_WELCOME_DESC1 */    { "A clean desktop, running outside the kernel.", "Մաքուր աշխատասեղան՝ միջուկից դուրս։" },
        /* TR_WELCOME_DESC2 */    { "Choose an app to get started.", "Ընտրեք ծրագիր՝ սկսելու համար։" },
        /* TR_SYSTEM_STATUS */    { "SYSTEM STATUS", "ՀԱՄԱԿԱՐԳԻ ԿԱՐԳԱՎԻՃԱԿ" },
        /* TR_ONLINE */           { "ONLINE", "ԱՌՑԱՆՑ" },
        /* TR_MODE */             { "MODE", "ՌԵԺԻՄ" },
        /* TR_DISPLAY */          { "DISPLAY", "ԷԿՐԱՆ" },
        /* TR_MIGHT_OS_SYSTEM */  { "MIGHT OS SYSTEM", "MIGHT OS ՀԱՄԱԿԱՐԳ" },
        /* TR_ARCHITECTURE */     { "ARCHITECTURE", "ՃԱՐՏԱՐԱՊԵՏՈՒԹՅՈՒՆ" },
        /* TR_MEMORY */           { "MEMORY", "ՀԻՇՈՂՈՒԹՅՈՒՆ" },
        /* TR_TERMINAL */         { "TERMINAL", "ՏԵՐՄԻՆԱԼ" },
        /* TR_FILES */            { "FILES", "ՖԱՅԼԵՐ" },
        /* TR_BROWSER */          { "BROWSER", "ԴԻՏԱՐԿԻՉ" },
        /* TR_EDITOR */           { "EDITOR", "ԽՄԲԱԳԻՐ" },
        /* TR_VAULT */            { "VAULT", "ԳԱՂՏՆԱՊԱՀՈՑ" },
        /* TR_ABOUT */            { "ABOUT", "ՄԱՍԻՆ" },
        /* TR_TASKMGR */          { "TASKS", "ԽՆԴԻՐՆԵՐ" },
        /* TR_CLIPBOARD_COPIED */ { "COPIED", "ՊԱՏՃԵՆՎԵՑ" }
    };
    if (key < 0 || key >= TR_COUNT) return "";
    return table[key][g_might_lang == LANG_HY ? 1 : 0];
}

#endif
