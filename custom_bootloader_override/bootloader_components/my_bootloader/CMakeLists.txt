idf_component_register(SRCS "bootloader_start.c"
                       REQUIRES bootloader_support)

# Pull the native target architecture (e.g., esp32)
idf_build_get_property(target IDF_TARGET)

# Link the vital raw startup assembly scripts and ROM hooks
set(scripts "${IDF_PATH}/components/bootloader/subproject/main/ld/${target}/bootloader.ld"
            "${IDF_PATH}/components/bootloader/subproject/main/ld/${target}/bootloader.rom.ld")

target_linker_script(${COMPONENT_LIB} INTERFACE "${scripts}")