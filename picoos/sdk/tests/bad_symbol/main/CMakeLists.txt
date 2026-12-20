# Only the sources of this component go into badsym.app.elf (project_elf()).
idf_component_register(
    SRCS "badsym.c"
    PRIV_REQUIRES pos_app_stub
)
