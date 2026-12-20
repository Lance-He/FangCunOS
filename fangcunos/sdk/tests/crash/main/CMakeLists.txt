# Only the sources of this component go into crash.app.elf (project_elf()).
idf_component_register(
    SRCS "crash.c"
    PRIV_REQUIRES fc_app_stub
)
