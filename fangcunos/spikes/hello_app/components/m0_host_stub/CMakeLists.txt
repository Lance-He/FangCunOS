# Link-only stand-ins for the FangCunOS host API. Used solely so the ordinary
# firmware image of this throw-away project (build/hello.elf) links; never part
# of hello.app.elf. See ../../main/CMakeLists.txt.
idf_component_register(SRCS "m0_host_stub.c")
