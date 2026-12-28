# Emu68 overlays

## Introduction

Starting with Emu68 26.0 the use of cmdline.txt for adjusting Emu68 parameters
is obsolete. Instead, device tree overlays can be injected through config.txt into
the device tree visible and maintained by Emu68.

This change has several advantages over the previous use of cmdline.txt. First, the
command line text file had to be really a single line. The startup subsystem of RaspberryPi
is not capable of merging several lines together. Further, the overlay mechanism allows one
to selectively load the overlay objects (.dtbo files) depending on the Pi model or depenending
on other parameters such as e.g. GPIO configuration at the moment where start.elf is active.

## Loading overlays

Loading the overlays is simple. Just open the config.txt file (or any part of config which
gets included) and add following:

```
dtoverlay=overlay_file_name
```

where ```overlay_file_name``` stands for the overlay that should be loaded, **without the .dtbo
extension**. If there are some boot-time adjustable parameters for that overlay, you can append
them, comma-separated, right after the overlay file name. For example, if unicam overlay shall 
be loaded, enabled on boot and set to smooth pixel scaling mode and scanlines parameter set to 3,
 the proper line for loading it would be

```
dtoverlay=unicam,boot,smooth,sc=3
```

Another way to parametrize the overlay is to use the ``dtparam=`` entry in config.txt, followed with
the parameter that should be applied to the overlay. This entry does refer to **the last loaded** 
overlay file and can be repeated many times. Therefore, one could re-write the example above to 
following version:

```
dtoverlay=unicam
dtparam=boot
dtparam=smooth
dtparam=sc=3
```

Please remember, one ``dtoverlay=`` loads a single overlay object, only. If you want to load another
overlay, simple put an additional line in config.txt starting with ``dtoverlay=``.

## Main overlay and CM4 antenna option

During the boot process of the raspberry pi, the start.elf file applies one "silent" overlay to the
device tree, which adjusts some of the device tree entries based on the Pi model. This overlay has 
no name, but may be very important for CM4 users willing to work with the WiFi and external antenna.
This overlay is active before and other overlay file has been loaded, but can be re-referenced in the
config file at any time by using empty overlay name, as shown below:

```
dtoverlay=
```

Once this overlay is activated, CM4 users can enable the external antenna by applying the ``ant2`` parameter:

```
dtparam=ant2
```

## List of overlays and their parameters

Below you will find the list of the overlays and their parameters

### emu68.dtbo

Main overlay controlling behavior of Emu68 with following parameters:

| Parameter             | Description                                                                                   |
| --------------------- | --------------------------------------------------------------------------------------------- |
| ``no_fpu``            | Disables the FPU entirely. Every FPU instruction will throw an exception                      |
| ``interpreter``       | Enable interpreter which activates when instruction cache is disabled. Alias: ``INT``         |
| ``vbr_move``          | Requests 68040.library to move VBR to FAST memory                                             |
| ``z3_disable``        | Disables all virtual Zorro boards of Emu68, including the one with boot-time drivers          |
| ``m68k_jit_size=num`` | Size of the M68k JIT cache in MB, at least 4, rounded up to an even number, default is 64     |
| ``ppc_enable``        | Activates PPC JIT translator running in parallel on another AArch64 CPU core                  |
| ``ppc_jit_size=num``  | Size of the PPC JIT cache in MB, limits and default as above. Used only if PPC is enabled     |
| ``ICNT=num``          | Maximal number of m68k instructions per JIT block, 1 to 256, default is 256                   |
| ``CCRD=num``          | Maximal scan depth for CCR optimizer in instructions, 0 (off) to 31, default is 20            |
| ``IRNG=num``          | Maximal distance for branch inlining in bytes, 0 (off) to 65535, default is 8191              |
| ``SC``                | Slows down code running from CHIP memory by adding extra reads. Alias: ``chip_slowdown``      |
| ``SCS=num``           | Number of instructions skipped between two slowdowns, 0 (none) to 7, default is 1             |
| ``BW``                | CPU accesses to blitter registers will be held as long as blitter is active                   |
| ``DBF``               | Empty DBF loops in CHIP memory will be explicitly slowed down. Alias: ``dbf_slowdown``        |
| ``args=text``         | Stores ``text`` in the ``args`` property of the ``/emu68`` node. Emu68 itself does not use it |

Values outside of the allowed range are adjusted to the nearest valid one.

### paula.dtbo

Boot configuration for builds with `PAULA_HDMI=ON`. Load this separate
`paula.dtbo` overlay in `config.txt` (do not replace your existing `emu68`
overlay). Live HDMI audio is **disabled by default**, including when the overlay
is missing or an older reconstruction-only overlay is installed. Enable it
explicitly, for example:

```
dtoverlay=paula,enabled=on,core=1,reconstruction=blep,latency=50,hdmi_port=auto
```

| Parameter | Values | Default |
| --- | --- | --- |
| `enabled` | `on`, `off` (or bare `enabled` to enable) | off |
| `core` | BCM2711: 1 or 3; BCM2712: 1 only | 1 |
| `latency` | 0–50 milliseconds | 50 |
| `hdmi_port` | BCM2711: `auto`, `0`, `1`; BCM2712: `auto`, `0` | auto |
| `reconstruction` | `default`, `nearest`, `linear`, `cubic`, `sinc`, `blep` | nearest |
| `volume` | 0–100 percent (linear amplitude) | 100 |
| `stereo` | 0–100 percent (0 mono, 100 original hard pan) | 100 |
| `filter` | `auto`, `on`, `off` (A1200 switchable LED filter) | auto |
| `analog` | `a1200`, `raw` (fixed analog response) | a1200 |
| `timing` | `frame`, `subframe` (CPU register event timing) | subframe |

A minimal configuration is `dtoverlay=paula,enabled=on`. A build without
`PAULA_HDMI` cannot start live HDMI audio from this overlay. Use the updated
`paula.dtbo` with the updated kernel, and reboot the Pi to reload `config.txt`.

CPU1 belongs to asynchronous serial logging if enabled; CPU3 belongs to PPC
emulation if enabled. CPU0 and CPU2 are not supported. An invalid core or a
conflict disables Paula instead of moving it to another core. Invalid latency
and HDMI port values fall back to 50 ms and auto, respectively.
On BCM2712, auto means HDMI0 only. Normal live builds with diagnostics OFF
permit CPU1 Paula alongside CPU3 PPC (CM5-P7); use the normal `ppc` overlay.
Guest reset rearm requires fresh audio/PPC pause confirmation and link
restoration. Failure disables Paula until a full Emu68 reboot.
Diagnostic live builds still exclude PPC; the old CMake coexistence opt-in
is retired. See [CM5-P7](paula.md#cm5-p7-consolidate-the-ppc-coexistence-build-policy).
Use the `vc5-hdmi` overlay for supported physical output modes (not RTG
canvas size); DVI, scrambling and runtime physical mode changes are not
supported by Paula. See [CM5 release candidate](paula.md#cm5-e4-dual-platform-release-candidate).
On BCM2711, auto prefers the CMake `PAULA_HDMI_PORT` (normally 0), using the other port if
its HDMI packet RAM is enabled and the preferred port is not. An explicit port
never falls back to the other port. HDMI firmware setup and clock requirements
are unchanged; a busy or unavailable selected port is not driven.

| `reconstruction` | Description |
| --- | --- |
| `default` | Nearest (the standard default) |
| `nearest` | Original sample-and-hold reconstruction |
| `linear` | Two-point linear interpolation |
| `cubic` | Four-point cubic interpolation |
| `sinc` | Windowed-sinc reconstruction |
| `blep` | Band-limited step reconstruction |

Names are lowercase. An omitted or unrecognized reconstruction value retains
nearest. The overlay selects startup settings;
PaulaMixer v5 commands may still change the reconstruction mode during
playback. Runtime commands do not change `config.txt` or the worker core.

For example, `dtoverlay=paula,enabled=on,reconstruction=blep,volume=70,stereo=60`
starts with 70% linear amplitude and 60% stereo separation. 0% volume is
mute; 0% stereo mixes both outputs to mono using (L+R)/2; 100% stereo is
original Paula LRRL panning. Out-of-range or malformed values fall back
independently to 100. Existing overlays without the fields still work.

The `filter=auto` default follows CIA-A PA1 (active low when configured as
output). The captured state changes are replayed with the audio timestamps;
`filter=on` and `filter=off` override only HDMI, not the physical LED or CIA.
The model is the A1200 Rev.2 switchable Sallen-Key section (natural frequency
3090.53 Hz, Q 0.6602), at 48 kHz with a 16-frame transition. This is not a
complete analog circuit simulation. Invalid filter values use auto.

`analog=a1200` adds the normalized Rev.2 fixed feedback and output coupling/EMI
response, including DC blocking, regardless of LED state. `analog=raw` bypasses
only those new fixed sections, retaining the selected `filter` policy. Invalid
or omitted analog values select `a1200`. Both are boot-only settings. See
[fixed analog output response](paula.md#fixed-analog-output-response-stage-8a)
for component values and limitations.

`timing=frame` preserves the established replay model. `timing=subframe`
splits the 48 kHz frame at observed CPU register-write timestamps;
output filters, BLEP rings and mixer controls still advance once per frame.
This mode is not cycle-exact. Following hardware listening tests it is the
default from Stage 8C. Invalid or absent values select `subframe`; an old
overlay containing `timing = "frame"` still selects frame. See
[CPU register event sub-frame timing](paula.md#cpu-register-event-sub-frame-timing-stage-8b).

Build the supported native AmigaOS tools with
`sh scripts/paula/amiga/build_tools.sh` (M68k AmigaOS GCC required). Copy
`PaulaVolume` and `PaulaStereo` from `build/paula-tools` to C: and set
executable protection if needed. `PaulaVolume 70` and `PaulaStereo 60`
change only the requested field on the existing PaulaMixer v5 interface.
The commands accept one decimal integer 0–100, return 0 on accepted request
or 20 on invalid arguments, unavailable renderer or incompatible firmware.
Success is silent; errors are reported. The five reconstruction commands
use the same capability discovery and mixer update logic. Runtime changes
use the existing short ramps and survive an Amiga reset while the same
Emu68 instance runs; they do not persist across an Emu68 reboot. No change
is made to physical Paula audio. Historical HUNK generators are retained
for old development builds but do not perform safe discovery.

With live HDMI disabled or its selected core occupied, the capture ring, cache
service and audio worker remain inactive. The large sample and history arrays
are allocated from the Emu68 kernel heap only when capture is armed (7.25 MiB
with sample history, 2 MiB without). The same capacity remains available when
active. Metadata, coefficient tables and compiled diagnostic storage remain
reserved; this does not change the fixed kernel/guest memory partition.
Allocation failure leaves capture and live HDMI disabled and does not migrate
the worker to another core. An independent capture-only or boot-tone-only
developer build retains its original behaviour except for allocation failure.
In a combined live-HDMI/boot-tone build, the tone is also skipped when live
HDMI is disabled, its core is unavailable or capture allocation fails. The tone
uses the compile-time HDMI port. Diagnostic features and correctness experiments
remain compile-time options for now.

For performance testing, build with `-DPAULA_PROFILE=ON` (default OFF). Build
`PaulaPerf` with `sh scripts/paula/amiga/build_tools.sh` and copy it to C:. It reads the 128-word Paula probe bank without arming the trace.
Wait for at least two reporting intervals after a mode change, then run e.g.
`PaulaPerf > RAM:blep.txt`. Transfer the snapshots to the host and use
`python3 scripts/paula/read_performance.py blep.txt nearest.txt`.
The profile fields report the previous roughly one-second interval: total work
in architectural timer ticks, peak per-frame work, frames, and frames over
budget (words 123–126). Word 127 gives allocated mirror heap bytes even without
profiling. Work includes mixer, recovery, register/sample history replay,
rendering and PCM conversion, but excludes clock pacing and MAI FIFO waits,
FIFO writes and reporting. It is not whole-core utilization or CPU0 bus cost.
The profiling clock reads add overhead; disable profiling for a normal build.
The snapshot can straddle a reporting boundary; take repeated samples for a
stable result. The host regression/benchmark harness can be run with
`sh scripts/paula/test_performance.sh <stage-5G-commit>`.

### ppc.dtbo

This is a parameter-less overlay. When loaded, it activates the PPC JIT translator, exactly like the
``ppc_enable`` parameter of emu68.dtbo does. It is sufficient to use one of them. The size of PPC JIT cache
can be still adjusted with the ``ppc_jit_size`` parameter of emu68.dtbo.

### diagnostic.dtbo

This overlay controls several diagnostic features of Emu68 with following parameters:

| Parameter                 | Description                                                                                    |
| ------------------------- | ---------------------------------------------------------------------------------------------- |
| ``buptest``               | Enables simplistic bus test of the pistorm. Overwrites the tested CHIP memory                  |
| ``bupiter=num``           | The integer ``num`` determines number of bus test loops to run, default is 5                   |
| ``bupsize=num``           | Number of kilobytes to test, starting from address 0, default is 256                           |
| ``membench``              | Enables small memory benchmark of the pistorm. Overwrites the tested CHIP memory               |
| ``membase=num``           | Reserved, has no effect yet. Reads start at address ``0x1000``, writes at address 0            |
| ``memsize=num``           | Block size in kilobytes where benchmarks shall run, default is 256                             |
| ``debug_not_implemented`` | When enabled, unimplemented instructions will be also reported over the debug interface        |
| ``debug``                 | Enables debug output of JIT translator. Use with care as it will generate really a lot of data |
| ``disassemble``           | Enables side-by-side debug output of M68k/PPC and translated AArch64 code                      |
| ``dump_dt``               | Writes whole device tree to the debug output on Emu68 start                                    |

The disassembler is included only if Emu68 was built with the ``ENABLE_DISASM`` option, which is disabled
by default. The bus test and memory benchmark are not implemented on Pi5.

### logger.dtbo

This overlay controls the serial debug output of Emu68 on Pi3 and Pi4 with following parameters:

| Parameter   | Description                                                                        |
| ----------- | ---------------------------------------------------------------------------------- |
| ``fast``    | Use fast synchronous serial protocol. Requires proper hardware such as e.g. FT232H |
| ``async``   | Write the log asynchronously from another CPU core, using a 2 MB ring buffer       |
| ``disable`` | Reserved, has no effect yet                                                        |

### logo.dtbo

This overlay selects the color theme of the boot logo:

| Parameter      | Description                                  |
| -------------- | -------------------------------------------- |
| ``color=name`` | Name of the color theme, default is ``gray`` |

Available themes are ``gray``, ``black``, ``purple``, ``clay``, ``regal``, ``reef``, ``orchid``, ``dune``,
``ember``, ``moss``, ``bone``, ``wb13``, ``wb20`` and ``wb20i``.

### pistorm.dtbo

This overlay is meant to control the PiStorm bus protocol. Its parameters are reserved for future use and have
no effect yet, PiStorm32-lite always uses the two-slot protocol:

| Parameter    | Description                                  |
| ------------ | -------------------------------------------- |
| ``one_slot`` | Reserved for selecting the one-slot protocol |
| ``two_slot`` | Reserved for selecting the two-slot protocol |

### slowram.dtbo

This overlay controls the "slow" memory regions. It has no effect unless at least one parameter is given:

| Parameter        | Description                                                                                  |
| ---------------- | -------------------------------------------------------------------------------------------- |
| ``enable_c0``    | Maps 512 KB of ARM memory at ``0xc00000 - 0xc7ffff``                                         |
| ``enable_c8``    | Maps 512 KB of ARM memory at ``0xc80000 - 0xcfffff``                                         |
| ``enable_d0``    | Maps 512 KB of ARM memory at ``0xd00000 - 0xd7ffff``                                         |
| ``slow_to_chip`` | Moves the 512 KB trapdoor expansion of A500 from ``0xc00000`` to CHIP memory at ``0x080000`` |

### swap_df0.dtbo

This overlay swaps the internal floppy drive DF0 with another one. Use only one of the parameters:

| Parameter    | Description        |
| ------------ | ------------------ |
| ``with_df1`` | Swaps DF0 with DF1 |
| ``with_df2`` | Swaps DF0 with DF2 |
| ``with_df3`` | Swaps DF0 with DF3 |

### noscsi.dtbo

This is a parameter-less overlay. When loaded, Emu68 will shadow IDE interface registers
effectively disallowing AmigaOS to detect any harddrive on the IDE bus. Useful if your
amiga tends to hang for a long time attempting to detect a non existing harddisk.

### softreset.dtbo

This is a parameter-less overlay. It selects what happens when the Amiga gets reset externally, e.g. with
Ctrl-Amiga-Amiga. Without the overlay the whole RaspberryPi is restarted. When loaded, only the M68k and PPC, the
peripherals of the RaspberryPi, the PiStorm firmware (PiStorm32-lite and PiStorm16) and the Amiga are reset, which is
much faster. If the M68k or PPC does not react to the reset, the whole RaspberryPi is restarted nevertheless.

The overlay has no effect on Pi5, which never restarts entirely on external reset.

### ntsc.dtbo

This is a parameter-less overlay. When loaded, Emu68 will attempt to convince AmigaOS, that 
it is running on a NTSC Amiga model.

### pal.dtbo

This is a parameter-less overlay. When loaded, Emu68 will attempt to convince AmigaOS, that 
it is running on a PAL Amiga model.

### z2ram.dtbo

This overlay allows to add Zorro II memory mapped to fast ARM memory to the Amiga. This memory
will be autodetected and configured by AmigaOS automatically. By default, 4 megabytes are mapped, 
but the amount can be controlled through an overlay parameter:

| Parameter    | Description                                                                       |
| ------------ | --------------------------------------------------------------------------------- |
| ``size=num`` | The integer ``num`` determines size of the Zorro II memory expansion in megabytes |

Allowed sizes are 1, 2, 4 and 8 megabytes. With any other value the memory expansion will be disabled.

### sdhc.dtbo

This overlay controls behavior of the ``brcm-sdhc.device`` driver used by Pi3 and PiZero2 models.
Without the overlay the driver is enabled on these models automatically. Loading the overlay enables the
driver regardless of the Pi model, unless ``disable`` is given. It controls the device driver through
following parameters:

| Parameter       | Description                                                                         |
| --------------- | ----------------------------------------------------------------------------------- |
| ``disable``     | Deactivates the device driver entirely                                              |
| ``low_speed``   | Disables high-speed (usually 50MHz) mode of operation                               |
| ``clock=num``   | Overclocks high-speed mode to ``num`` MHz, default is 50                            |
| ``verbose=num`` | Increases verbosity of the driver to ``num``, default is 0                          |
| ``rawputchar``  | Reserved, not evaluated by the driver embedded in Emu68 yet                         |
| ``unit0=``      | Makes the unit 0 hidden (``off``), read-only (``ro``, default) or writable (``rw``) |

**Warning:** Unit 0 represents the entire card, including its partition table and the boot partition.
Use ``unit0=rw`` with care.

### emmc.dtbo

This overlay controls behavior of the ``brcm-emmc.device`` driver used by Pi4, CM4 and Pi5 models.
Without the overlay the driver is enabled on these models automatically. Loading the overlay enables the
driver regardless of the Pi model, unless ``disable`` is given. It controls the device driver through
following parameters:

| Parameter       | Description                                                                         |
| --------------- | ----------------------------------------------------------------------------------- |
| ``disable``     | Deactivates the device driver entirely                                              |
| ``low_speed``   | Disables high-speed (usually 50MHz) mode of operation                               |
| ``clock=num``   | Overclocks high-speed mode to ``num`` MHz, default is 50                            |
| ``verbose=num`` | Increases verbosity of the driver to ``num``, default is 0                          |
| ``rawputchar``  | Additionally redirects the debug output to RawPutChar exec function                 |
| ``unit0=``      | Makes the unit 0 hidden (``off``), read-only (``ro``, default) or writable (``rw``) |
| ``irq``         | Enables using of IRQs by the driver                                                 |
| ``dma``         | Enables using of DMA by the driver, auto-enables IRQs too                           |

The warning about ``unit0=rw`` given for sdhc.dtbo applies here, too.

### videocore.dtbo

This overlay adjusts the memory reserved for the VideoCore P96 graphics driver:

| Parameter   | Description                                             |
| ----------- | ------------------------------------------------------- |
| ``mem=num`` | Size of the graphics memory in megabytes, default is 16 |

The minimum is 8 megabytes, larger values are rounded up to a multiple of 2 megabytes.

### cma.dtbo

This overlay reserves a contiguous block of uncached memory, which AmigaOS software can allocate from through
``cma.resource``. Without this overlay no memory is reserved.

| Parameter    | Description                                         |
| ------------ | --------------------------------------------------- |
| ``size=num`` | Size of the memory block in megabytes, default is 4 |

The size is rounded up to a multiple of 2 megabytes. Values of 1024 and above are treated as size in bytes.

### pcie.dtbo

This overlay adjusts the size of the PCIe memory window which is visible to the Amiga on models with
PCIe, such as Pi4 and CM4. It is not used on Pi5.

| Parameter           | Description                                                     |
| ------------------- | --------------------------------------------------------------- |
| ``window_size=num`` | Size of the PCIe window in megabytes, default and minimum is 64 |

The size is rounded up to a multiple of 2 megabytes. Values above 1024 are treated as size in bytes.

### vc5-hdmi.dtbo

This overlay is for Pi5 only. It selects the video mode of the first HDMI output instead of the one chosen by
the firmware:

| Parameter       | Description                                                     |
| --------------- | --------------------------------------------------------------- |
| ``width=num``   | Width of the screen in pixels                                   |
| ``height=num``  | Height of the screen in pixels                                  |
| ``refresh=num`` | Refresh rate in Hz, 50 or 60, default is 60                     |
| ``dvi=num``     | Set to 1 in order to use DVI mode instead of HDMI, default is 0 |

Supported resolutions are 640x480, 800x600, 1024x768, 1280x720, 1280x800, 1280x1024, 1360x768, 1366x768,
1440x900, 1600x900, 1680x1050, 1920x1080 and 1920x1200. If the resolution is not supported, the mode set by the
firmware is kept. With ``dvi=1`` and without ``width`` and ``height`` the firmware mode is kept too, but
switched to DVI.

### unicam.dtbo

This is the overlay to enable and control unicam interface which allows using either Framethrower
or C790 compatible HDMI to CSI converters. Please note that due to large number of parameters, this
overlay may eventually need the ``dtparam=`` entries. Following parameters are most important:

| Parameter   | Description                                                                                       |
| ----------- | ------------------------------------------------------------------------------------------------- |
| ``boot``    | Enable Framethrower/c790 on boot                                                                  |
| ``w=num``   | Limit visible width of the image to ``num`` pixels, default is 720                                |
| ``h=num``   | Limit visible height of the image to ``num`` pixels, default is 576                               |
| ``x=num``   | If visible image width is smaller than the full width, define horizontal offset to ``num`` pixels |
| ``y=num``   | If visible image height is smaller than the full height, define vertical offset to ``num`` pixels |
| ``asp=num`` | Correct aspect ratio of the image, 1000 is default, other values stretch the image                |
| ``smooth``  | Enable smooth upscaling of the image                                                              |
| ``int``     | Allow only integer upscaling (x1, x2, etc)                                                        |
| ``ph=num``  | Adjust phase parameter for upscaler with ``num`` between 0 and 255, default is 64                 |
| ``b=num``   | Adjust B parameter of Mitchell-Netravali upscaler with ``num`` between 0 and 1000, default is 200 |
| ``c=num``   | Adjust C parameter of Mitchell-Netravali upscaler with ``num`` between 0 and 1000, default is 400 |
| ``sc=num``  | Adjust Framethrower scanlines for non-laced modes, from 0 (strongest) to 4 (none, default)        |
| ``scl=num`` | Adjust Framethrower scanlines for laced modes, from 0 (strongest) to 4 (none, default)            |
| ``type=x``  | Allows to switch from default Framethrower mode (``ft``) to C790 mode (``c790``)                  |

The remaining parameters describe the signal received from the converter and usually do not need to be changed.
The ``type`` parameter sets ``bpp``, ``mode`` and ``order`` to matching values, so if you want to change any of
them, do it after ``type``:

| Parameter           | Description                                                                                               |
| ------------------- | --------------------------------------------------------------------------------------------------------- |
| ``full_width=num``  | Full width of the received image in pixels, default is 720                                                |
| ``full_height=num`` | Full height of the received image in pixels, default is 576                                               |
| ``bpp=num``         | Bits per pixel of the received image, 16 for Framethrower (default), 24 for C790                          |
| ``mode=num``        | CSI data type of the received image, 34 for Framethrower (default), 36 for C790                           |
| ``order=x``         | Order of color components, ``rgb`` (default) or ``bgr``                                                   |
| ``scaler=num``      | Scaler mode, default is 3                                                                                 |
| ``lanes=num``       | Number of CSI data lanes, default is 1. Not evaluated by the embedded unicam.resource                     |
| ``ftmode=x``        | Framethrower mode, ``a1000``, ``ocs`` (default) or ``ecs``. Not evaluated by the embedded unicam.resource |
