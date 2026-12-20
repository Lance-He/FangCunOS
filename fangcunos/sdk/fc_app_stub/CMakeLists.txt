# fc_app_stub: the FangCunOS app API headers plus link-only bodies.
#
# Apps list it in PRIV_REQUIRES. The headers come straight from the FangCunOS tree, or
# from include/ in the SDK release made by sdk/tools/gen_sdk.py.
# The bodies exist only so the ordinary firmware link of an app project
# (build/<name>.elf, never used) succeeds; project_elf() links main/ alone into
# <name>.app.elf, where the API symbols stay undefined and are resolved by FangCunOS.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../include/fc_api.h")
    set(fc_app_includes "${CMAKE_CURRENT_LIST_DIR}/../include")   # SDK release
else()
    set(fc_app_includes
        "${CMAKE_CURRENT_LIST_DIR}/../../components/fc_api/include"
        "${CMAKE_CURRENT_LIST_DIR}/../../components/fc_ui/include")
endif()
idf_component_register(
    SRCS "fc_app_stub.c"
    INCLUDE_DIRS ${fc_app_includes}
)
