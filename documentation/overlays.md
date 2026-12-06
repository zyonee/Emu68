# Emu68 overlays

## Introduction

Starting with Emu68 1.1 the use of cmdline.txt for adjusting Emu68 parameters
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

## emu68.dtbo

Main overlay controlling behavior of Emu68 with following parameters:

| Parameter             | Description                                                                     |
| --------------------- | ------------------------------------------------------------------------------- |
| ``no_fpu``            | Disables the FPU entirely. Every FPU instruction will throw an exception        |
| ``interpreter``       | Enable interpreter which activates when instruction cache is disabled           |
| ``vbr_move``          | Forces 68040.library to move VBR to FAST memory                                 |
| ``m68k_jit_size=num`` | The integer ``num`` determines size of the M68k JIT cache in megabytes          |
| ``ppc_enable``        | Activates PPC JIT translator running in parallel on another AArch64 CPU core    |
| ``ppc_jit_size=num``  | The integer ``num`` determines size of the PPC JIT cache in megabytes           |
| ``ICNT=num``          | Maximal number of m68k instructions per JIT block is limited to at most ``num`` |
| ``CCRD=num``          | Maximal scan depth for CCR optimizer limited to ``num`` instructions            |
| ``IRNG=num``          | Maximal distance for branch inlining                                            |
| ``SC``                | Forces chip-slowdown by adding special delays into JIT-ed code                  |
| ``SCS=num``           | Instruction distance at which the slowdowns are added                           |
| ``FP0``               | When enabled, first 4KB will be mapped to ARM FAST memory instead of CHIP       |
| ``BW``                | When enabled, some chipset accesses will be held as long as blitter is active   |
| ``DBF``               | When enabled, empty DBF loop will be explicitly slowed down                     |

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
| `core` | 1 or 3 | 1 |
| `latency` | 0–50 milliseconds | 50 |
| `hdmi_port` | `auto`, `0`, `1` | auto |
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
Auto prefers the CMake `PAULA_HDMI_PORT` (normally 0), using the other port if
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


### diagnostic.dtbo
This overlay controls several diagnostic features of Emu68 with following parameters:

| Parameter                 | Description                                                                                    |
| ------------------------- | ---------------------------------------------------------------------------------------------- |
| ``buptest``               | Enables simplistic bus test of the pistorm                                                     |
| ``bupiter=num``           | The integer ``num`` determines number of bus test loops to run                                 |
| ``bupsize=num``           | The integer ``num`` determines the number of kilobytes to test, starting from address 0        |
| ``membench``              | Enables small memory benchmark of the pistorm                                                  |
| ``membase=num``           | The integer ``num`` determines the base address where benchmark should work                    |
| ``memsize=num``           | The integer ``num`` determines the block size in kilobytes where benchmarks shall run          |
| ``debug_not_implemented`` | When enabled, unimplemented instructions will be also reported over the debug interface        |
| ``debug``                 | Enables debug output of JIT translator. Use with care as it will generate really a lot of data |
| ``disassemble``           | Enables side-by-side debug output of M68k/PPC and translated AArch64 code                      |
| ``dump_dt``               | Writes whole device tree to the debug output on Emu68 start                                    |

### noscsi.dtbo

This is a parameter-less overlay. When loaded, Emu68 will shadow IDE interface registers
effectively disallowing AmigaOS to detect any harddrive on the IDE bus. Useful if your
amiga tends to hang for a long time attempting to detect a non existing harddisk.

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

### sdhc.dtbo

This overlay controls behavior of the ``brcm-sdhc.device`` driver used by Pi3 and PiZero2 models.
It controls the device driver through following parameters:

| Parameter       | Description                                                                |
| --------------- | -------------------------------------------------------------------------- |
| ``disable``     | Deactivates the device driver entirely                                     |
| ``low_speed``   | Disables high-speed (usually 50MHz) mode of operation                      |
| ``clock=num``   | Overclocks high-speed mode to ``num`` MHz                                  |
| ``verbose=num`` | Increases verbosity of the driver to ``num``                               |
| ``rawputchar``  | Additionaly redirects the debug output to RawPutChar exec function         |
| ``unit0=``      | Makes the unit 0 hidden (``off``), read-only (``ro``) or writable (``rw``) |

### emmc.dtbo

This overlay controls behavior of the ``brcm-emmc.device`` driver used by Pi4 and CM4 models.
It controls the device driver through following parameters:

| Parameter       | Description                                                                |
| --------------- | -------------------------------------------------------------------------- |
| ``disable``     | Deactivates the device driver entirely                                     |
| ``low_speed``   | Disables high-speed (usually 50MHz) mode of operation                      |
| ``clock=num``   | Overclocks high-speed mode to ``num`` MHz                                  |
| ``verbose=num`` | Increases verbosity of the driver to ``num``                               |
| ``rawputchar``  | Additionaly redirects the debug output to RawPutChar exec function         |
| ``unit0=``      | Makes the unit 0 hidden (``off``), read-only (``ro``) or writable (``rw``) |
| ``irq``         | Enables using of IRQs by the driver                                        |
| ``dma``         | Enables using of DMA by the driver, auto-enables IRQs too                  |

### unicam.dtbo

This is the overlay to enable and control unicam interface which allows using either Framethrower
or C790 compatible HDMI to CSI converters. Please note that due to large number of parameters, this
overlay may eventually need the ``dtparam=`` entries. Following parameters are most important:

| Parameter   | Description                                                                                        |
| ----------- | -------------------------------------------------------------------------------------------------- |
| ``boot``    | Enable Framethrower/c790 on boot                                                                   |
| ``w=num``   | Limit visible width of the image to ``num`` pixels                                                 |
| ``h=num``   | Limit visible height of the image to ``num`` pixels                                                |
| ``x=num``   | If visible image width is smaller than the full width, define horizontal offset to ``num`` pixels  |
| ``y=num``   | If visible image height is smaller than the full heightz, define vertical offset to ``num`` pixels |
| ``asp=num`` | Correct aspect ratio of the image, 1000 is default, other values stretch the image                 |
| ``smooth``  | Enable smooth upscaling of the image                                                               |
| ``int``     | Allow only integer upscaling (x1, x2, etc)                                                         |
| ``ph=num``  | Adjust phase parameter for upscaler with ``num`` between 0 and 255                                 |
| ``b=num``   | Adjust B parameter of Mitchell-Netravali upscaler with ``num`` between 0 and 1000                  |
| ``c=num``   | Adjust C parameter of Mitchell-Netravali upscaler with ``num`` between 0 and 1000                  |
| ``sc=num``  | Adjust Framethrower scanlines for non-laced modes with ``num`` between 0 and 4                     |
| ``scl=num`` | Adjust Framethrower scanlines for laced modes with ``num`` between 0 and 4                         |
| ``type=x``  | Allows to switch from default Framethrower mode (``ft``) to C790 mode (``c790``)                   |
