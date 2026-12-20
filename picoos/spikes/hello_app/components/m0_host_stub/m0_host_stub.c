/*
 * Link-only stand-ins for the PicoOS host API (see picoos/main/m0/m0_host_api.h).
 * They let the throw-away build/hello.elf of this project link. hello.app.elf does
 * not contain them: project_elf() links esp-idf/main/libmain.a only, so there the
 * m0_* symbols stay undefined and the PicoOS host resolves them at load time.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void m0_log(const char* msg) { (void)msg; }
uint32_t m0_millis(void) { return 0; }
void* m0_alloc(size_t size) { (void)size; return NULL; }
void m0_free(void* p) { (void)p; }
bool m0_should_stop(void) { return true; }
void m0_yield(void) {}
void m0_report(uint32_t value) { (void)value; }
