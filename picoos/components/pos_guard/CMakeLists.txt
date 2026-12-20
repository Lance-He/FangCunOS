# PicoOS safety gate. See include/pos_guard.h.
#
# WHOLE_ARCHIVE: nothing references the __wrap_* definitions by name until the
# linker rewrites the callers, so the object must be linked unconditionally.
idf_component_register(
    SRCS "pos_guard.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES read_pico read_pico_pmu sy7636a fca9555 epdiy esp_driver_i2c log
    WHOLE_ARCHIVE
)

# Keep this list identical to the tables in docs/03_design/M0_实施规格.md §5.2
# (first 12) and docs/03_design/M1_实施规格.md §4 (last 8).
# tools/check_redlines.py verifies it.
set(POS_GUARD_WRAPPED
    read_pico_pmu_vcom_set
    sy7636a_set_vldo
    sy7636a_set_discharge
    sy7636a_set_poweron_delay
    sy7636a_set_vcom_manual
    read_pico_toggle_vcomctl
    fca9555_set_inversion
    read_pico_pmu_cmd
    read_pico_pmu_vcom_get
    epd_set_vcom
    sy7636a_set_vcom
    fca9555_set_config
    sy7636a_init
    fca9555_init
    read_pico_i2c_bus
    read_pico_sy7636a
    read_pico_fca9555
    i2c_new_master_bus
    i2c_master_bus_add_device
    i2c_master_get_bus_handle
)

foreach(sym ${POS_GUARD_WRAPPED})
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${sym}")
endforeach()
