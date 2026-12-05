cmake_minimum_required(VERSION 3.14.0)
project(Emu68 VERSION 26.0)
set(PROJECT_VERSION 26.0)

option(ENABLE_DISASM "Enable disassembler" OFF)
option(ENABLE_SWD_68K "Enable optional 68k SWD debug/automation agent (BCM2712)" OFF)

include(cmake/verstring.cmake)
include(cmake/firmware_download.cmake)
include(cmake/devicetree.cmake)
include(cmake/bin2h.cmake)

find_program(GZIP gzip REQUIRED)

get_verstring(VERSTRING)
get_git_sha(GIT_SHA)

set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Preserve flags used by Emu68 m68k and PPC context
set(CONTEXT_RESERVE_FLAGS 
    -ffixed-q19 -ffixed-v19 -ffixed-d19
    -ffixed-q20 -ffixed-v20 -ffixed-d20
    -ffixed-q21 -ffixed-v21 -ffixed-d21
    -ffixed-q22 -ffixed-v22 -ffixed-d22
    -ffixed-q23 -ffixed-v23 -ffixed-d23
    -ffixed-q24 -ffixed-v24 -ffixed-d24
    -ffixed-q25 -ffixed-v25 -ffixed-d25
    -ffixed-q26 -ffixed-v26 -ffixed-d26
)

set(M68K_FIXED_REGS 
        "-ffixed-x12 -ffixed-x18 -ffixed-x19 -ffixed-x20 -ffixed-x21 \
         -ffixed-x22 -ffixed-x23 -ffixed-x24 -ffixed-x25 -ffixed-x26 \
         -ffixed-x13 -ffixed-x14 -ffixed-x15 -ffixed-x16 -ffixed-x17 \
         -ffixed-x27 -ffixed-x28 -ffixed-x29")

set(M68K_SAVED_TEMPS
        "-fcall-saved-x4 -fcall-saved-x5 -fcall-saved-x6 -fcall-saved-x7 \
         -fcall-saved-x8 -fcall-saved-x9 -fcall-saved-x10 -fcall-saved-x11"
)

set(SUPPORTED_TARGETS "raspi64" "bcm2712" "pbpro" "rockpro64" "virt")
set(TARGET "raspi64" CACHE STRING "One of target machines: ${SUPPORTED_TARGETS}")
set_property(CACHE TARGET PROPERTY STRINGS ${SUPPORTED_TARGETS})

set(SUPPORTED_VARIANTS "none" "pistorm" "pistorm-classic")
set(VARIANT "none" CACHE STRING "Compilation variant: ${SUPPORTED_VARIANTS}")
set_property(CACHE VARIANT PROPERTY STRINGS ${SUPPORTED_VARIANTS})

set(ARCH_FILES "")
set(TARGET_FILES "")
set(BASE_FILES
    src/support.c
    src/tlsf.c
    src/devicetree.c
    src/cpp_support.cpp
    src/HunkLoader.c
    src/ElfLoader.c
    src/md5.c
    src/disasm.c
    src/findtoken.c
    src/cache.c
    src/globals.c
    src/address_space.c
)

set(EMU68_FILES
    src/M68k_Translator.c
    src/M68k_SR.c
    src/M68k_MULDIV.c
    src/M68k_MOVE.c
    src/M68k_EA.c
    src/M68k_Interpreter.cpp
    src/M68k_INT_LINE0.cpp
    src/M68k_INT_LINE4.cpp
    src/M68k_INT_LINE5.cpp
    src/M68k_INT_LINE6.cpp
    src/M68k_INT_LINE7.cpp
    src/M68k_INT_LINE8.cpp
    src/M68k_INT_LINE9.cpp
    src/M68k_INT_LINEA.cpp
    src/M68k_INT_LINEB.cpp
    src/M68k_INT_LINEC.cpp
    src/M68k_INT_LINED.cpp
    src/M68k_INT_LINEE.cpp
    src/M68k_INT_LINEF.cpp
    src/M68k_INT_MOVE.cpp
    src/M68k_LINE0.c
    src/M68k_LINE4.c
    src/M68k_LINE5.c
    src/M68k_LINE6.c
    src/M68k_LINE8.c
    src/M68k_LINE9.c
    src/M68k_LINEB.c
    src/M68k_LINEC.c
    src/M68k_LINED.c
    src/M68k_LINEE.c
    src/M68k_LINEF.c
    src/M68k_Exception.c
    src/M68k_ExceptionEntry.c
    src/M68k_CC.c
    src/ExecutionLoop.c
    src/TranslatorContext.cpp
    src/PPC_Translator.cpp
    src/PPC_ExecutionLoop.cpp
    src/PPC_TranslatorContext.cpp
    src/PPC_LoadStore.cpp
    src/PPC_FPU.cpp
    src/PPC_SystemInstructions.cpp
    src/PPC_Arithmetic.cpp
    src/LRUCache.cpp
    src/ReturnStack.cpp
    
    src/math/__rem_pio2.c
    src/math/__rem_pio2_large.c
    src/math/__tan.c
    src/math/__sin.c
    src/math/__cos.c
    src/math/__expo2.c
    src/math/atan.c
    src/math/atanh.c
    src/math/acos.c
    src/math/asin.c
    src/math/tan.c
    src/math/tanh.c
    src/math/scalbn.c
    src/math/floor.c
    src/math/cosh.c
    src/math/exp.c
    src/math/exp10.c
    src/math/exp2.c
    src/math/expm1.c
    src/math/log.c
    src/math/log1p.c
    src/math/log10.c
    src/math/log2.c
    src/math/sinh.c
    src/math/pow.c
    src/math/modf.c
    src/math/sincos.c
    src/math/sin.c
    src/math/cos.c
    src/math/remquo.c
    src/math/96bit.c
)

set(OVERLAY_FILES
    src/overlays/emu68.dts
    src/overlays/diagnostic.dts
    src/overlays/unicam.dts
    src/overlays/emmc.dts
    src/overlays/sdhc.dts
    src/overlays/z2ram.dts
    src/overlays/pal.dts
    src/overlays/ntsc.dts
    src/overlays/noscsi.dts
    src/overlays/logo.dts
    src/overlays/videocore.dts
    src/overlays/pistorm.dts
    src/overlays/slowram.dts
    src/overlays/swap_df0.dts
    src/overlays/logger.dts
    src/overlays/paula.dts
    src/overlays/cma.dts
    src/overlays/pcie.dts
    src/overlays/vc5-hdmi.dts
)

build_devicetree(OVERLAY_FILES)

set_source_files_properties(src/math/96bit.c PROPERTIES COMPILE_FLAGS 
    "${M68K_SAVED_TEMPS} ${M68K_FIXED_REGS}" ${CONTEXT_RESERVE_FLAGS})
set_source_files_properties(src/math/__rem_pio2_large.c PROPERTIES COMPILE_FLAGS
    "-Wno-error=maybe-uninitialized ${M68K_SAVED_TEMPS} ${M68K_FIXED_REGS}" ${CONTEXT_RESERVE_FLAGS})
set_source_files_properties(src/math/__rem_pio2.c PROPERTIES COMPILE_FLAGS
    "-Wno-error=maybe-uninitialized ${M68K_SAVED_TEMPS} ${M68K_FIXED_REGS}" ${CONTEXT_RESERVE_FLAGS})

set_source_files_properties(
    src/M68k_Interpreter.cpp 
    src/M68k_INT_LINE0.cpp 
    src/M68k_INT_LINE4.cpp 
    src/M68k_INT_LINE5.cpp 
    src/M68k_INT_LINE6.cpp 
    src/M68k_INT_LINE7.cpp 
    src/M68k_INT_LINE8.cpp 
    src/M68k_INT_LINE9.cpp 
    src/M68k_INT_LINEA.cpp 
    src/M68k_INT_LINEB.cpp 
    src/M68k_INT_LINEC.cpp 
    src/M68k_INT_LINED.cpp 
    src/M68k_INT_LINEE.cpp 
    src/M68k_INT_LINEF.cpp 
    src/M68k_INT_MOVE.cpp 
    PROPERTIES COMPILE_FLAGS 
    "${M68K_FIXED_REGS}" ${CONTEXT_RESERVE_FLAGS})

# ExecutionLoop breaks the C ABI for aarch64. All m68k registers are fixed (x13-x29)
# The temporary arm code and PC are fixed too (x12, x18)
set_source_files_properties(src/ExecutionLoop.c PROPERTIES COMPILE_FLAGS 
    "${M68K_FIXED_REGS}" ${CONTEXT_RESERVE_FLAGS})


# TODO: PPC need a check which regs need really to be saved here...
set_source_files_properties(src/PPC_Translator.cpp PROPERTIES COMPILE_FLAGS 
    "-fcall-used-x4 -fcall-used-x5 -fcall-used-x6 -fcall-used-x7 -fcall-used-x8 \
     -fcall-used-x9 -fcall-used-x10 -fcall-used-x11 -ffixed-x12 -ffixed-x18  \
     -ffixed-x19 -ffixed-x20 -ffixed-x21 -ffixed-x22 -ffixed-x23 -ffixed-x24 -ffixed-x25 -ffixed-x26 \
     -ffixed-x27 -ffixed-x28 -ffixed-x29" ${CONTEXT_RESERVE_FLAGS})

set_source_files_properties(src/PPC_ExecutionLoop.cpp PROPERTIES COMPILE_FLAGS 
    "-ffixed-x12 -ffixed-x13 -ffixed-x14 -ffixed-x15 -ffixed-x16 -ffixed-x17 -ffixed-x18 \
     -ffixed-x19 -ffixed-x20 -ffixed-x21 -ffixed-x22 -ffixed-x23 -ffixed-x24 -ffixed-x25 -ffixed-x26 \
     -ffixed-x27 -ffixed-x28 -ffixed-x29" ${CONTEXT_RESERVE_FLAGS})


set_source_files_properties(src/LRUCache.cpp PROPERTIES COMPILE_FLAGS 
    "-ffixed-x12 -ffixed-x13 -ffixed-x14 -ffixed-x15 -ffixed-x16 -ffixed-x17 -ffixed-x18 \
     -ffixed-x19 -ffixed-x20 -ffixed-x21 -ffixed-x22 -ffixed-x23 -ffixed-x24 -ffixed-x25 -ffixed-x26 \
     -ffixed-x27 -ffixed-x28 -ffixed-x29" ${CONTEXT_RESERVE_FLAGS})

# Exception entry may be called from translated code directly so it breaks the C ABI for aarch64. 
# All m68k registers are fixed (x13-x29)
# The temporary arm code and PC are fixed too (x12, x18)
set_source_files_properties(src/M68k_ExceptionEntry.c PROPERTIES COMPILE_FLAGS 
    "${M68K_SAVED_TEMPS} ${M68K_FIXED_REGS}" ${CONTEXT_RESERVE_FLAGS})

# ExecutionLoop breaks the C ABI for aarch64. All m68k registers are fixed (x13-x29)
# The temporary arm code and PC are fixed too (x12, x18)
set_source_files_properties(src/aarch64/vectors.c PROPERTIES COMPILE_FLAGS 
     "-ffixed-x19 -ffixed-x20 -ffixed-x21 -ffixed-x22 -ffixed-x23 -ffixed-x24 -ffixed-x25 -ffixed-x26 \
      -ffixed-x27 -ffixed-x28 -ffixed-x29" ${CONTEXT_RESERVE_FLAGS})

if (${TARGET} IN_LIST SUPPORTED_TARGETS)
    message("-- Selected target machine: ${TARGET}")
    if(${TARGET} STREQUAL "raspi64")
        list(APPEND TARGET_FILES src/raspi/start_rpi64.c)
        list(APPEND TARGET_FILES src/raspi/support_rpi.c)
        list(APPEND TARGET_FILES src/raspi/topaz.c)
        download_raspi_firmware()
        if(${VARIANT} STREQUAL "pistorm" OR ${VARIANT} STREQUAL "pistorm-classic")
            if(${VARIANT} STREQUAL "pistorm")
                bin_to_header(${CMAKE_SOURCE_DIR}/firmware/pistorm/firmware_ps16.bin.gz)
                bin_to_header(${CMAKE_SOURCE_DIR}/firmware/pistorm/firmware_ps32.bin.gz)
                bin_to_header(${CMAKE_SOURCE_DIR}/firmware/pistorm/firmware_ps32_stealth.bin.gz)
                install(DIRECTORY ${CMAKE_SOURCE_DIR}/firmware/pistorm DESTINATION firmware/
                    PATTERN "firmware_ps32_bcm2712*" EXCLUDE)
            else()
                install(DIRECTORY ${CMAKE_SOURCE_DIR}/firmware/pistorm-classic DESTINATION firmware/)
            endif()
            set(KERNEL_NAME Emu68-${VARIANT}.gz)
            configure_file(scripts/config_pistorm.txt scripts/config.txt @ONLY)
            install(FILES ${CMAKE_BINARY_DIR}/Emu68.img.gz DESTINATION . RENAME ${KERNEL_NAME})
            install(FILES ${CMAKE_BINARY_DIR}/scripts/config.txt DESTINATION .)
            install(FILES ${CMAKE_SOURCE_DIR}/documentation/overlays.md DESTINATION overlays/)
        else()
            install(FILES ${CMAKE_BINARY_DIR}/Emu68.img.gz DESTINATION .)
            install(FILES ${CMAKE_SOURCE_DIR}/scripts/config.txt DESTINATION .)
        endif()
        add_compile_definitions(RASPI)
    elseif(${TARGET} STREQUAL "bcm2712")
        list(APPEND TARGET_FILES
            src/bcm2712/start_bcm2712.c
            src/bcm2712/support_bcm2712.c
            src/bcm2712/bcm2712_hdmi.c
            src/raspi/topaz.c
        )
        include_directories(src/bcm2712)
        install(FILES
            ${CMAKE_SOURCE_DIR}/firmware/bcm2712-rpi-5-b.dtb
            ${CMAKE_SOURCE_DIR}/firmware/bcm2712d0-rpi-5-b.dtb
            ${CMAKE_SOURCE_DIR}/firmware/bcm2712-rpi-cm5-cm5io.dtb
            ${CMAKE_SOURCE_DIR}/firmware/bcm2712-rpi-cm5l-cm5io.dtb
            DESTINATION .
        )
        if(${VARIANT} STREQUAL "pistorm")
            list(APPEND TARGET_FILES
                src/pistorm/ps_bcm2712_efinix.c
            )
            file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/include)
            bin_to_header(${CMAKE_SOURCE_DIR}/firmware/pistorm/firmware_ps32_bcm2712.bin.gz)
            set(KERNEL_NAME Emu68-pistorm5.gz)
            configure_file(scripts/config_pistorm.txt scripts/config.txt @ONLY)
            install(FILES ${CMAKE_BINARY_DIR}/Emu68.img.gz DESTINATION . RENAME ${KERNEL_NAME})
            install(FILES ${CMAKE_BINARY_DIR}/scripts/config.txt DESTINATION .)
            install(FILES ${CMAKE_SOURCE_DIR}/firmware/pistorm/firmware_ps32_bcm2712.LICENSE.txt DESTINATION . RENAME PiStorm_Firmware.LICENSE.txt)
            install(FILES ${CMAKE_SOURCE_DIR}/documentation/overlays.md DESTINATION overlays/)
        else()
            install(FILES ${CMAKE_BINARY_DIR}/Emu68.img.gz DESTINATION .)
            install(FILES ${CMAKE_SOURCE_DIR}/scripts/config.txt DESTINATION .)
        endif()
        add_compile_definitions(RASPI BCM2712)
        if(ENABLE_SWD_68K)
            message("-- Enabling optional SWD_68K debug agent")
            add_compile_definitions(SWD_68K)
        endif()
    elseif(${TARGET} STREQUAL "pbpro")
        list(APPEND TARGET_FILES
            src/pine64/start_pbpro.c
            src/pine64/support_pbpro.c
        )
        install(FILES ${CMAKE_SOURCE_DIR}/blobs/rk3399-pinebookpro.dtb DESTINATION .)
        install(FILES ${CMAKE_BINARY_DIR}/Emu68.img.gz DESTINATION .)
        install(FILES ${CMAKE_SOURCE_DIR}/scripts/extlinux.conf DESTINATION extlinux/)
    elseif(${TARGET} STREQUAL "virt")
        list(APPEND TARGET_FILES
            src/virt/start_virt.c
            src/virt/support_virt.c
        )
        install(FILES ${CMAKE_BINARY_DIR}/Emu68.img.gz DESTINATION .)
    endif()

    set(TARGET_ARCH "aarch64")
else()
    message(FATAL_ERROR "Wrong target machine specified: ${TARGET}")
endif()

if (${VARIANT} IN_LIST SUPPORTED_VARIANTS)
    message("-- Selected variant: ${VARIANT}")
    if(${VARIANT} STREQUAL "pistorm" OR ${VARIANT} STREQUAL "pistorm-classic")
        if(${TARGET} STREQUAL "raspi64" OR ${TARGET} STREQUAL "bcm2712")
            add_compile_definitions(PISTORM_ANY_MODEL)
            if(${VARIANT} STREQUAL "pistorm")
                add_compile_definitions(PISTORM)
                if(${TARGET} STREQUAL "bcm2712")
                    list(APPEND BASE_FILES
                        src/pistorm/ps_bcm2712_protocol.c
                    )
                else()
                    list(APPEND BASE_FILES
                        src/pistorm/ps_protocol.c
                    )
                endif()
            else()
                if(${TARGET} STREQUAL "bcm2712")
                    message(FATAL_ERROR "PiStorm Classic variant is only supported on raspi64 target.")
                endif()
                add_compile_definitions(PISTORM_CLASSIC)
                list(APPEND BASE_FILES
                    src/pistorm/ps_classic_protocol.c
                    src/pistorm/cpld.c
                    src/pistorm/libxsvf/xsvf.c
                    src/pistorm/libxsvf/tap.c
                    src/pistorm/libxsvf/svf.c
                    src/pistorm/libxsvf/statename.c
                    src/pistorm/libxsvf/scan.c
                    src/pistorm/libxsvf/play.c
                )
            endif()
            include_directories(src/pistorm)
            list(APPEND BASE_FILES
                src/boards/z2ram.c
                src/boards/emu68rom.c
            )
        else()
            message(FATAL_ERROR "PiStorm variants are supported on raspi targets, only.")
        endif()
    endif()
else()
    message(FATAL_ERROR "Wrong variant selected: ${VARIANT}")
endif()

list(APPEND ARCH_FILES
    src/aarch64/start.c
    src/aarch64/mmu.c
    src/aarch64/RegisterAllocator64.c
    src/aarch64/vectors.c
    src/aarch64/intc.c
)

set(LINKER_SCRIPT ${CMAKE_SOURCE_DIR}/scripts/ldscript-be64.lds)
add_link_options(
    -Wl,--build-id
    -nostdlib
    -nostartfiles
    -nodefaultlibs
    -static
    -static-libgcc
    -Wl,-EB
    -Wl,-Map,${CMAKE_BINARY_DIR}/Emu68.map
    -Wl,--format=elf64-bigaarch64
    -T ${LINKER_SCRIPT}
)

add_compile_options(
    -mbig-endian
    -ffreestanding
    -O3
    -march=armv8-a+crc
    -mtune=cortex-a72
    -fomit-frame-pointer
    -fno-exceptions
    -fno-unwind-tables
    -fno-asynchronous-unwind-tables
    -fno-stack-protector
    -fno-pic
    -fno-pie
    -fno-semantic-interposition
    -falign-functions=32
    -Wall
    -Wextra
    -Werror
    -ffixed-x12
    ${CONTEXT_RESERVE_FLAGS}
)

if (CMAKE_COMPILER_IS_GNUCC AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 10.0)
    add_compile_options(-mno-outline-atomics)
endif()

# Experimental PaulaStorm capture milestone; no HDMI MMIO is performed.
option(PAULA_CAPTURE "Enable experimental PiStorm32 Paula capture diagnostics" OFF)
option(PAULA_DIAGNOSTICS "Enable bounded Paula event tracing" OFF)
if(PAULA_DIAGNOSTICS)
    add_compile_definitions(PAULA_DIAGNOSTICS=1)
endif()
option(PAULA_HDMI "Experimental live Paula HDMI audio" OFF)
option(PAULA_DEFAULT_LINEAR "Start Paula HDMI with linear interpolation (runtime override available)" OFF)
option(PAULA_DEFAULT_BLEP "Start Paula HDMI with band-limited step reconstruction (runtime override available)" OFF)
option(PAULA_DEFAULT_SINC "Start Paula HDMI with windowed-sinc reconstruction (runtime override available)" OFF)
option(PAULA_DEFAULT_CUBIC "Start Paula HDMI with cubic interpolation (runtime override available)" OFF)
set(PAULA_AUDIO_CORE 1 CACHE STRING "Default Paula worker core (1 or 3; overlay override available)")
set(PAULA_REPLAY_LATENCY_MS 50 CACHE STRING "Default Paula register replay delay in milliseconds (0-50; overlay override available)")
option(PAULA_SAMPLE_AUDIT "Enable bounded physical/cache and PCM sample audit" OFF)
if(PAULA_SAMPLE_AUDIT)
    if(NOT PAULA_DIAGNOSTICS OR NOT PAULA_HDMI)
        message(FATAL_ERROR "PAULA_SAMPLE_AUDIT requires PAULA_DIAGNOSTICS and PAULA_HDMI")
    endif()
    add_compile_definitions(PAULA_SAMPLE_AUDIT=1)
endif()
option(PAULA_PCM_CAPTURE "Capture five seconds of PCM and bounded buffer history" OFF)
if(PAULA_PCM_CAPTURE)
    if(NOT PAULA_HDMI OR NOT PAULA_DIAGNOSTICS OR PAULA_SAMPLE_AUDIT)
        message(FATAL_ERROR "PAULA_PCM_CAPTURE requires HDMI and diagnostics, with sample audit OFF")
    endif()
    add_compile_definitions(PAULA_PCM_CAPTURE=1)
endif()
option(PAULA_SAMPLE_HISTORY "Replay Chip RAM sample writes on the audio timeline" OFF)
if(PAULA_SAMPLE_HISTORY)
    if(NOT PAULA_HDMI)
        message(FATAL_ERROR "PAULA_SAMPLE_HISTORY requires PAULA_HDMI")
    endif()
    add_compile_definitions(PAULA_SAMPLE_HISTORY=1)
endif()
option(PAULA_EARLY_PREFETCH "Warm sample pages on physical Paula register writes" OFF)
if(PAULA_EARLY_PREFETCH)
    if(NOT PAULA_HDMI OR NOT PAULA_SAMPLE_HISTORY)
        message(FATAL_ERROR "PAULA_EARLY_PREFETCH requires PAULA_HDMI and PAULA_SAMPLE_HISTORY")
    endif()
    add_compile_definitions(PAULA_EARLY_PREFETCH=1)
endif()
option(PAULA_DMA_BLOCK_QUEUE "Consume complete alternating streaming DMA descriptors" OFF)
if(PAULA_DMA_BLOCK_QUEUE)
    if(NOT PAULA_HDMI OR NOT PAULA_SAMPLE_HISTORY OR PAULA_DMA_SYNC)
        message(FATAL_ERROR "PAULA_DMA_BLOCK_QUEUE requires HDMI and sample history, with DMA sync OFF")
    endif()
    add_compile_definitions(PAULA_DMA_BLOCK_QUEUE=1)
endif()
option(PAULA_PROFILE "Measure Paula audio worker processing time (excludes waits)" OFF)
if(PAULA_PROFILE)
    if(NOT PAULA_HDMI)
        message(FATAL_ERROR "PAULA_PROFILE requires PAULA_HDMI")
    endif()
    add_compile_definitions(PAULA_PROFILE=1)
endif()
option(PAULA_DMA_SYNC "Experimental streaming DMA synchronization" OFF)
if(PAULA_HDMI)
    if((PAULA_DEFAULT_LINEAR AND PAULA_DEFAULT_CUBIC) OR
       (PAULA_DEFAULT_SINC AND (PAULA_DEFAULT_LINEAR OR PAULA_DEFAULT_CUBIC)) OR
       (PAULA_DEFAULT_BLEP AND (PAULA_DEFAULT_LINEAR OR PAULA_DEFAULT_CUBIC OR PAULA_DEFAULT_SINC)))
        message(FATAL_ERROR "Choose only one Paula interpolation default")
    endif()
    if(PAULA_DEFAULT_BLEP)
        add_compile_definitions(PAULA_DEFAULT_BLEP=1)
    endif()
    if(PAULA_DEFAULT_SINC)
        add_compile_definitions(PAULA_DEFAULT_SINC=1)
    endif()
    if(PAULA_DEFAULT_CUBIC)
        add_compile_definitions(PAULA_DEFAULT_CUBIC=1)
    endif()
    if(PAULA_DEFAULT_LINEAR)
        add_compile_definitions(PAULA_DEFAULT_LINEAR=1)
    endif()
    if(PAULA_DMA_SYNC)
        add_compile_definitions(PAULA_DMA_SYNC=1)
    endif()
    if(NOT "${PAULA_REPLAY_LATENCY_MS}" MATCHES "^(0|[1-9][0-9]?)$" OR PAULA_REPLAY_LATENCY_MS GREATER 50)
        message(FATAL_ERROR "PAULA_REPLAY_LATENCY_MS must be an integer from 0 to 50")
    endif()
    if(NOT "${PAULA_AUDIO_CORE}" MATCHES "^[13]$")
        message(FATAL_ERROR "Paula core must be 1 or 3; CPU0 and CPU2 are occupied")
    endif()
    add_compile_definitions(PAULA_HDMI=1 PAULA_AUDIO_CORE=${PAULA_AUDIO_CORE}
        PAULA_REPLAY_LATENCY_MS=${PAULA_REPLAY_LATENCY_MS})
    list(APPEND TARGET_FILES src/raspi/paula/paula.cpp src/raspi/paula/paula_live.cpp
        src/raspi/paula/paula_boot.c)
    set_source_files_properties(src/raspi/paula/paula.cpp src/raspi/paula/paula_live.cpp PROPERTIES COMPILE_OPTIONS "-fno-threadsafe-statics;-fno-builtin;-fno-tree-loop-distribute-patterns")
endif()
if(PAULA_CAPTURE OR PAULA_HDMI)
    if(NOT "${TARGET}" STREQUAL "raspi64" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "PAULA_CAPTURE requires raspi64 / pistorm")
    endif()
    add_compile_definitions(PAULA_CAPTURE=1)
    list(APPEND TARGET_FILES
        src/raspi/paula/paula_mirror.c
        src/raspi/paula/paula_probe.c)
endif()

option(PAULA_HDMI_TEST "Experimental BCM2711 boot tone" OFF)
set(PAULA_HDMI_PORT 0 CACHE STRING "Preferred HDMI port (0 or 1; live overlay override available)")
set(PAULA_HDMI_TMDS_HZ 148500000 CACHE STRING "Actual HDMI TMDS clock in Hz")
set(PAULA_HDMI_AUDIO_HZ 108000000 CACHE STRING "Actual MAI source clock in Hz")
if(PAULA_HDMI_TEST OR PAULA_HDMI)
    if(NOT "${TARGET}" STREQUAL "raspi64" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "PAULA_HDMI_TEST requires raspi64 / pistorm")
    endif()
    if(NOT "${PAULA_HDMI_PORT}" MATCHES "^[01]$")
        message(FATAL_ERROR "PAULA_HDMI_PORT must be 0 or 1")
    endif()
    if(PAULA_HDMI_TEST)
        add_compile_definitions(PAULA_HDMI_TEST=1)
    endif()
    add_compile_definitions(PAULA_HDMI_PORT=${PAULA_HDMI_PORT}
        PAULA_HDMI_TMDS_HZ=${PAULA_HDMI_TMDS_HZ} PAULA_HDMI_AUDIO_HZ=${PAULA_HDMI_AUDIO_HZ})
    list(APPEND TARGET_FILES src/raspi/hdmi_cm4_test.c)
endif()

add_executable(Emu68.elf
    ${ARCH_FILES}
    ${TARGET_FILES}
    ${BASE_FILES}
    ${EMU68_FILES}
)

if(${TARGET} STREQUAL "bcm2712" AND ${VARIANT} STREQUAL "pistorm")
    add_dependencies(Emu68.elf firmware_ps32_bcm2712.bin.gz_header)
endif()

# Disable exceptions and RTTI for all C++ files
target_compile_options(Emu68.elf
  PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti -fno-exceptions>
)

add_custom_command(
    TARGET Emu68.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -v -O binary "${CMAKE_BINARY_DIR}/Emu68.elf" "${CMAKE_BINARY_DIR}/Emu68.img"
    COMMAND ${GZIP} -f "${CMAKE_BINARY_DIR}/Emu68.img"
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

add_subdirectory(external)

target_link_libraries(Emu68.elf libdeflate_static)
target_include_directories(Emu68.elf PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/external/capstone/include)
target_include_directories(Emu68.elf PRIVATE ${CMAKE_BINARY_DIR}/include)
target_compile_definitions(Emu68.elf PRIVATE 
    EMU68_VERSION_MAJOR=${CMAKE_PROJECT_VERSION_MAJOR}
    EMU68_VERSION_MINOR=${CMAKE_PROJECT_VERSION_MINOR}
)

if(ENABLE_DISASM)
    target_compile_definitions(Emu68.elf PRIVATE EMU68_ENABLE_DISASM=1)
    target_link_libraries(Emu68.elf capstone_static)
endif()

# Before generating the version.h file, check if the patch version is empty and set it to 0 if it is
if("${CMAKE_PROJECT_VERSION_PATCH}" STREQUAL "")
    set(EMU68_VERSION_PATCH 0)
else()
    set(EMU68_VERSION_PATCH ${CMAKE_PROJECT_VERSION_PATCH})
endif()

configure_file(include/version.h.in include/version.h @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/.git/index)
