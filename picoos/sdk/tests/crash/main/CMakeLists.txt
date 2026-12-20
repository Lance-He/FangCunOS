# Only the sources of this component go into crash.app.elf (project_elf()).
idf_component_register(
    SRCS "crash.c"
    PRIV_REQUIRES pos_app_stub
)
