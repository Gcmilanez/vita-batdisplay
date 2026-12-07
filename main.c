/*
 *  ShellBat plugin
 *  Copyright (c) 2017 David Rosca
 *
 *  Permission is hereby granted, free of charge, to any person obtaining a copy
 *  of this software and associated documentation files (the "Software"), to deal
 *  in the Software without restriction, including without limitation the rights
 *  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 *  copies of the Software, and to permit persons to whom the Software is
 *  furnished to do so, subject to the following conditions:

 *  The above copyright notice and this permission notice shall be included in all
 *  copies or substantial portions of the Software.

 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 *  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 *  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 *  SOFTWARE.
 */
#include "log.h"

#include <stddef.h>
#include <stdint.h>

#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/clib.h>
#include <psp2/power.h>
#include <taihen.h>

#define TIME_BUF_CAP 128

static SceUID g_hooks[2] = { -1, -1 };

// Functions

/**
 * ScePafWidget_39B15B98
 *
 * @param widget  Widget ptr
 * @param size    Font size (22.0 - standard font size in statusbar)
 * @param unk0    Unknown, pass 1
 * @param pos     Start of part of text to set size
 * @param len     Length of part of text to set size from pos
 */
typedef int (*ScePafWidgetSetFontSizeFn)(void *widget, float size, int unk0, int pos, int len);
static ScePafWidgetSetFontSizeFn scePafWidgetSetFontSize = NULL;

static int digit_len(int num)
{
    if (num < 10) {
        return 1;
    } else if (num < 100) {
        return 2;
    } else {
        return 3;
    }
}

static volatile SceUID draw_tid = -1;
static int bat_appended = 0;
static int ampm_start = -1;
static int bat_num_start = 0;
static int bat_num_len = 0;
static int percent_start = 0;

static tai_hook_ref_t ref_hook0;
static int status_draw_time_patched(void *a1, int a2)
{
    SceUID tid = sceKernelGetThreadId();
    bat_appended = 0;
    ampm_start = -1;
    draw_tid = tid;

    int out = TAI_CONTINUE(int, ref_hook0, a1, a2);

    draw_tid = -1;

    if (a1 != NULL && bat_appended && scePafWidgetSetFontSize != NULL) {
        // Restore AM/PM size
        if (ampm_start >= 0) {
            scePafWidgetSetFontSize(a1, 16.0f, 1, ampm_start, 2);
        }
        scePafWidgetSetFontSize(a1, 20.0f, 1, bat_num_start, bat_num_len);
        scePafWidgetSetFontSize(a1, 16.0f, 1, percent_start, 1);
    }
    return out;
}

static tai_hook_ref_t ref_hook1;

static __attribute__((noinline)) uint16_t **some_strdup_append_battery(uint16_t **a1, const uint16_t *a2, int a2_size)
{
    SceUID tid = sceKernelGetThreadId();
    if (tid < 0 || tid != draw_tid || a2 == NULL || a2_size < 0) {
        return TAI_CONTINUE(uint16_t**, ref_hook1, a1, a2, a2_size);
    }

    static int oldpercent = -1;
    int percent = scePowerGetBatteryLifePercent();
    if (percent < 0 || percent > 100) {
        percent = oldpercent;
    } else {
        oldpercent = percent;
    }

    if (percent < 0) {
        return TAI_CONTINUE(uint16_t**, ref_hook1, a1, a2, a2_size);
    }

    char buff[10];
    int len = sceClibSnprintf(buff, sizeof(buff), "  %d%%", percent);
    if (len <= 0 || len >= (int)sizeof(buff) || a2_size > (TIME_BUF_CAP - len - 1)) {
        return TAI_CONTINUE(uint16_t**, ref_hook1, a1, a2, a2_size);
    }

    uint16_t tmp[TIME_BUF_CAP];
    if (a2_size > 0) {
        sceClibMemcpy(tmp, a2, (SceSize)a2_size * sizeof(uint16_t));
    }
    for (int i = 0; i < len; ++i) {
        tmp[a2_size + i] = (uint16_t)(unsigned char)buff[i];
    }
    tmp[a2_size + len] = 0;

    if (a2_size >= 2 && a2[a2_size - 1] == 'M' &&
        (a2[a2_size - 2] == 'A' || a2[a2_size - 2] == 'P')) {
        ampm_start = a2_size - 2;
    } else {
        ampm_start = -1;
    }
    bat_num_start = a2_size + 2;
    bat_num_len = digit_len(percent);
    percent_start = bat_num_start + bat_num_len;
    bat_appended = 1;

    return TAI_CONTINUE(uint16_t**, ref_hook1, a1, tmp, a2_size + len);
}

static uint16_t **some_strdup_patched(uint16_t **a1, const uint16_t *a2, int a2_size)
{
    if (__builtin_expect(draw_tid >= 0, 0)) {
        return some_strdup_append_battery(a1, a2, a2_size);
    }
    return TAI_CONTINUE(uint16_t**, ref_hook1, a1, a2, a2_size);
}

int _start(SceSize argc, const void *args) __attribute__ ((weak, alias ("module_start")));
int module_start(SceSize argc, const void *args)
{
    (void)argc;
    (void)args;

    LOG("Starting module");

    tai_module_info_t info;
    info.size = sizeof(info);
    int ret = taiGetModuleInfo("SceShell", &info);
    if (ret < 0) {
        LOG("taiGetModuleInfo error %X", ret);
        LOG_CLOSE();
        return SCE_KERNEL_START_FAILED;
    }

    // Modified from TheOfficialFloW/Adrenaline
    SceKernelModuleInfo mod_info;
    mod_info.size = sizeof(SceKernelModuleInfo);
    ret = sceKernelGetModuleInfo(info.modid, &mod_info);
    if (ret < 0) {
        LOG("sceKernelGetModuleInfo error %X", ret);
        LOG_CLOSE();
        return SCE_KERNEL_START_FAILED;
    }
    uintptr_t text_addr = (uintptr_t)mod_info.segments[0].vaddr;
    uint32_t offsets[2];
    uint32_t font_offset;

    switch (info.module_nid) {
    case 0x8978D25D: // retail 3.55 SceShell
        offsets[0] = 0x183EF0;
        offsets[1] = 0x40DBD8;
        font_offset = 0x45C950;
        break;

    case 0x0552F692: // retail 3.60 SceShell
        offsets[0] = 0x183EA4;
        offsets[1] = 0x40E0B4;
        font_offset = 0x45CE80;
        break;

    case 0x5549BF1F: // retail 3.65 SceShell
    case 0x34B4D82E: // retail 3.67 SceShell
    case 0x12DAC0F3: // retail 3.68 SceShell
        offsets[0] = 0x183F6C;
        offsets[1] = 0x40E4FC;
        font_offset = 0x45D2C8;
        break;

    case 0xEAB89D5C: // PTEL 3.60 SceShell
        offsets[0] = 0x17C2D8;
        offsets[1] = 0x404828;
        font_offset = 0x453038;
        break;

    case 0x587F9CED: // PTEL 3.65 SceShell
        offsets[0] = 0x17C3A0;
        offsets[1] = 0x404C68;
        font_offset = 0x453478;
        break;

    case 0x6CB01295: // PDEL 3.60 SceShell
        offsets[0] = 0x17B8DC;
        offsets[1] = 0x400028;
        font_offset = 0x44E5F8;
        break;

    case 0xE6A02F2B: // PDEL 3.65 SceShell
        offsets[0] = 0x17B9A4;
        offsets[1] = 0x400498;
        font_offset = 0x44EA68;
        break;

    default:
        LOG("SceShell %X NID not recognized", info.module_nid);
        LOG_CLOSE();
        return SCE_KERNEL_START_FAILED;
    }

    scePafWidgetSetFontSize = (ScePafWidgetSetFontSizeFn)(text_addr + font_offset);

    g_hooks[0] = taiHookFunctionOffset(&ref_hook0,
                                       info.modid,
                                       0,          // segidx
                                       offsets[0], // offset
                                       1,          // thumb
                                       status_draw_time_patched);
    if (g_hooks[0] < 0) {
        LOG("taiHookFunctionOffset[0] error %X", g_hooks[0]);
        LOG_CLOSE();
        return SCE_KERNEL_START_FAILED;
    }

    g_hooks[1] = taiHookFunctionOffset(&ref_hook1,
                                       info.modid,
                                       0,          // segidx
                                       offsets[1], // offset
                                       1,          // thumb
                                       some_strdup_patched);
    if (g_hooks[1] < 0) {
        LOG("taiHookFunctionOffset[1] error %X", g_hooks[1]);
        taiHookRelease(g_hooks[0], ref_hook0);
        g_hooks[0] = -1;
        LOG_CLOSE();
        return SCE_KERNEL_START_FAILED;
    }

    return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize argc, const void *args)
{
    (void)argc;
    (void)args;

    LOG("Stopping module");

    if (g_hooks[1] >= 0) {
        taiHookRelease(g_hooks[1], ref_hook1);
        g_hooks[1] = -1;
    }
    if (g_hooks[0] >= 0) {
        taiHookRelease(g_hooks[0], ref_hook0);
        g_hooks[0] = -1;
    }

    LOG_CLOSE();

    return SCE_KERNEL_STOP_SUCCESS;
}
