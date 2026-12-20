# Only the sources of this component go into sketch.app.elf (project_elf()).
idf_component_register(
    SRCS "sketch.c"
    PRIV_REQUIRES fc_app_stub
)
