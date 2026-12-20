/*
 * pos_api system side: the symbol whitelist and the functions some whitelisted
 * names are mapped to (M2 spec §6.6). Not part of the app ABI; apps never see it.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Address of whitelisted symbol `name` (api_symbols.csv), 0 if it is not on the list.
uintptr_t pos_api_resolve(const char* name);
/// Number of whitelisted symbols.
size_t pos_api_symbol_count(void);
/// Name of entry `index` in sorted order, NULL past the end (diagnostics, tests).
const char* pos_api_symbol_name(size_t index);

/* Targets of the mapped names: malloc family -> the app heap; abort and failed
 * asserts -> logged as a crash of the app, then a restart. */
void* pos_app_malloc(size_t size);
void* pos_app_calloc(size_t n, size_t size);
void* pos_app_realloc(void* ptr, size_t size);
void pos_app_free(void* ptr);
void pos_app_abort(void) __attribute__((noreturn));
void pos_app_assert_func(const char* file, int line, const char* func, const char* expr) __attribute__((noreturn));

/// M5 spec §3.3: close every file and directory the app left open. The loader calls
/// it when an app ends (normal exit, close, and before the restart after a crash or
/// hang). Safe to call when nothing is open.
void pos_api_files_close_all(void);

#ifdef __cplusplus
}
#endif
