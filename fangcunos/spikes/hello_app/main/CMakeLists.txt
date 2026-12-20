# hello.c is the only source that ends up in hello.app.elf (project_elf() links
# esp-idf/main/libmain.a only). m0_host_stub exists so the ordinary firmware link
# of this throw-away project (build/hello.elf) can resolve the m0_* imports; it is
# not linked into hello.app.elf, where m0_* stay undefined and are resolved by the
# FangCunOS host at load time.
idf_component_register(
    SRCS "hello.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES m0_host_stub lwip
)

# elf_loader 2.1.0 on ESP-IDF v6.1: src/esp_elf_symbol.c includes <sys/socket.h>
# and <arpa/inet.h> unconditionally and exports lwip_* in its default libc table,
# but the component does not list lwip as a requirement. Hand it lwip from here
# instead of editing managed_components/ (lwip is pulled into the build by the
# PRIV_REQUIRES above; requirements are processed before main, so both targets exist).
idf_component_get_property(elf_loader_lib espressif__elf_loader COMPONENT_LIB)
idf_component_get_property(lwip_lib lwip COMPONENT_LIB)
target_link_libraries(${elf_loader_lib} PRIVATE ${lwip_lib})
