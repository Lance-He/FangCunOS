# Only the sources of this component go into hang.app.elf (project_elf()).
idf_component_register(
    SRCS "hang.c"
    PRIV_REQUIRES pos_app_stub
)
