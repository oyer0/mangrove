/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#ifdef _WIN32
#ifdef MANGROVE_WINDOWS_HEAP_LEAK_CHECK
static const volatile char mangrove_windows_heap_marker[] =
    "MANGROVE_WINDOWS_HEAP_CHECK_BINARY";
#endif
/* Keep failures visible to the test harness while preventing the UCRT from
 * opening an interactive abort dialog in unattended host-test processes. */
typedef unsigned int mangrove_test_error_mode_t;
__declspec(dllimport) mangrove_test_error_mode_t __stdcall GetErrorMode(void);
__declspec(dllimport) mangrove_test_error_mode_t __stdcall SetErrorMode(
    mangrove_test_error_mode_t mode);
struct HINSTANCE__;
typedef struct HINSTANCE__ *mangrove_test_module_t;
typedef __INTPTR_TYPE__ (__stdcall *mangrove_test_proc_address_t)(void);
__declspec(dllimport) mangrove_test_module_t __stdcall GetModuleHandleA(
    const char *name);
__declspec(dllimport) mangrove_test_proc_address_t __stdcall GetProcAddress(
    mangrove_test_module_t module, const char *name);
typedef unsigned int (__cdecl *mangrove_test_abort_behavior_t)(
    unsigned int flags, unsigned int mask);
typedef int (__cdecl *mangrove_test_crt_error_mode_t)(int mode);
typedef long (__stdcall *mangrove_test_wer_flags_t)(unsigned long flags);

static void mangrove_test_configure_crt(const char *name)
{
    mangrove_test_module_t module = GetModuleHandleA(name);
    if (!module)
        return;
    union {
        mangrove_test_proc_address_t generic;
        mangrove_test_abort_behavior_t abort_behavior;
        mangrove_test_crt_error_mode_t error_mode;
    } proc;
    proc.generic = GetProcAddress(module, "_set_error_mode");
    if (proc.generic)
        (void)proc.error_mode(1); /* _OUT_TO_STDERR */
    proc.generic = GetProcAddress(module, "_set_abort_behavior");
    if (proc.generic)
        (void)proc.abort_behavior(0U, 0x2U); /* _CALL_REPORTFAULT */
}

static void __attribute__((constructor)) mangrove_test_process_startup(void)
{
#ifdef MANGROVE_WINDOWS_HEAP_LEAK_CHECK
    (void)mangrove_windows_heap_marker[0];
#endif
    const mangrove_test_error_mode_t no_windows_error_dialogs = 0x00008003U;
    (void)SetErrorMode(GetErrorMode() | no_windows_error_dialogs);

    union {
        mangrove_test_proc_address_t generic;
        mangrove_test_wer_flags_t flags;
    } wer;
    wer.generic = GetProcAddress(GetModuleHandleA("kernel32.dll"), "WerSetFlags");
    if (wer.generic)
        (void)wer.flags(0x20U); /* WER_FAULT_REPORTING_NO_UI */

    /* Configure the CRTs that are already loaded. Keep assertion text and
     * abort messages on stderr, with the original native exit status. */
    mangrove_test_configure_crt("ucrtbase.dll");
    mangrove_test_configure_crt("msvcrt.dll");
}
#endif
