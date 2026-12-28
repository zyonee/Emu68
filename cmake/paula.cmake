# Independent PiStorm32 / BCM2711 and BCM2712 Paula HDMI fork feature.
# See documentation/paula.md for provenance, limitations and build options.
option(PAULA_CAPTURE "Enable experimental PiStorm32 Paula capture diagnostics" OFF)
option(PAULA_DIAGNOSTICS "Enable bounded Paula event tracing" OFF)
if(PAULA_DIAGNOSTICS)
    add_compile_definitions(PAULA_DIAGNOSTICS=1)
endif()
option(PAULA_HDMI "Build PiStorm32 Paula HDMI audio support" OFF)
option(PAULA_HDMI_TEST "Experimental BCM2711 boot tone" OFF)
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
option(PAULA_PROFILE "Measure Paula audio worker processing time (excludes waits)" OFF)
if(PAULA_PROFILE)
    if(NOT PAULA_HDMI)
        message(FATAL_ERROR "PAULA_PROFILE requires PAULA_HDMI")
    endif()
    add_compile_definitions(PAULA_PROFILE=1)
endif()
# Retired cache settings are deliberately ignored, including cached OFF values
# from pre-6B builds. Warn about migration rather than silently changing defaults.
set(_paula_retired_options PAULA_SAMPLE_HISTORY PAULA_EARLY_PREFETCH
    PAULA_DMA_BLOCK_QUEUE PAULA_DMA_SYNC PAULA_AUDIO_CORE PAULA_REPLAY_LATENCY_MS
    PAULA_DEFAULT_LINEAR PAULA_DEFAULT_CUBIC PAULA_DEFAULT_SINC PAULA_DEFAULT_BLEP
    CM5_PAULA_PPC_EXPERIMENTAL)
set(_paula_stale_options "")
foreach(_option IN LISTS _paula_retired_options)
    if(DEFINED ${_option})
        list(APPEND _paula_stale_options ${_option})
    endif()
endforeach()
if(_paula_stale_options)
    message(WARNING "Retired Paula CMake settings ignored: ${_paula_stale_options}. Use the paula overlay for startup settings; see documentation/paula.md.")
endif()
if(PAULA_HDMI AND "${TARGET}" STREQUAL "bcm2712")
    if(NOT "${VARIANT}" STREQUAL "pistorm" OR PAULA_HDMI_TEST OR PAULA_SAMPLE_AUDIT)
        message(FATAL_ERROR "CM5 Paula requires bcm2712 / pistorm; CM4 tone and physical sample audit are unsupported")
    endif()
    add_compile_definitions(CM5_PAULA_HDMI=1)
    # P7: automatically select the hardware-tested P6.1 coexistence path.
    # Retain its internal define to keep the runtime code byte-for-byte unchanged.
    # The former user option is retired; diagnostics still exclude PPC.
    if(NOT PAULA_DIAGNOSTICS)
        add_compile_definitions(CM5_PAULA_PPC_EXPERIMENTAL=1)
    endif()
    list(APPEND TARGET_FILES src/bcm2712/hdmi_audio_live.c src/bcm2712/hdmi_audio_pcm.c
        src/bcm2712/hdmi_audio_runtime.c)
endif()
if(PAULA_HDMI)
    # These are correctness features, not independent user-selectable options.
    # Keep internal guards for the standalone capture-only developer build.
    add_compile_definitions(PAULA_HDMI=1 PAULA_SAMPLE_HISTORY=1
        PAULA_EARLY_PREFETCH=1 PAULA_DMA_BLOCK_QUEUE=1)
    list(APPEND TARGET_FILES src/raspi/paula/paula.cpp src/raspi/paula/paula_live.cpp
        src/raspi/paula/paula_boot.c)
    set_source_files_properties(src/raspi/paula/paula.cpp src/raspi/paula/paula_live.cpp PROPERTIES COMPILE_OPTIONS "-fno-threadsafe-statics;-fno-builtin;-fno-tree-loop-distribute-patterns")
endif()
if(PAULA_CAPTURE OR PAULA_HDMI)
    if(NOT "${VARIANT}" STREQUAL "pistorm" OR
       (NOT "${TARGET}" STREQUAL "raspi64" AND NOT (PAULA_HDMI AND "${TARGET}" STREQUAL "bcm2712")))
        message(FATAL_ERROR "PAULA_CAPTURE requires raspi64 / pistorm or PAULA_HDMI on bcm2712 / pistorm")
    endif()
    add_compile_definitions(PAULA_CAPTURE=1)
    list(APPEND TARGET_FILES
        src/raspi/paula/paula_mirror.c
        src/raspi/paula/paula_probe.c)
endif()

set(PAULA_HDMI_PORT 0 CACHE STRING "Preferred HDMI port (0 or 1; auto selection and boot tone)")
set(PAULA_HDMI_TMDS_HZ 148500000 CACHE STRING "Actual HDMI TMDS clock in Hz")
set(PAULA_HDMI_AUDIO_HZ 108000000 CACHE STRING "Actual MAI source clock in Hz")
if(PAULA_HDMI AND "${TARGET}" STREQUAL "bcm2712")
    if(NOT "${PAULA_HDMI_PORT}" STREQUAL "0")
        message(FATAL_ERROR "CM5 Paula supports HDMI0 only")
    endif()
    add_compile_definitions(PAULA_HDMI_PORT=0)
elseif(PAULA_HDMI_TEST OR PAULA_HDMI)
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

# Independent CM5 HDMI hardware diagnostic; not Paula capture or playback.
option(CM5_HDMI_PROBE "Read BCM2712 HDMI0 audio state at boot" OFF)
if(CM5_HDMI_PROBE)
    if(NOT "${TARGET}" STREQUAL "bcm2712" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "CM5_HDMI_PROBE requires bcm2712 / pistorm")
    endif()
    if(PAULA_CAPTURE OR PAULA_HDMI OR PAULA_HDMI_TEST OR PAULA_DIAGNOSTICS OR
       PAULA_SAMPLE_AUDIT OR PAULA_PCM_CAPTURE OR PAULA_PROFILE)
        message(FATAL_ERROR "CM5_HDMI_PROBE requires all Paula flags OFF")
    endif()
    add_compile_definitions(CM5_HDMI_PROBE=1)
    list(APPEND TARGET_FILES src/bcm2712/hdmi_audio_probe.c)
endif()

option(CM5_HDMI_TONE "Bounded BCM2712 HDMI0 1080p60 audio test" OFF)
if(CM5_HDMI_TONE)
    if(NOT "${TARGET}" STREQUAL "bcm2712" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "CM5_HDMI_TONE requires bcm2712 / pistorm")
    endif()
    if(CM5_HDMI_PROBE OR PAULA_CAPTURE OR PAULA_HDMI OR PAULA_HDMI_TEST OR
       PAULA_DIAGNOSTICS OR PAULA_SAMPLE_AUDIT OR PAULA_PCM_CAPTURE OR PAULA_PROFILE)
        message(FATAL_ERROR "CM5_HDMI_TONE requires all Paula flags and CM5_HDMI_PROBE OFF")
    endif()
    add_compile_definitions(CM5_HDMI_TONE=1)
    list(APPEND TARGET_FILES src/bcm2712/hdmi_audio_tone.c src/bcm2712/hdmi_audio_pcm.c)
endif()

option(CM5_HDMI_PCM_TEST "Bounded BCM2712 HDMI0 continuous PCM test" OFF)
if(CM5_HDMI_PCM_TEST)
    if(NOT "${TARGET}" STREQUAL "bcm2712" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "CM5_HDMI_PCM_TEST requires bcm2712 / pistorm")
    endif()
    if(CM5_HDMI_PROBE OR CM5_HDMI_TONE OR CM5_BOOT_TRACE OR PAULA_CAPTURE OR
       PAULA_HDMI OR PAULA_HDMI_TEST OR PAULA_DIAGNOSTICS OR PAULA_SAMPLE_AUDIT OR
       PAULA_PCM_CAPTURE OR PAULA_PROFILE)
        message(FATAL_ERROR "CM5_HDMI_PCM_TEST requires all other diagnostic and Paula flags OFF")
    endif()
    add_compile_definitions(CM5_HDMI_PCM_TEST=1)
    list(APPEND TARGET_FILES src/bcm2712/hdmi_audio_tone.c src/bcm2712/hdmi_audio_pcm.c)
endif()

# Local BCM2712 splash log. Independent of Paula capture and HDMI audio.
option(CM5_BOOT_TRACE "Mirror bounded BCM2712 CPU0 boot logs to the splash" OFF)
if(CM5_BOOT_TRACE)
    if(NOT "${TARGET}" STREQUAL "bcm2712" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "CM5_BOOT_TRACE requires bcm2712 / pistorm")
    endif()
    if(CM5_HDMI_PROBE OR CM5_HDMI_TONE OR PAULA_CAPTURE OR PAULA_HDMI OR
       PAULA_HDMI_TEST OR PAULA_DIAGNOSTICS OR PAULA_SAMPLE_AUDIT OR
       PAULA_PCM_CAPTURE OR PAULA_PROFILE)
        message(FATAL_ERROR "CM5_BOOT_TRACE requires all Paula and CM5 HDMI flags OFF")
    endif()
    add_compile_definitions(CM5_BOOT_TRACE=1)
endif()

# Explicit one-shot CPU1 runtime diagnostic for the independent Paula fork.
option(CM5_HDMI_RUNTIME_TEST "Bounded BCM2712 CPU1 continuous PCM test" OFF)
if(CM5_HDMI_RUNTIME_TEST)
    if(NOT "${TARGET}" STREQUAL "bcm2712" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "CM5_HDMI_RUNTIME_TEST requires bcm2712 / pistorm")
    endif()
    if(CM5_HDMI_PROBE OR CM5_HDMI_TONE OR CM5_HDMI_PCM_TEST OR CM5_BOOT_TRACE OR
       PAULA_CAPTURE OR PAULA_HDMI OR PAULA_HDMI_TEST OR PAULA_DIAGNOSTICS OR
       PAULA_SAMPLE_AUDIT OR PAULA_PCM_CAPTURE OR PAULA_PROFILE)
        message(FATAL_ERROR "CM5_HDMI_RUNTIME_TEST requires all other diagnostic and Paula flags OFF")
    endif()
    add_compile_definitions(CM5_HDMI_RUNTIME_TEST=1)
    list(APPEND TARGET_FILES src/bcm2712/hdmi_audio_runtime.c src/bcm2712/hdmi_audio_pcm.c)
endif()

# CM5-D1: capture only, no renderer, additional bus reads or audio worker.
option(CM5_PAULA_CAPTURE_TEST "BCM2712 logical Paula/Chip RAM capture diagnostic" OFF)
option(CM5_PAULA_CACHE_TEST "BCM2712 checked Chip RAM cache diagnostic" OFF)
if(CM5_PAULA_CAPTURE_TEST AND CM5_PAULA_CACHE_TEST)
    message(FATAL_ERROR "Select only one CM5 Paula diagnostic")
endif()
if(CM5_PAULA_CAPTURE_TEST OR CM5_PAULA_CACHE_TEST)
    if(NOT "${TARGET}" STREQUAL "bcm2712" OR NOT "${VARIANT}" STREQUAL "pistorm")
        message(FATAL_ERROR "CM5_PAULA_CAPTURE_TEST requires bcm2712 / pistorm")
    endif()
    if(CM5_HDMI_PROBE OR CM5_HDMI_TONE OR CM5_HDMI_PCM_TEST OR CM5_BOOT_TRACE OR
       CM5_HDMI_RUNTIME_TEST OR PAULA_CAPTURE OR PAULA_HDMI OR PAULA_HDMI_TEST OR
       PAULA_DIAGNOSTICS OR PAULA_SAMPLE_AUDIT OR PAULA_PCM_CAPTURE OR PAULA_PROFILE)
        message(FATAL_ERROR "CM5_PAULA_CAPTURE_TEST requires all other diagnostic and Paula flags OFF")
    endif()
    add_compile_definitions(CM5_PAULA_CAPTURE_TEST=1 PAULA_CAPTURE=1 PAULA_DIAGNOSTICS=1)
    if(CM5_PAULA_CACHE_TEST)
        add_compile_definitions(CM5_PAULA_CACHE_TEST=1)
    endif()
    list(APPEND TARGET_FILES src/raspi/paula/paula_mirror.c src/raspi/paula/paula_probe.c)
endif()
