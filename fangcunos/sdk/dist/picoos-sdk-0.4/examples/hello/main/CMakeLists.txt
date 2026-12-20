# Only the sources of this component go into hello.app.elf (project_elf()).
idf_component_register(
    SRCS "hello.c"
    PRIV_REQUIRES pos_app_stub
)
