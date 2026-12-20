# hello_app — FangCunOS M0 spike 1 test program

A standalone ESP-IDF project that produces `build/hello.app.elf`, the ELF that the
FangCunOS M0 firmware loads into PSRAM with `espressif/elf_loader` and runs
(docs/03_design/M0_实施规格.md §7).

## What it does

`main/hello.c`, entry `int main(int argc, char* argv[])` (`project_elf()` compiles
with `-Dmain=app_main` and uses `app_main` as the ELF entry). `argv[1]` picks the mode:

| mode    | behaviour | value passed to `m0_report()` |
| :------ | :-------- | :---------------------------- |
| `hello` | `m0_log("hello from elf")` | `0x600D` |
| `spin`  | register-only integer loop until `m0_should_stop()` | kilo-iterations done |
| `mem`   | two 256 KB `m0_alloc` blocks, memcpy back and forth + checksum until `m0_should_stop()` | copy rounds done |

`spin` and `mem` call `m0_yield()` about every 50 ms. The image imports only the
seven `m0_*` host functions plus `memcpy` / `memset`; check with

```
xtensa-esp32s3-elf-readelf --dyn-syms build/hello.app.elf
```

## Build

From `fangcunos/` (PowerShell; the wrapper pins ESP-IDF v6.1 and refuses Git Bash):

```
powershell -NoProfile -ExecutionPolicy Bypass -File tools\idf.ps1 -C spikes\hello_app build
```

Output: `spikes/hello_app/build/hello.app.elf` (a few KB). The ordinary
`build/hello.elf` / `hello.bin` of this project are by-products and are never
flashed (do not run `flash` here).

Notes on the build setup:

- `components/m0_host_stub/` gives the throw-away `build/hello.elf` link something
  to resolve `m0_*` against. It is not linked into `hello.app.elf`
  (`project_elf()` links `esp-idf/main/libmain.a` only), so there the `m0_*`
  references stay undefined and the FangCunOS host resolves them at load time.
- `main/CMakeLists.txt` links `lwip` into `espressif__elf_loader`: on ESP-IDF v6.1
  elf_loader 2.1.0's `src/esp_elf_symbol.c` includes `<sys/socket.h>` but the
  component does not declare the dependency.

## Install

1. Embedded path (spike 1 "embedded"): copy the product to
   `fangcunos/main/m0/assets/hello.app.elf`, then rebuild FangCunOS. `main/CMakeLists.txt`
   embeds the file when it exists at configure time; after adding or removing it run
   `idf.py reconfigure` (or delete `fangcunos/build/`) so CMake notices.

   ```
   copy spikes\hello_app\build\hello.app.elf main\m0\assets\hello.app.elf
   ```

2. TF-card path (spike 1 "sdcard"): copy the same file to the card as
   `/FangCun/spike/hello.app.elf` (the firmware opens
   `/sdcard/FangCun/spike/hello.app.elf`). Without the file the firmware logs
   `M0: S1 sdcard SKIP(no file)`.
