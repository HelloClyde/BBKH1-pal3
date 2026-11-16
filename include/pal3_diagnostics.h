#ifndef PAL3_DIAGNOSTICS_H
#define PAL3_DIAGNOSTICS_H

#include "bda_types.h"

/*
 * One-byte in-image tokens expanded by diagnostics.c before writing the log.
 * They keep the stable PAL3PERF.LOG protocol without storing common prefixes
 * hundreds of times in the fixed firmware slot.
 */
#define PAL3_LOG_SCE_KILL_FLY      "\001"
#define PAL3_LOG_SCE_WORLD_MAP     "\002"
#define PAL3_LOG_AUTOTEST_COMBAT   "\003"
#define PAL3_LOG_SCE_ENCAMP        "\004"
#define PAL3_LOG_SCE_SHOP          "\005"
#define PAL3_LOG_SCE_ROLE          "\006"
#define PAL3_LOG_SCE_SCENE         "\007"
#define PAL3_LOG_SCE_REST          "\010"
#define PAL3_LOG_SCE_DIALOG        "\011"
#define PAL3_LOG_AUTOTEST_SKILL    "\012"
#define PAL3_LOG_SCE_COMBAT        "\013"
#define PAL3_LOG_FINAL_SCE         "\014"
#define PAL3_LOG_SCE_ERROR         "\015"
#define PAL3_LOG_AUTOTEST          "\016"
#define PAL3_LOG_SCE               "\017"
#define PAL3_LOG_FINAL             "\020"
#define PAL3_LOG_AUDIO             "\021"
#define PAL3_LOG_COMBAT            "\022"
#define PAL3_LOG_MOVIE             "\023"
#define PAL3_LOG_CONFIG            "\024"
#define PAL3_LOG_MENU              "\025"
#define PAL3_LOG_TRIGGER           "\026"
#define PAL3_LOG_MEM               "\027"
#define PAL3_LOG_INPUT             "\030"
#define PAL3_LOG_RESULT            "\031"
#define PAL3_LOG_STATE             "\032"
#define PAL3_LOG_LOAD              "\033"
#define PAL3_LOG_SAVE              "\034"
#define PAL3_LOG_ROLE              "\035"
#define PAL3_LOG_FORMATION         "\036"
#define PAL3_LOG_SKILL             "\037"

void pal3_log_reset(void);
void pal3_log_text(const char *text);
void pal3_log_u32(const char *label, u32 value);
void pal3_log_flush(void);

/* Explicit diagnostic builds persist startup milestones before risky calls.
 * Release builds have no extra file I/O or checkpoint strings. */
#if defined(H1PAL3_NATIVE) && defined(PAL3_BOOT_TRACE) && PAL3_BOOT_TRACE
static inline void pal3_boot_checkpoint(const char *text)
{
    pal3_log_text(text);
    pal3_log_flush();
}
#else
#define pal3_boot_checkpoint(text) ((void)0)
#endif

#endif
