# Only the sources of this component go into sketch.app.elf (project_elf()).
idf_component_register(
    SRCS "sketch.c"
    PRIV_REQUIRES pos_app_stub
)
