# Paula HDMI in the zyonee Emu68 fork

## Provenance and attribution

**The Paula HDMI integration and its subsequent development in this fork were AI-generated using OpenAI ChatGPT.** Björn Hutmacher (GitHub: `zyonee`) directed the development, defined requirements, selected features, built and tested the generated patches on physical Amiga/PiStorm hardware, and reported results. He is not claiming to have authored the integration code. The AI-generated changes have been iteratively tested; this is not a claim of independent human source-code review.

This work builds on the original **PaulaStorm** project (whose README also identifies it as AI-coded), specifically the supplied `paulastorm-main.zip` snapshot with Git archive ID `8cdf0141ca3c0b797aceb3d190134f8fd5fce6a8`. That project targets PiStorm Classic on a Pi 3A+; this fork adapts the approach to PiStorm32 and BCM2711 HDMI audio. Its Paula renderer derives from [amiga-paula-8364-emulator](https://github.com/akustikrausch/amiga-paula-8364-emulator) by Akustikrausch (Andreas Wendorf). The original MIT copyright notice and license are retained in [`src/raspi/paula/LICENSE`](../src/raspi/paula/LICENSE). Existing Emu68 licensing and attribution are unchanged. The Emu68 source baseline for this integration is `b10239e71f4009dacf387bf6a7a495b2edcae45b`.

This is an **independent fork feature**, not an official Emu68 or PiStorm feature or an upstream-supported change. The upstream contributor rules explicitly reject chipset emulation on the PiStorm target and additional magic-address control interfaces. The fork intentionally diverges in these areas; no change to upstream policy or approval is implied. Do not run these mixer/diagnostic tools on unrelated Emu68 versions or other hardware.

## Building and enabling

Use the existing raspi64 / pistorm build procedure and add `-DPAULA_HDMI=ON`. The default build without this option does not include live Paula support. Sample history, early prefetch and the ordered DMA block queue are now mandatory parts of the live build. They were formerly experimental CMake options.

Install the kernel and matching `overlays/paula.dtbo` to the Pi boot partition. Preserve your existing `config.txt` and other overlays. Add:

```ini
dtoverlay=paula,enabled=on
```

Or configure the worker and output explicitly:

```ini
dtoverlay=paula,enabled=on,core=1,reconstruction=blep,latency=50,hdmi_port=auto,volume=100,stereo=100,filter=auto
```

See the [overlay reference](overlays.md#pauladtbo) for the complete parameter table. With no overlay, or `enabled=off`, live capture, allocation and the worker are not activated. The optional boot tone is a separate developer feature: a tone-only build (`PAULA_HDMI_TEST=ON`, `PAULA_HDMI=OFF`) can still use HDMI independently of the overlay. In live builds the tone is gated by successful live capture startup.

The fixed fallback startup settings are core 1, 50 ms replay latency, nearest reconstruction, 100% volume and stereo, automatic HDMI port and automatic LED filter. The auto port preference defaults to port 0. CPU0 runs M68k and owns physical bus access; CPU2 is reserved for PiStorm housekeeping. CPU1 is available only without asynchronous serial logging; CPU3 only without PPC emulation. Conflicts disable Paula, never move it to another core.

### Migration from development stages

The following CMake settings are retired: `PAULA_SAMPLE_HISTORY`, `PAULA_EARLY_PREFETCH`, `PAULA_DMA_BLOCK_QUEUE`, `PAULA_DMA_SYNC`, `PAULA_AUDIO_CORE`, `PAULA_REPLAY_LATENCY_MS`, and `PAULA_DEFAULT_LINEAR`, `PAULA_DEFAULT_CUBIC`, `PAULA_DEFAULT_SINC`, `PAULA_DEFAULT_BLEP`. Old cached values are ignored and produce a migration warning. Use `core`, `latency` and `reconstruction` in the overlay instead. `reconstruction=default` now always means nearest. The unsuccessful Stage 4F forced DMA cursor synchronization implementation has been removed. Its diagnostic register slots remain reserved for compatibility.

An existing build directory can be migrated without changing the existing toolchain or target settings:

```sh
cmake .. -U 'PAULA_DEFAULT_*' -U PAULA_SAMPLE_HISTORY -U PAULA_EARLY_PREFETCH \
  -U PAULA_DMA_BLOCK_QUEUE -U PAULA_DMA_SYNC -U PAULA_AUDIO_CORE \
  -U PAULA_REPLAY_LATENCY_MS -DPAULA_HDMI=ON -DPAULA_CAPTURE=OFF \
  -DPAULA_HDMI_TEST=OFF -DPAULA_DIAGNOSTICS=OFF -DPAULA_PROFILE=OFF \
  -DPAULA_SAMPLE_AUDIT=OFF -DPAULA_PCM_CAPTURE=OFF
cmake --build . -j$(nproc)
cmake --install .
```

For a clean build, the only additional required option is `-DPAULA_HDMI=ON`.

### Developer-only CMake settings

| Setting | Purpose |
| --- | --- |
| `PAULA_CAPTURE` | Standalone capture-only investigation; off normally, implicit with HDMI |
| `PAULA_DIAGNOSTICS` | Bounded event traces (off by default); mixer and basic counters remain available |
| `PAULA_PROFILE` | Audio processing time measurements; requires HDMI |
| `PAULA_SAMPLE_AUDIT` | Sample-cache/physical-memory audit; requires HDMI and diagnostics |
| `PAULA_PCM_CAPTURE` | Five-second PCM recording; requires HDMI and diagnostics; incompatible with sample audit |
| `PAULA_HDMI_TEST` | Independent BCM2711 startup test tone; off normally |
| `PAULA_HDMI_PORT` | Auto-selection preference and test-tone port (0 by default) |
| `PAULA_HDMI_TMDS_HZ`, `PAULA_HDMI_AUDIO_HZ` | Low-level HDMI clocks, 148500000 and 108000000 Hz by default; not audio-quality controls |

## Runtime controls

Generate the existing AmigaOS commands from the source root using Python 3 (no Amiga toolchain required):

```sh
python3 scripts/paula/build_interpolation_tools.py /tmp/paula-tools
python3 scripts/paula/build_mixer_tools.py /tmp/paula-tools
python3 scripts/paula/build_performance_tool.py /tmp/paula-tools/PaulaPerf
```

Copy the commands to `C:` on the Amiga and set executable protection if necessary (`Protect C:PaulaBlep +e`, etc.). PaulaMixer v5 supports `PaulaNearest`, `PaulaLinear`, `PaulaCubic`, `PaulaSinc`, `PaulaBlep`, `PaulaVolume 0..100`, `PaulaStereo 0..100`. These commands change the active settings only; they do not edit the overlay. Filter overrides are boot configuration. `PaulaPerf` takes a read-only counter snapshot; enable `PAULA_PROFILE` to obtain meaningful processing-time measurements. Decode the snapshot with `scripts/paula/read_performance.py`.

## Implementation overview

- CPU0 observes completed CPU writes to audio registers and relevant CIA-A register writes. Physical Paula remains the source of actual hardware audio interrupts and its analog output remains active.
- An 8192-entry bounded timestamped event queue feeds the selected secondary audio core. CPU0 alone services physical Chip RAM sample reads. The worker never accesses the physical bus directly.
- The 2 MiB page cache (256-byte pages) uses generation tracking, bounded lookahead and write-through. The delayed sample view and 32768-entry write-history FIFO preserve observed CPU writes at the corresponding replay time. Early prefetch warms pages before the renderer needs them. On history overflow the worker falls back to the live cache; this is a recovery path, not a guarantee of correct historical data.
- For recognized alternating AHI-style DMA programming, complete ordered descriptors are consumed at natural block reloads; unexpected sequences fall back to ordinary latched reload behaviour. No forced cursor re-anchoring is used.
- All five waveform reconstruction modes share DMA timing. Cubic and sinc use sample history and introduce reconstruction delays; BLEP applies fractional-time DAC step corrections with a fixed 16-output-frame delay. The A1200 LED filter is modeled separately, follows observed CIA-A PA1 changes on the replay timeline, and supports forced on/off. Master gain and stereo width are independent output controls.
- HDMI receives 48 kHz stereo PCM through the BCM2711 MAI audio path. Firmware must already have configured the HDMI port with compatible clocks. The code does not configure video modes or the HDMI clock tree.
- 7.25 MiB of sample/history buffers are allocated from the kernel heap when capture is activated; disabled live audio does not reserve those large buffers. Smaller static metadata and optional diagnostic allocations remain.

## Scope and limitations

Hardware testing to date has primarily used an A1200 with PiStorm32-Lite and a 2 GiB CM4. Native MOD playback, selected demos, AHI streaming, mixer controls and software-controlled LED filtering have been tested by the fork maintainer. This is not a cycle-exact replacement for Paula, and other hardware configurations and software still need compatibility testing.

Direct AUDxDAT playback and audio modulation are not implemented faithfully. Copper-originated register writes and blitter/other bus-master modifications to Chip RAM are not fully observed by CPU-write interception. Sample history cannot reconstruct unobserved writes or the past contents of a newly fetched page. Queue and cache recovery may temporarily silence audio or lose timing accuracy. The analog model covers the switchable A1200 Rev.2 LED filter, not every fixed analog/coupling component. The physical and reconstructed outputs are not phase-aligned. The runtime control and diagnostics use a fork-specific debug address, not a standard Amiga hardware interface.

## Host checks

From the source root, with CMake, a host C/C++ compiler and Python 3:

```sh
python3 scripts/paula/test_build_config.py
sh scripts/paula/test_boot_config.sh
sh scripts/paula/test_startup_overlay.sh
python3 scripts/paula/test_mixer_tools.py
sh scripts/paula/test_performance.sh HEAD
```

For standalone interpolation and spectral checks:

```sh
for test in test_interpolation test_sinc_spectrum; do
  c++ -std=c++17 -O2 -DPAULA_DMA_BLOCK_QUEUE -Iinclude -Isrc/raspi/paula \
    scripts/paula/$test.cpp src/raspi/paula/paula.cpp -o /tmp/$test
  /tmp/$test
done
```

For the last command, pass the Git ref of the unmodified baseline (before applying the patch, if already committed). The host checks do not replace the target build and hardware tests. The earlier stage patches are development history, not separate options that users must enable.
