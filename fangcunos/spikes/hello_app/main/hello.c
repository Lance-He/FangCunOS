/*
 * FangCunOS M0 spike 1: program loaded into PSRAM by espressif/elf_loader.
 * See docs/03_design/M0_实施规格.md §7.1.
 *
 * Only the host-exported m0_* functions and memcpy / memset are referenced; no
 * other ESP-IDF symbol. Results go back through m0_report(), because the return
 * value of esp_elf_request() is the loader's own status, not this entry's.
 *
 * project_elf() compiles with -Dmain=app_main and uses app_main as the ELF entry.
 *
 * Modes (argv[1]):
 *   hello  m0_log("hello from elf"), report 0x600D
 *   spin   register-only integer loop until m0_should_stop(); report kilo-iterations
 *   mem    two 256 KB PSRAM blocks, memcpy back and forth + checksum until
 *          m0_should_stop(); report copy rounds
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Host API (fangcunos/main/m0/m0_host_api.h). Resolved by the loader at load time.
void m0_log(const char* msg);
uint32_t m0_millis(void);
void* m0_alloc(size_t size);
void m0_free(void* p);
bool m0_should_stop(void);
void m0_yield(void);
void m0_report(uint32_t value);

#define YIELD_EVERY_MS 50u
#define MEM_BLOCK_BYTES (256u * 1024u)

static bool streq(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static void yield_if_due(uint32_t* last_ms) {
    uint32_t now = m0_millis();
    if (now - *last_ms >= YIELD_EVERY_MS) {
        m0_yield();
        *last_ms = m0_millis();
    }
}

static int run_spin(void) {
    uint32_t a = 1u;
    uint32_t b = 0x9E3779B9u;
    uint32_t kilo = 0;
    uint32_t last_ms = m0_millis();
    while (!m0_should_stop()) {
        for (int i = 0; i < 1000; i++) {
            a = a * 1664525u + 1013904223u;
            b ^= a + (b << 5) + (b >> 2);
        }
        // Keep the work: the compiler must assume a and b are used.
        __asm__ volatile("" : "+r"(a), "+r"(b));
        kilo++;
        yield_if_due(&last_ms);
    }
    m0_report(kilo);
    return 0;
}

static uint32_t checksum_words(const uint32_t* p, size_t words) {
    uint32_t sum = 0;
    for (size_t i = 0; i < words; i++) sum = (sum << 1 | sum >> 31) ^ p[i];
    return sum;
}

static int run_mem(void) {
    uint32_t* a = (uint32_t*)m0_alloc(MEM_BLOCK_BYTES);
    uint32_t* b = (uint32_t*)m0_alloc(MEM_BLOCK_BYTES);
    if (a == NULL || b == NULL) {
        m0_log("mem: m0_alloc failed");
        if (a != NULL) m0_free(a);
        if (b != NULL) m0_free(b);
        m0_report(0);
        return -1;
    }
    const size_t words = MEM_BLOCK_BYTES / sizeof(uint32_t);
    for (size_t i = 0; i < words; i++) a[i] = (uint32_t)i * 2654435761u;
    memset(b, 0, MEM_BLOCK_BYTES);
    const uint32_t expect = checksum_words(a, words);

    uint32_t rounds = 0;
    bool bad = false;
    uint32_t last_ms = m0_millis();
    while (!m0_should_stop()) {
        uint32_t* src = (rounds & 1u) ? b : a;
        uint32_t* dst = (rounds & 1u) ? a : b;
        memcpy(dst, src, MEM_BLOCK_BYTES);
        if (checksum_words(dst, words) != expect) bad = true;
        rounds++;
        yield_if_due(&last_ms);
    }
    m0_free(b);
    m0_free(a);
    if (bad) m0_log("mem: checksum mismatch");
    m0_report(rounds);
    return bad ? -1 : 0;
}

int main(int argc, char* argv[]) {
    const char* mode = (argc > 1 && argv != NULL && argv[1] != NULL) ? argv[1] : "hello";
    if (streq(mode, "hello")) {
        m0_log("hello from elf");
        m0_report(0x600D);
        return 0;
    }
    if (streq(mode, "spin")) return run_spin();
    if (streq(mode, "mem")) return run_mem();
    m0_log("unknown mode");
    return -1;
}
