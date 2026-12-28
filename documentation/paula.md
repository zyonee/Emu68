# Paula HDMI in the zyonee Emu68 fork

## Provenance and attribution

**The Paula HDMI integration and its subsequent development in this fork were AI-generated using OpenAI ChatGPT.** Björn Hutmacher (GitHub: `zyonee`) directed the development, defined requirements, selected features, built and tested the generated patches on physical Amiga/PiStorm hardware, and reported results. He is not claiming to have authored the integration code. The AI-generated changes have been iteratively tested; this is not a claim of independent human source-code review.

This work builds on the original **PaulaStorm** project (whose README also identifies it as AI-coded), specifically the supplied `paulastorm-main.zip` snapshot with Git archive ID `8cdf0141ca3c0b797aceb3d190134f8fd5fce6a8`. That project targets PiStorm Classic on a Pi 3A+; this fork adapts the approach to PiStorm32 and BCM2711/BCM2712 HDMI audio. Its Paula renderer derives from [amiga-paula-8364-emulator](https://github.com/akustikrausch/amiga-paula-8364-emulator) by Akustikrausch (Andreas Wendorf). The original MIT copyright notice and license are retained in [`src/raspi/paula/LICENSE`](../src/raspi/paula/LICENSE). Existing Emu68 licensing and attribution are unchanged. The Emu68 source baseline for this integration is `b10239e71f4009dacf387bf6a7a495b2edcae45b`.

This is an **independent fork feature**, not an official Emu68 or PiStorm feature or an upstream-supported change. The upstream contributor rules explicitly reject chipset emulation on the PiStorm target and additional magic-address control interfaces. The fork intentionally diverges in these areas; no change to upstream policy or approval is implied. The supported AmigaOS tools check firmware capabilities; historical raw-probe utilities and hardware tests are for the matching development build only.

## Building and enabling

Use the existing raspi64 / pistorm (BCM2711) or bcm2712 / pistorm
(BCM2712) build procedure and add `-DPAULA_HDMI=ON`. The default build without this option does not include live Paula support. Sample history, early prefetch and the ordered DMA block queue are now mandatory parts of the live build. They were formerly experimental CMake options.

Install the kernel and matching `overlays/paula.dtbo` to the Pi boot partition. Preserve your existing `config.txt` and other overlays. Add:

```ini
dtoverlay=paula,enabled=on
```

Or configure the worker and output explicitly:

```ini
dtoverlay=paula,enabled=on,core=1,reconstruction=blep,latency=50,hdmi_port=auto,volume=100,stereo=100,filter=auto,analog=a1200,timing=subframe
```

See the [overlay reference](overlays.md#pauladtbo) for the complete parameter table. With no overlay, or `enabled=off`, live capture, allocation and the worker are not activated. The optional boot tone is a separate developer feature: a tone-only build (`PAULA_HDMI_TEST=ON`, `PAULA_HDMI=OFF`) can still use HDMI independently of the overlay. In live builds the tone is gated by successful live capture startup.

The fixed fallback startup settings are core 1, 50 ms replay latency, nearest reconstruction, 100% volume and stereo, automatic HDMI port, automatic LED filter, the fixed A1200 analog response and sub-frame replay. The auto port preference defaults to port 0. CPU0 runs M68k and owns physical bus access; CPU2 is reserved for PiStorm housekeeping. CPU1 is available only without asynchronous serial logging; CPU3 on BCM2711 only without PPC emulation. BCM2712 supports CPU1 and
HDMI0 only. From CM5-P7, normal live builds (diagnostics OFF) support
PPC on CPU3 alongside Paula on CPU1, with guarded startup and reset recovery.
Diagnostic CM5 builds still require PPC off. Conflicts disable Paula, never
move it to another core. See CM5-E4 and CM5-P7 below for tested physical
modes, coexistence evidence and release checks.

### Migration from development stages

The following CMake settings are retired: `PAULA_SAMPLE_HISTORY`, `PAULA_EARLY_PREFETCH`, `PAULA_DMA_BLOCK_QUEUE`, `PAULA_DMA_SYNC`, `PAULA_AUDIO_CORE`, `PAULA_REPLAY_LATENCY_MS`, and `PAULA_DEFAULT_LINEAR`, `PAULA_DEFAULT_CUBIC`, `PAULA_DEFAULT_SINC`, `PAULA_DEFAULT_BLEP`. The former CM5 opt-in, `CM5_PAULA_PPC_EXPERIMENTAL`, is also retired:
both ON and OFF cached values are ignored. Normal BCM2712 live builds select
the proven coexistence path automatically; diagnostic builds do not.
Old cached values are ignored and produce a migration warning. Use `core`, `latency` and `reconstruction` in the overlay instead. `reconstruction=default` now always means nearest. The unsuccessful Stage 4F forced DMA cursor synchronization implementation has been removed. Its diagnostic register slots remain reserved for compatibility.

An existing build directory can be migrated without changing the existing toolchain or target settings:

```sh
cmake .. -U 'PAULA_DEFAULT_*' -U PAULA_SAMPLE_HISTORY -U PAULA_EARLY_PREFETCH \
  -U PAULA_DMA_BLOCK_QUEUE -U PAULA_DMA_SYNC -U PAULA_AUDIO_CORE \
  -U PAULA_REPLAY_LATENCY_MS -U CM5_PAULA_PPC_EXPERIMENTAL \
  -DPAULA_HDMI=ON -DPAULA_CAPTURE=OFF \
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

Build the supported native AmigaOS 3.x tools from the source root using
an AmigaOS M68k GCC toolchain (default `m68k-amigaos-gcc`, override with
`M68K_CC` if needed):

```sh
sh scripts/paula/amiga/build_tools.sh
```

The default output directory is `build/paula-tools` (ignored by Git). An
optional argument selects another existing or new directory. Copy
`PaulaMixer` and `PaulaMixer.info` together to an Amiga directory; copy the
CLI commands and `PaulaCapture` to `C:` or another Shell path. Set executable
protection as needed (`Protect C:PaulaBlep +e`, etc.).

The CLI names and numeric syntax remain unchanged: `PaulaNearest`,
`PaulaLinear`, `PaulaCubic`, `PaulaSinc`, `PaulaBlep`, `PaulaVolume 0..100`,
`PaulaStereo 0..100`. These commands change the active settings only; they
do not edit the overlay. LED filter and fixed analog response overrides are
boot configuration. `PaulaPerf` takes a read-only 128-word hexadecimal
snapshot; enable `PAULA_PROFILE` for processing-time measurements. Decode
with `scripts/paula/read_performance.py`. The new native tools first check
`devicetree.resource` and the kernel's capability property (8C.1 or later),
then check the probe ABI. Setting commands require a running renderer and
return 0 for an accepted request, 20 for a failure; success is silent.
`PaulaPerf` can read an advertised probe even when the worker is disabled.
Its output format is unchanged.

The old Python HUNK generators remain in the tree for historical builds
and instruction-model regression tests. They do **not** perform safe
capability discovery; do not distribute their output as current tools.
Replace any already-installed legacy binaries, including old PaulaDiag and
PaulaCapture (use the current PaulaCapture for new recordings). Hardware
smoke tests are still development tools, not general-purpose applications.

## Implementation overview

- CPU0 observes completed CPU writes to audio registers and relevant CIA-A register writes. Physical Paula remains the source of actual hardware audio interrupts and its analog output remains active.
- An 8192-entry bounded timestamped event queue feeds the selected secondary audio core. CPU0 alone services physical Chip RAM sample reads. The worker never accesses the physical bus directly.
- The 2 MiB page cache (256-byte pages) uses generation tracking, bounded lookahead and write-through. The delayed sample view and 32768-entry write-history FIFO preserve observed CPU writes at the corresponding replay time. Early prefetch warms pages before the renderer needs them. On history overflow the worker falls back to the live cache; this is a recovery path, not a guarantee of correct historical data.
- For recognized alternating AHI-style DMA programming, complete ordered descriptors are consumed at natural block reloads; unexpected sequences fall back to ordinary latched reload behaviour. No forced cursor re-anchoring is used.
- All five waveform reconstruction modes share DMA timing. Cubic and sinc use sample history and introduce reconstruction delays; BLEP applies fractional-time DAC step corrections with a fixed 16-output-frame delay. The A1200 LED filter is modeled separately, follows observed CIA-A PA1 changes on the replay timeline, and supports forced on/off. The fixed Rev.2 analog response is applied around the switched section, independently of LED state. Master gain and stereo width are independent output controls.
- HDMI receives 48 kHz stereo PCM through the BCM2711 MAI audio path. Firmware must already have configured the HDMI port with compatible clocks. The code does not configure video modes or the HDMI clock tree.
- 7.25 MiB of sample/history buffers are allocated from the kernel heap when capture is activated; disabled live audio does not reserve those large buffers. Smaller static metadata and optional diagnostic allocations remain.

## Scope and limitations

Hardware testing to date has primarily used an A1200 with PiStorm32-Lite and a 2 GiB CM4. Native MOD playback, selected demos, AHI streaming, mixer controls and software-controlled LED filtering have been tested by the fork maintainer. This is not a cycle-exact replacement for Paula, and other hardware configurations and software still need compatibility testing.

CPU-originated AUDxDAT writes now support basic non-DMA playback: upper byte first, lower byte next, one-word holding latch, virtual word-completion requests and final DAC hold. This is a frame-timed approximation of the documented manual playback sequence, not cycle-exact Paula: interrupt-pending arbitration, simultaneous CPU writes during DMA, accurate period-counter reload is not modeled. CPU-write timestamps can optionally split output frames (see Stage 8B below). Physical Paula remains the sole source of guest interrupts. Recovery from lost events deliberately does not replay stale AUDxDAT data. ADKCON volume-only attachment is supported for CPU-fed and DMA words. The next channel receives the low seven bits (using existing 0–64 saturation) when the word begins playback. Attached voices are excluded from the mix; their DMA and IRQ schedules are unchanged. Period-only attachment forwards the full word to the next channel at its modeled high-to-low transition. Combined attachment alternates volume and period words, consuming one word per source period after DMA startup. The next channel uses the new period when rendered later in the same frame; internal modulation transitions within one segment are not individually scheduled across channels. The existing zero-period-to-one convention is retained. AHI ordered-block recognition is disabled while any attachment is active. These paths remain frame-timed, not cycle-exact: period-counter reload, DMA request arbitration and startup pipeline are approximations, and a CPU-fed combined stream without a pending word ends instead of reusing a stale latch. Both ordinary AUDxVOL writes and volume attachment apply the averaged gain on the modeled replay timeline (bits 0–5 select 0–63; bit 6 forces 64). The former per-channel anti-click glide has been removed. This is not a cycle-exact model of the hardware PWM volume counter; final gain is evaluated at output sample time. Reconstruction operates on the sample waveform before gain is applied, so gain transitions are not individually band-limited by BLEP and are not delayed by the sample reconstruction latency. User-controlled master volume and stereo ramps remain independent. Intentional guest volume steps can now produce audible transients. Lost-event recovery cannot recreate missing modulation words. Copper-originated register writes and blitter/other bus-master modifications to Chip RAM are not fully observed by CPU-write interception. Sample history cannot reconstruct unobserved writes or the past contents of a newly fetched page. Queue and cache recovery may temporarily silence audio or lose timing accuracy. The analog model covers the normalized fixed and switchable A1200 Rev.2 responses, not absolute voltage, ultrasonic behavior, exact phase, other revisions, external analog inputs, or component nonlinearity. The physical and reconstructed outputs are not phase-aligned. The runtime control and diagnostics use a fork-specific debug address, not a standard Amiga hardware interface.

## Direct audio hardware smoke test

`sh scripts/paula/test_manual_audio.sh` tests the manual renderer on the host.
For a physical Amiga, `scripts/paula/amiga/manual_audio_test.c` is a small
NDK-based CLI test (build with an AmigaOS C compiler, e.g.
`m68k-amigaos-gcc -O2 manual_audio_test.c -o PaulaManualTest`). Stop all
other audio software first, because it requests channels 0 and 1 at maximum
allocation precedence. Use a low listening volume. It writes one CPU-fed
word every two DOS ticks with DMA disabled, first left then right, and resets and
frees its channels when done. Expect two low buzzing pulse trains separated
by silence. The test source is provided for hardware validation; it is not
part of the Emu68 target build. No AmigaOS compiler was used to validate it.

Manual playback is based on the Amiga Hardware Reference Manual, chapter 5,
[Using direct (non-DMA) audio output and the audio state machine](https://www.amigarealm.com/computing/knowledge/hardref/ch5.htm).
The renderer deliberately approximates this state machine at its existing
48 kHz replay granularity; it does not replace physical interrupt delivery.

## Volume attachment hardware smoke test

`sh scripts/paula/test_volume_attach.sh` checks all three source/target pairs,
manual and DMA word boundaries, gain saturation, attach clearing, channel 3
muting without wraparound, and the unchanged read/IRQ/reload stream.
Build `scripts/paula/amiga/volume_attach_test.c` with the AmigaOS NDK:

```sh
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra scripts/paula/amiga/volume_attach_test.c -o PaulaVolumeAttachTest
```

Stop other audio programs before running. Set stereo separation to 100%,
nearest reconstruction, and a low listening volume. Expect a right-channel
carrier with quiet/loud steps and silence during the CPU-fed attachment test,
then a repeating DMA volume envelope, then a steady right tone after clearing
attachment. Channel 0 should not be audible. Hardware test source is uncompiled
in the integration environment. The test follows the Hardware Reference Manual,
chapter 5, Modulating Sound and the Audio State Machine; timing is approximate.

## Period and combined attachment hardware smoke test

`sh scripts/paula/test_period_attach.sh` covers all three source/target pairs,
all five modes, manual latch timing, combined DMA word cadence, dynamic flags,
odd-length reloads, channel 3, and actual carrier DMA rate changes.
Build `scripts/paula/amiga/period_attach_test.c` with the AmigaOS NDK:

```sh
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra scripts/paula/amiga/period_attach_test.c -o PaulaPeriodAttachTest
```

Stop other audio programs before running. Use nearest reconstruction, stereo
100%, and a low listening volume. All tones should be on the right. Expect
manual pitch steps, repeating DMA pitch steps, repeating combined volume/pitch
steps, then a steady middle pitch. CPU-fed combined is tested on the host,
not by this smoke test. The hardware reference is the Amiga Hardware Reference
Manual chapter 5 (Modulating Sound and the Audio State Machine): combined
attachment alternates volume/period with requests at both transitions.
The implementation models that cadence, not exact Agnus bus request timing.

## Host checks

From the source root, with CMake, a host C/C++ compiler and Python 3:

```sh
python3 scripts/paula/test_build_config.py
sh scripts/paula/test_boot_config.sh
sh scripts/paula/test_startup_overlay.sh
sh scripts/paula/test_analog_filter.sh
python3 scripts/paula/test_mixer_tools.py
sh scripts/paula/test_manual_audio.sh
sh scripts/paula/test_volume_attach.sh
sh scripts/paula/test_period_attach.sh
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

## Hardware volume behaviour (Stage 7D)

The [AUDxVOL register description](https://amigadev.elowar.com/read/ADCD_2.1/Hardware_Manual_guide/node0017.html)
uses bits 0–5 for volume 0–63 and bit 6 to force maximum volume. The
renderer now applies this averaged gain directly on each output frame,
for both CPU writes and attachment. The physical counter/PWM switching
waveform and exact latch-update time are not reproduced. The previous
artificial channel glide is removed; the user-facing mixer ramps remain.

Run `sh scripts/paula/test_hardware_volume.sh` for host verification of all
128 latch values, all channels and reconstruction modes, both sample
polarities, instant steps and mute, modulation override, paired 64:1 gain,
and unchanged DMA read/IRQ/reload streams. When comparing against Stage 7C,
use `sh scripts/paula/test_performance.sh HEAD --timing-only` (before the
7D commit): the PCM is expected to differ because the gain envelope changed.

For an audible hardware smoke test, build:

```sh
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra scripts/paula/amiga/hardware_volume_test.c -o PaulaHardwareVolumeTest
```

Stop other audio programs, use low listening volume, nearest reconstruction
and full stereo separation. The test allocates channels 0/1 and plays a
right-channel DMA carrier with a sequence of CPU volume writes. Volume 64
and 127 should match; 0x80 should be silent and 0x90 should match 16. The
final rapid gating uses DOS ticks, so the audible test does not establish
sub-frame timing or the physical PWM waveform. The program was not compiled
with an AmigaOS compiler during patch generation.

## Copper observation (Stage 7E)

The PiStorm32 bus interface in `src/pistorm/ps_protocol.c` exposes
CPU-requested transactions, not the chipset's internal register-address
bus. CPU writes captured in `vectors.c` are not a complete stream of
physical custom-register changes. The Amiga Copper executes its own
WAIT/MOVE/SKIP list on the chipset. AUDxLC/LEN/PER/VOL/DAT are write-only
(Amiga Hardware Reference Manual, chapters 2 and 5 and register summary).
Polling these addresses cannot reconstruct Copper audio changes, and
predicting them from a static Copper list would be unreliable for dynamic
lists, jumps, beam waits, bus contention and CPU/blitter memory edits.
This stage deliberately does **not** emulate Copper writes.

For a normal diagnostic build (`PAULA_HDMI=ON`, `PAULA_DIAGNOSTICS=ON`,
`PAULA_PCM_CAPTURE=OFF`, `PAULA_SAMPLE_AUDIT=OFF`), existing aligned guest
word reads of DMACONR ($DFF002) and ADKCONR ($DFF010) can now log a discrepancy
from the CPU-written state. Only explicitly written bits are compared:
DMACON audio enables/master (mask $020F) and ADKCON audio attach (mask $00FF).
The independent CPU0 diagnostic shadow is reset on hardware reset and
ambiguous byte/odd writes invalidate knowledge of the affected latch.
The normal audio event queue, sample cache and replay are unchanged.
There are no new physical reads, no polling loop, no new control ABI, and
no readback observer in normal diagnostic-disabled builds. Readback is
not a timestamp of the original change and cannot identify its origin;
missed/aliased writes or other unobserved state changes can also cause a
mismatch. A matching read does not prove that no Copper writes occurred.

Normal trace stream 0 uses kinds $C0000001 (DMA) and $C0000002 (ADK).
Field a = physical value masked by known bits; b = known mask in its upper
16 bits and expected CPU-written value in its lower 16 bits. They are
observation records only, never queued for audio replay. Specialized
sample-audit/PCM-capture trace modes continue to filter these records out.

Run `sh scripts/paula/test_copper_observation.sh` for host checks. The
following AmigaOS source tests the observation boundary with a real user
Copper list in a separate native screen. Build from the repository root:

```sh
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra scripts/paula/amiga/copper_audio_test.c -o PaulaCopperTest
```

Stop other audio programs, use low volume, nearest reconstruction and full
stereo separation. Run `PaulaCopperTest` for the audible check; optionally
run `PaulaCopperTest PROBE` **only** on this fork with normal diagnostics
compiled in and enabled. Do not run PROBE on an unrelated firmware or a
real 68k without the fork's debug address. The test briefly opens a native
screen and uses graphics.library to install/retire its user Copper list.
It allocates audio channels 0/1. Phase 1 plays a steady right tone via
CPU-programmed DMA. Phase 2 executes Copper MOVEs to set AUD1VOL=0 and
ADKCON.ATVOL0=1 (source 0 has no DMA and is muted). The physical analog
carrier should mute, while the current HDMI mirror is expected to keep
playing. Physical ADKCONR bit 0 changing from 0 to 1 is the execution
witness; if it does not change, the test is inconclusive. The optional
PROBE run should show an ADK readback discrepancy after the Copper list
is active, without injecting a replay event. The test closes its screen
and stops the allocated audio channels before exiting. It has not been
compiled with an AmigaOS compiler here. No hardware observation is claimed
until these results have been obtained. A future complete solution needs
an actual internal bus observation mechanism or a separately validated
Copper timing model. Do not read write-only custom registers to poll them.

## Non-CPU sample-memory observation (Stage 7F)

The live cache observes completed CPU writes and obtains new page baselines
from physical Chip RAM. Blitter and other chipset bus-master writes can
change already-cached memory without passing through the CPU write hook.
Consequently a ready page can remain stale. This is separate from the
Copper write-only register limitation. A later CPU read is not a timestamp
of the original memory change, so it cannot safely reconstruct the delayed
sample history. In particular, invalidating a ready page after a blit would
replace the historical baseline and could reintroduce the streaming audio
problems addressed in Stage 4I. General-purpose periodic page polling or
speculative blitter destination inference is not enabled by this stage.

With normal diagnostics armed, completed guest physical Chip RAM reads
(1, 2, 4, 8 or 16 bytes) are now compared byte-for-byte against ready pages
of the **live** sample cache, not the intentionally delayed replay view.
Uncached/queued/loading pages and out-of-range accesses are excluded.
Normal trace stream 0 kind `$C0000003` records `a=byte address`,
`b=(cached byte << 8) | physical byte`. Each record describes an observation,
not a proven blitter write or its original timing. The observer never
changes page contents, history, validity, requests or guest read values.
It performs no additional physical reads, and is omitted entirely from
normal release, sample-audit and PCM-capture builds. The diagnostic trace
is bounded; a missing discrepancy is not proof of cache coherence.

Run `sh scripts/paula/test_chip_observation.sh` for host validation.
The following AmigaOS test allocates a page-aligned looping waveform in
Chip RAM and owns the graphics blitter while clearing only that waveform
with a D-only zero-minterm blit. It calls WaitBlit before and after the
operation, checks that blitter DMA is already enabled, and verifies the
physical waveform before/after. The test deliberately preserves the
known cache limitation: phase 2 should silence physical analog output
while the stale HDMI tone can continue. Phase 3 restores the waveform
with CPU stores. The test stops its allocated audio channels before
freeing the buffer. The program was not compiled with an AmigaOS compiler
when generating this patch.

```sh
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra scripts/paula/amiga/blitter_audio_test.c -o PaulaBlitterTest
```

Stop other audio programs and use low volume, nearest reconstruction and
full stereo separation. Run `PaulaBlitterTest` for the audible check.
`PaulaBlitterTest PROBE` is for this fork only, with ordinary diagnostics
compiled in (not PCM capture or sample audit) and no trace already active.
Do not use the PROBE option on unrelated firmware or a physical CPU.
Expected physical verification: zero incorrect bytes in all phases.
Expected cache discrepancies: 0 before, 30 after the blitter clear (two
original sample bytes were already zero), 0 after CPU restoration, assuming
the entire waveform page remains ready and trace records are not lost.
An absent or different discrepancy count is inconclusive, not proof of
blitter coherence. Return code 20 signals failure or an inconclusive test.
This stage does not implement blitter cache coherence or bus-master write
capture; those require a separate, validated timing/observation design.


## Fixed analog output response (Stage 8A)

The default `analog=a1200` models the linear, normalized frequency response of
A1200 Rev.2 sheet 5 ([schematic, PDF page 6](https://www.amigawiki.de/dnl/schematics/A1200_R2.pdf)).
The selected waveform reconstruction and averaged Paula channel gain feed
an approximation of the first op-amp feedback pole, the existing independent
switchable LED filter, then an AC-coupled output network:

| Circuit | Rev.2 values | Calculated pole |
| --- | --- | --- |
| First op-amp feedback | R321/R331 680 ohm; C321/C331 6.8 nF | 34.419 kHz low-pass |
| Output coupling and divider | C324/C334 22 uF; R324/R334 1 k; R325/R335 360 ohm | 5.319 Hz high-pass |
| Output EMI shunt | E321/E331 0 ohm + 6.8 nF, with same divider | 88.421 kHz low-pass |

The output poles are calculated together from the two-capacitor network,
assuming a high-impedance external line input. With `Rs=1 k`, `Rl=360`,
`C=22 uF`, `Cf=6.8 nF`, the normalized transfer is
`s*C*(Rs+Rl)/(1+s*(C*(Rs+Rl)+Rl*Cf)+s*s*Rs*Rl*C*Cf)`.
Pole splitting and unity midband normalization omit a constant ~0.0002 dB
factor. We retain the existing PCM polarity and volume scale; the physical
op-amp inversion, divider attenuation and absolute voltage are not modeled.
The low-frequency pole is prewarped bilinear at 48 kHz. For both poles above
Nyquist, stable first-order digital filters are magnitude-matched at 18 kHz
rather than using bilinear low-passes with artificial zeros at Nyquist.
The host spectral test compares actual float output with the analog magnitude
at discrete frequencies: sampled error through 20 kHz is below 0.21 dB.
This does not claim exact phase or ultrasonic response. External loading,
noise, op-amp distortion, Paula PWM, analog inputs and other board revisions
are outside this model. Filtering after reconstruction cannot undo existing
aliasing. The existing per-channel reconstruction modes remain selectable.

`analog=raw` bypasses **only** the new fixed sections, retaining the selected
LED filter policy and the exact pre-8A live processing path. `filter=off`
with `analog=a1200` still includes the fixed response and DC blocking.
Use `analog=raw,filter=off` for unfiltered digital comparison. Missing or
malformed analog properties select `a1200`. Install the matching overlay.
These are boot-only settings, not new runtime mixer registers. Reset/recovery
clears the fixed filter histories but preserves the selected mode. The
worker continues filtering missing-data frames as in the existing LED path;
cache-miss concealment and master-volume ramps remain downstream. No changes
to the core DAC latch, DMA schedule, sample cache, replay or IRQ generation.
Stereo crossfeed remains inside the renderer; its static linear mix commutes
with identical left/right filters, but ramp timing is not a physical circuit.

Host tests: `sh scripts/paula/test_analog_filter.sh`,
`sh scripts/paula/test_startup_overlay.sh`, and `sh scripts/paula/test_boot_config.sh`.
The live integration test checks raw equivalence, the new default cascade,
manual held-DC rejection and unchanged DMA addresses/IRQs in all five modes.

Hardware smoke test (not a calibrated analog frequency response measurement):

```sh
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra scripts/paula/amiga/analog_output_test.c -o PaulaAnalogTest
```

Boot with `analog=a1200,filter=off` and use `PaulaNearest`, `PaulaStereo 100`,
`PaulaVolume 25`. Stop other audio and run `PaulaAnalogTest`. The right-only
low-amplitude DAC steps should settle to silence; then a steady ~500 Hz tone
on the right, ~500 Hz on the left, and ~8 kHz on the right, followed by silence.
Listening alone cannot prove DC rejection: receivers and speakers may be
AC-coupled and the transient may be inaudible. A PCM capture or measurement is
needed to verify that behavior on hardware. Compare ordinary playback against
`analog=raw,filter=off` with identical reconstruction and mixer settings; the
fixed response is mild and a large audible difference is not expected.


## CPU register event sub-frame timing (Stage 8B)

`timing=frame` retains the established 48 kHz frame-quantized replay,
with its original channel ordering. Boot-only `timing=subframe` splits
frames at observed register event timestamps. Following the maintainer’s
successful hardware listening tests, subframe is the default from Stage 8C
(including absent or malformed properties). Install the matching `paula.dtbo`;
an older overlay with an explicit `frame` property still selects frame.
The full CM4 processing budget has not been measured.

For an interval `[start,end)`, the worker waits until `end+latency` (one extra
output frame versus the legacy path). It applies overdue and start-boundary
writes in FIFO order, advances delayed sample history to `start`, then
advances source phase to each interior event time before applying the writes
at that boundary. Same-timestamp writes retain FIFO order; source transitions
at a boundary precede its writes. An event at `end` belongs to the next frame.
Late-published writes apply at the current cursor if still observed, never
rewind the replay clock. No-event/interior-free intervals use the original
whole-frame renderer. The rational counter clock and the 128-event bound are
unchanged. Fractional duration is calculated from the actual counter-tick
interval, not a rounded microsecond conversion.

The split path does not generate extra PCM samples: source phase advances
for each segment, then reconstruction, stereo/mute ramps, analog and LED
filters, master gain and cache-miss concealment run once per output frame.
BLEP DAC steps use their fractional age relative to the final sample; the
correction and delay rings advance only at frame completion. A failed drain
or exhausted event budget discards the frame and requests existing snapshot
recovery before further output, rather than continue from a partial frame.
There are no additional physical bus transactions and no new allocation.

This is not a cycle-exact scheduler. Register timestamps are still the
existing CPU-observed completed-write timestamps; the producer, physical
bus arbitration, DMA startup and period-counter model are unchanged. Within
each segment, channels advance in ascending channel order, with the modeled
period constant for that channel's segment. Consequently internal ADKCON
modulation is not globally scheduled at individual source transitions. Gain
is still applied at the output sample boundary (not integrated over the
frame or corrected as a BLEP gain step); LED/analog filtering remains at
48 kHz. Sample history advances at segment starts, **not** at every Chip RAM
write or source read; writes between boundaries can still be quantized, and
newly fetched baselines cannot reconstruct earlier physical memory. The
ordered DMA recognizer remains intact, but exact AHI playback compatibility
with the new timing must be checked on hardware. Copper/blitter observation
limitations remain unchanged.

Host tests: `sh scripts/paula/test_subframe_timing.sh`,
`sh scripts/paula/test_boot_config.sh`, `sh scripts/paula/test_startup_overlay.sh`,
`sh scripts/paula/test_performance.sh HEAD` (before committing this stage).
The baseline comparison exercises the legacy core, not event-split PCM.

Hardware smoke test (not proof of timestamp accuracy):

```
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra scripts/paula/amiga/subframe_timing_test.c -o PaulaSubframeTest
```

Boot with `timing=subframe`, use `PaulaStereo 100`, `PaulaVolume 25`, and
`PaulaBlep`, then run `PaulaSubframeTest` with other audio stopped. Two right
channel pulse trains at approximately 2 kHz have periods 124 and 248, hence
nominal PAL high-byte durations of about 35 and 70 microseconds. The program
uses `timer.device/ReadEClock` for approximate spacing and reports the
observed timing range; it is not synchronized to the HDMI clock and can be
interrupted by AmigaOS. Compare with `timing=frame` at the same mixer settings.
Also test native tracker/demo playback, 8/14-bit AHI (especially startup),
manual playback, modulation, and all reconstruction modes. A profile-enabled
build can be used to compare `PaulaPerf` frame processing times. If there is a
regression, select `timing=frame` and retain the working configuration.

## PaulaMixer graphical control (Stage 8C)

The native AmigaOS 3.x application uses Intuition and GadTools v39, with
no MUI, ReAction, AHI or audio.device dependency. Build from the repository
root with the Amiga GCC toolchain (not the ARM toolchain):

```sh
sh scripts/paula/amiga/build_mixer.sh
```

Or compile explicitly:

```sh
m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -fomit-frame-pointer -Wall -Wextra -Iinclude scripts/paula/amiga/paula_mixer.c -o PaulaMixer
```

Copy `PaulaMixer` and `PaulaMixer.info` to the same Amiga directory,
`Protect PaulaMixer +e` if needed, and launch from Shell or double-click
its Workbench tool icon. The build script copies a palette-bearing 32-colour ColorIcon (GlowIcon-style),
with normal/selected images, a classic four-colour fallback and a 32 KiB
stack, beside the executable. The
manual compiler command above requires copying the icon separately from
`scripts/paula/amiga/PaulaMixer.info`. The icon can be regenerated with
`python3 scripts/paula/amiga/build_mixer_icon.py`.

Stage 8C.1 removes the startup confirmation. Before accessing any private
probe address, the GUI uses Exec `OpenResource("devicetree.resource")`
and the resource's public vectors to look up `/emu68` and its kernel-added
`zyonee,paula-mixer` property. All six big-endian cells (probe magic, address,
version, size, mixer magic and version) must match. This property is published
by a firmware compiled with PAULA_HDMI, not by the overlay. It describes
ABI availability even when the audio worker is disabled. A stock Amiga,
ordinary Emu68, missing resource (e.g. unavailable Zorro ROM board), or
pre-8C.1 fork is rejected without private address access. Only then are the
probe magic/version checks performed. This is safe discovery on normal
systems, not authentication against deliberately forged resources or
modified device trees. No exception handler or arbitrary memory scanning.
The historical CLI binaries still use their original direct probe access;
Stage 8F supplies safe native replacements with the same command names.

The GUI opens a small window on the default public screen (420 x 158 client
pixels plus borders, Topaz 8). Ordinary diagnostic tracing is not required.

The two sliders send updates on release. The reconstruction cycle selects
nearest, linear, cubic, sinc or BLEP. The four mute checkboxes label physical
Paula channels (0/3 left, 1/2 right) and mute only their HDMI contribution;
DMA, interrupts and modulation continue. Boot defaults restores the exact
mixer word from the overlay, not hardcoded volume/stereo values. Refresh
reads the current request, including changes by the existing CLI commands.
Closing the window leaves the last settings active. Neither the window nor
its controls write `config.txt` or persist settings across a Pi restart.

Each edit changes one field of a fresh validated mixer request, using the
existing v5 register layout. Task switching is briefly forbidden during the
read/modify/write to avoid lost updates from other normal AmigaOS tasks;
the ARM worker is not paused. The status shows disabled/failure conditions,
external requests, and requested versus worker-adopted settings (adoption
is not completion of the gain ramps). No blocking acknowledgement wait.
The LED indicator reports the effective replay state, not the physical LED
or a new runtime filter override. Filter policy, fixed analog mode, replay
timing, worker core, latency and HDMI port remain boot-only. No new firmware
control registers are introduced. The old CLI tools remain ABI-compatible but lack capability discovery.
Use the Stage 8F native replacements for supported firmware.

Host control tests: `sh scripts/paula/test_mixer_control.sh`. They exercise
field edits, invalid requests, renderer flag combinations, real firmware
probe read/write behavior, boot defaults and worker acknowledgement. The maintainer compiled and tested the Stage 8C GUI on the target. Stage
8F shares its probe checks and update logic with the new CLI tools; retest
the rebuilt GUI.

Stage 8C also changes the default replay timing to `subframe` following the
maintainer's successful 8B listening tests. Explicit `timing=frame` remains
available. Install the matching overlay and power-cycle after kernel/overlay
changes. If an old overlay explicitly supplies `frame`, it remains selected.

Stage 8C.1 host tests: `sh scripts/paula/test_mixer_discovery.sh` checks
capability validation and the reproducible icon's binary layout. The
maintainer subsequently verified the 8C.1 GUI on physical hardware,
including clean rejection of the preceding 8C firmware.

## Stage 8D: buffered diagnostic and PCM capture

`PaulaCapture` is a new Shell-only AmigaOS 3.x utility replacing the slow
hexadecimal exporters for new recordings. It reuses the Stage 8C.1 kernel
capability check before accessing the private probe, then checks the probe
version, diagnostic signature and running renderer. No kernel changes, new
probe slots or overlay changes are introduced by 8D. Normal playback has no
new code or overhead. Older CLI diagnostics are unchanged by 8D; use the
8F native tools and current PaulaCapture for distribution.

For normal event traces, configure your existing Emu68 build directory with:

```sh
cmake .. -DPAULA_HDMI=ON -DPAULA_DIAGNOSTICS=ON \
    -DPAULA_SAMPLE_AUDIT=OFF -DPAULA_PCM_CAPTURE=OFF
cmake --build . -j$(nproc)
cmake --install .
```

For a PCM capture instead, set `-DPAULA_PCM_CAPTURE=ON` while leaving
`PAULA_SAMPLE_AUDIT=OFF`. For the specialized sample audit, enable
`PAULA_SAMPLE_AUDIT` and disable `PAULA_PCM_CAPTURE`. The trace filtering and
capacities of those modes remain as before. Physically power-cycle after
installing a changed kernel. The normal release configuration still has all
three diagnostic options OFF.

From the repository root, build the new M68k utility (same toolchain as the
mixer):

```sh
sh scripts/paula/amiga/build_capture.sh
```

Copy `PaulaCapture` to the Amiga. With music playing, run from Shell:

```text
Protect PaulaCapture +e
PaulaCapture RAM:native.pdc SECONDS=10
```

`FILE` is required; `SECONDS` defaults to 10 and accepts 1–60. Use a unique
filename (existing files detected by DOS Lock are rejected; there is no
atomic exclusive-create guarantee). Do not redirect stdout to the capture
file. Recording uses DOS Delay ticks (nominally 50/s), followed by export
from the stopped trace. PCM capture still records only the first 240,000
frames (5 s at 48 kHz), not the full recording interval when longer; the
trace streams each retain their first 8192 records and report losses. On
normal diagnostic builds no PCM is exported. Ctrl-C during recording stops
the trace; Ctrl-C or a short write during export leaves an incomplete file
and a failure return code. Discard incomplete files. A named semaphore
prevents concurrent new PaulaCapture instances; **do not** run other probe
trace/export utilities concurrently. The existing firmware has global
selectors and no capture-generation token; a legacy utility can still
interfere, even if the final count checks happen to match. The existing
bounded trace stop/publication mechanism is unchanged. Before/after probe
metrics are live scalar snapshots, not atomic multiword snapshots.

The exporter writes a big-endian `PDC1` binary file in 4096-byte buffers.
Format version 1 starts with twelve unsigned 32-bit words:

| Word | Meaning |
|---|---|
| 0–2 | Magic `0x50444331`, version 1, header size 12 words |
| 3–6 | Probe snapshot size 128 words, trace record size 5 words, PCM channels 2, valid PCM bits 24 |
| 7–9 | Stream 0 count, stream 1 count, PCM frame count |
| 10–11 | PCM sample rate, architectural counter frequency |

Payload: 128-word pre-capture snapshot, 128-word stopped snapshot, stream 0
records, stream 1 records, then interleaved stereo PCM (left/right signed
24-bit samples sign-extended into 32-bit words). Record order and words
match the original hexadecimal tools. Trailer: `0x454e4421` (`END!`) then
standard CRC32 of all preceding bytes excluding the trailer itself. The
checksum detects corruption/truncation, not whether the trace lost records
or had concurrent producers. At maximum size the file is 2,248,760 bytes
and requires 550 DOS Write calls instead of 562,176 individual hex-line
writes. MMIO selector/data accesses are unchanged, so elapsed speedup and
playback behaviour during export need measurement on real hardware.

Transfer the capture to your host and run:

```sh
python3 scripts/paula/read_capture.py native.pdc
python3 scripts/paula/read_capture.py old-4h.txt
python3 scripts/paula/read_capture.py native.pdc --legacy-text native-compat.txt
```

The standard-library Python decoder auto-detects PDC1 versus legacy hex,
validates lengths, counts, signatures, PCM sample range and binary CRC,
and writes JSON containing both snapshots, loss counters and trace records.
If PCM is present it also writes a 48 kHz stereo 24-bit WAV. `--output`
selects the WAV path and JSON stem; `--legacy-text` exports the old word
layout for older analysis scripts. The compatibility entry point
`python3 scripts/paula/paula_capture_to_wav.py` accepts the same arguments.
The decoder does not claim that a complete file contains a lossless trace.

Host tests: `sh scripts/paula/test_capture_format.sh` tests the real C
serializer against the Python decoder, maximum-size and empty captures,
legacy conversion, malformed files, CRC, and write failures. The maintainer subsequently reported the 8D capture utility working on
physical Amiga hardware; elapsed export speed was not reported. The mixer uses the same discovery code as 8C.1, moved into a
shared header without altering its resource vectors or logic.

## Hardware observation feasibility (Stage 8E)

This is a research-only checkpoint. It does not change the renderer, guest
interrupt handling, FPGA image, probe ABI, configuration or build options.
Stages 7E and 7F remain diagnostics, not fixes for unobserved writes.

### Evidence and scope

The target is the A1200 with PiStorm32-Lite and CM4. The following sources
were examined on 2026-12-06:

* [A1200 Rev.2 motherboard schematic](https://amigawiki.org/dnl/schematics/A1200_R2.pdf),
  PDF pages 3 (Alice/CPU), 4 (Budgie/DRAM), 6 (Paula/audio), 13 (memory
  expansion), and 14 (P1 expansion connector and TP1–TP3 test access).
* [PiStorm32-Lite hardware repository](https://github.com/PiStorm/pistorm32-lite-hardware),
  README and board component list. The board uses an Efinix Trion T8 FPGA,
  not the CPLD of the original PiStorm. The linked Rev.A PCB schematic
  could not be retrieved during this review; PCB routing and spare-header
  electrical availability have not been independently verified.
* [Public PiStorm32-Lite gateware](https://github.com/PiStorm/pistorm32-lite-gateware/blob/main/PS32-lite.v),
  `pistorm` module ports, bus multiplexing, arbitration, request registers
  and access state machine. This is the public main-branch source, not a
  proven source match to the bundled binary in this Emu68 checkout.
* This checkout's `src/pistorm/ps_protocol.c`, `src/aarch64/vectors.c`,
  `src/raspi/paula/paula_capture.h`, mirror and probe paths. The actual
  bundled `src/pistorm/efinix_firmware_ps32.h` is a binary image represented
  as C data; this review did not reverse engineer or synthesize it.
* [Gateware build instructions](https://github.com/PiStorm/pistorm32-lite-gateware#developing-fpga-firmware)
  describe the Efinity toolchain and startup FPGA configuration.

### What the hardware can observe

Alice has separate CPU-side A/D signals, chipset register addressing
(RGA[8:1]), and DRAM address/data/control signals (DRA, DRD, RAS, CAS,
DWE). Paula receives its register selection and sample data from the
chipset-side RGA/DRD nets. Budgie bridges the CPU and DRAM domains. The
P1 accelerator connector carries CPU address/data and transaction
controls, not the complete RGA/DRD/DRA interface. A clock, interrupt level,
bus wait or signal activity is not a qualified chipset register write or
DRAM write address/data record. TP2/TP3 provide some internal signals on
this schematic; the separate P9 memory-expansion interface carries DRAM
signals. Neither is the normal accelerator connector. Actual PCB revision,
assembly and access to those points would need checking before any probe
or hardware modification.

The published FPGA interface multiplexes CPU address and data and has a
CPU request/response state machine. Its status reports request activity,
termination, IPL, reset, halt and bus ownership. It has no RGA/DRD/DRA
capture interface. Its spare signals are not a chipset trace input by
virtue of their name; the reviewed code enables their output drivers.
Do not connect external signal sources to that header on this basis.
The local Emu68 protocol likewise exchanges address/data/control requests
and results over GPIO, not a stream of Alice-generated operations.
The exact built-in FPGA revision may differ from the public source (e.g.
request slot handling); that does not make the separate chipset address
and data buses available at P1.

`SYSWriteValToAddr` in `vectors.c` invokes `paula_capture_access` after
forwarding a guest write through `ps_write_*`. `SYSReadValFromAddr` uses
`ps_read_*` results for the diagnostic readback observers. An autonomous
Copper MOVE or blitter destination write need not cause either function
to execute. The readback observers can detect some consequences, but
cannot establish the original timestamp, value history or source.

| Event | Observation on existing supported path |
|---|---|
| Guest CPU custom-register write | Captured with existing limitations |
| Guest CPU Chip RAM write | Captured by sample write history |
| Copper MOVE to AUDx register | No qualified register-write event |
| Copper change to DMACON/ADKCON | Some consequences observable on later CPU reads |
| Blitter/disk DMA writes to Chip RAM | Some consequences observable on later CPU reads or new cache fills |
| Physical Paula audio DMA fetch | Not a direct chipset data/address event |

Conclusion: a gateware-only change on the existing accelerator is not a
supported route to complete Copper/blitter observation. Faster polling,
additional CPU-side bus snooping and faster GPIO transfers do not solve the
missing signal problem. This is an architectural conclusion from the
schematics and published interfaces, not an electrical measurement on
an assembled board. CPU-side signals may show incidental activity; no
reliable address/data/timing reconstruction from it has been established.

### Alternatives and decisions

1. Keep the CPU mirror as the default. Do not execute a second Copper,
   infer blitter destinations, poll write-only registers, or invalidate
   delayed history on ambiguous observations. In particular, a later
   cache read cannot replace the original time of a physical write.
2. A motherboard-side digital observer is a separate hardware project.
   Capturing Paula's actual qualified data/register transactions could
   avoid reconstructing every intermediate blitter memory write, if DMA
   deliveries, CPU/Copper writes, timing and their distinctions can all
   be decoded. A full memory observer would additionally need to decode
   DRAM row/column addressing, lane enables, refresh versus writes and
   bus timing. Neither design is validated here. A passive, high-impedance
   voltage-compatible logic-analyzer investigation with an experienced
   hardware developer should precede any custom capture board. Never
   connect 5 V Amiga signals directly to Raspberry Pi GPIO.
3. An analog-to-digital bridge is a different, potentially simpler route
   to complete audible output. The A1200 schematic shows LEFT and RIGHT
   on P1 pins 147 and 148, as well as the RCA outputs. The reviewed public
   design has no demonstrated ADC acquisition path for these signals;
   actual PiStorm PCB routing is unverified. An external stereo line-level
   ADC connected to the RCA outputs could be investigated without relying
   on that routing. It would capture the real Paula mix, modulation, filter,
   Copper/blitter effects and analog noise, not the register event history.
   It requires a supported input transport/driver, buffering, clock-domain
   handling and latency measurements before HDMI integration. A separate
   mode would bypass our reconstruction and modeled analog filters, and
   must not mix in the reconstructed Paula stream a second time. Per-channel
   mute and reconstruction choices would not be available on a mixed
   analog capture. This is not an implemented USB/I2S feature or a claim
   that existing spare pins or bare-metal drivers can support it.

No FPGA modification, pin repurposing, soldering, or new mandatory
hardware is proposed for the current fork. Reopen this research only if a
verified physical capture path is available or concrete compatibility
requirements justify a separately tested approximation. The Stage 7E/7F
smoke tests and Stage 8D PDC1 captures remain useful for documenting
limitations; they cannot establish absence of unseen bus transactions.

Stage 8E research and documentation were AI-generated using OpenAI ChatGPT
under the development direction of Björn Hutmacher (zyonee). No independent
human hardware review or physical measurement is claimed.


## Stage 8F: release candidate consolidation (BCM2711)

Stage 8F changes guest tools, tests and documentation only. No firmware,
overlay, FPGA image, renderer, probe ABI, reconstruction defaults, clock
configuration or audio timing changes are made. The GUI, capture utility
and eight native CLI tools share capability validation and probe access;
GUI and CLI mixer edits also share the same validated task-level update.
The tested 8C.1 capability is not authentication against forged resources.
There is no need to change the firmware to run these tools on 8C.1–8F.
The new programs still require native M68k compilation and hardware testing.

### Release build recipe

CMake caches developer flags across reconfigures. From your existing
raspi64/pistorm build directory, explicitly reset them for distribution:

```sh
cmake .. -DPAULA_HDMI=ON -DPAULA_CAPTURE=OFF -DPAULA_DIAGNOSTICS=OFF \
    -DPAULA_SAMPLE_AUDIT=OFF -DPAULA_PCM_CAPTURE=OFF -DPAULA_PROFILE=OFF \
    -DPAULA_HDMI_TEST=OFF
cmake --build . -j$(nproc)
cmake --install .
```

Use the existing target/toolchain/install-prefix options when configuring a
new build directory. Use default clock settings unless the actual HDMI
clocks are known to differ. Preserve the existing boot files and a working
kernel/overlay backup. Install the matching kernel and `paula.dtbo`, enable
`dtoverlay=paula,enabled=on` (optional additional settings as above) and
power-cycle after writes finish. On the maintainer's setup Emu68Reboot
sometimes produced a Software Failure or failed startup; power-cycling is
preferred. The old kernel/overlay can be restored if necessary. Build the
Amiga programs with `build_tools.sh` and transfer the binaries; do not
ship the Python-generated raw-probe HUNK executables as current tools.

### Regression and performance qualification

Run from the repository root:

```sh
sh scripts/paula/test_release.sh HEAD
sh scripts/paula/test_live_performance.sh
```

Pass the tested pre-change Git ref instead of HEAD when comparing a future
renderer patch. The release suite runs the actual host tests for CMake
configurations, boot/core conflict rules, live filter and scheduler logic,
manual and modulation playback, hardware gain, Copper and Chip RAM
observations, mixer/probe discovery, icon generation, binary capture,
native CLI entry points with mocked AmigaOS calls, historical CLI instruction
model, reconstruction spectra and 17 core
PCM/DMA/IRQ comparisons. The live microbenchmark separately exercises the
actual live renderer with four DMA channels and mocked cache transport:
raw/frame, A1200/frame, A1200/subframe with no interior writes, and splits
every 16 or every output frame. It checks read/IRQ counts and frame output;
the elapsed host time is illustrative, not CM4 performance or CPU0 load.

For actual target timing, build the release configuration with only
`-DPAULA_PROFILE=ON` changed. Boot with `timing=subframe`, use representative
native and 14-bit AHI playback and test the five modes. Wait at least two
seconds after each setting change before taking `PaulaPerf` snapshots:

```text
PaulaNearest
PaulaPerf > RAM:nearest.txt
PaulaLinear
PaulaPerf > RAM:linear.txt
PaulaCubic
PaulaPerf > RAM:cubic.txt
PaulaSinc
PaulaPerf > RAM:sinc.txt
PaulaBlep
PaulaPerf > RAM:blep.txt
```

Insert the waiting period after **each** mode command. Repeat samples if a
reporting boundary or unusual load makes a result ambiguous. Transfer to
the host and run `python3 scripts/paula/read_performance.py nearest.txt
linear.txt cubic.txt sinc.txt blep.txt` (one Shell line). Review average and
peak processing time against the 20.833 us frame budget, over-budget
counts, lag, and changes in cumulative misses/drops/history failures. The
metrics exclude pacing, MAI FIFO waits/writes and CPU0 physical bus cost.
Check idle playback, reference demos and streaming AHI including startup.
Compare `timing=frame` if subframe regressions are suspected. Disable
profiling and diagnostics again for the release image.

### Release acceptance and known limitations

* Rebuild and test all native tools, including unsupported/older firmware
  rejection without crashes; disabled worker rejects setting commands.
* Test volume/stereo/reconstruction CLI commands, GUI refresh and defaults,
  binary capture on a diagnostic build, and the unchanged Perf text parser.
* Verify the release and developer target builds and matching overlay.
* Confirm native MODs, Chapter 7, Brutalism, AHI 8/14-bit and previous manual
  and attachment tests. Test CPU1/logger conflict and disabled overlay.
  CPU3/PPC, other HDMI modes/ports, other Pi models and other board revisions
  are not established by the maintainer's single CM4 configuration.
* Document the separate CPU and chipset bus limitations (Stages 7E–8E),
  approximated PWM/analog response and internal modulation timing; the
  firmware cannot guarantee full Paula hardware fidelity. Audio output from
  dedicated HDMI AHI drivers has not been tested for coexistence.
* The capture stop and global selector protocol retains its existing bounded
  wait and non-atomic snapshot limitations; legacy tools must not be used
  concurrently. No new firmware synchronization is introduced here.
* The host suite does not independently review or certify the AI-generated
  source, and target compilation/compatibility beyond the tested system is
  still required. A release candidate is for wider testing, not a claim of
  official Emu68/PiStorm support or production-wide compatibility.

After the target checks pass, tag the exact tested source and record target
hardware, build options and test results. Keep earlier working firmware
available. Do not tag an untested build as a stable release.

## CM5-C3 — Continuous PCM output backend (experimental)

BCM2712/PiStorm only. This stage does not enable Paula capture, emulation,
secondary-core audio, or runtime video mode switching. The default builds
(including BCM2711) remain unaffected. The PCM backend is compiled only for
CM5_HDMI_TONE or CM5_HDMI_PCM_TEST, and the latter is mutually exclusive with
the probe, tone, boot trace and all Paula flags.

The single-owner backend in `src/bcm2712/hdmi_audio_pcm.{c,h}` separates
bounded audio packet configuration/restoration from nonblocking stereo
submission. Open snapshots the existing registers and packet slot, start
enables MAI, and close stops and flushes MAI and restores the snapshot. No
video, PHY or clock registers are written. A submit accepts signed 24-bit
PCM (saturating larger inputs) and returns OK only after both channel
words have been written. On WAIT the caller retries the same frame; a
partially submitted right channel is retained, preventing duplication
or channel slip when FULL changes between writes. No hidden waits,
allocations, bus transactions or implicit silence insertion during submit.
A single caller must own the backend and its IO callbacks for the full
session. Callers must bound waits; this interface is not yet a runtime
scheduler or hotplug/reset handler.

The boot diagnostic runs on CPU0 before Amiga execution:
5 s silent PCM, 5 s left, 5 s right, 5 s both, 1 s silent tail.
All signals are low-amplitude synthetic 1 kHz triangles; no Paula replay.
It uses the exact validated C1 mode/clock guard (HDMI0, firmware-selected
1080p60). Explicit vc5-hdmi overrides, DVI or other modes may be rejected
without writes. The diagnostic has a 23 s streaming deadline and 10 ms
no-progress deadline, plus bounded packet handshakes. It then displays
the result for 10 seconds and returns to the normal boot path.

On success: FRAMES=000f6180 (1008000), WORDS=001ec300 (2016000),
PARTIAL_FRAME=00000000, RESULT=00000000. ELAPSED_MS is reported in hex
and should be near 21000 decimal on hardware; FIFO_WAITS is a polling
count, not an underrun count. Restoration failure leaves the audio
packet slot disabled and reports RESULT=4. Other results: 1 packet
enable timeout, 2 stream deadline, 3 FIFO/no-progress timeout, 5 invalid
MAI read. A SKIP message means the mode or initial state was rejected.
The elapsed time and register readbacks are not proof of glitch-free
audio; hardware listening and normal boot are still required.

Host: `sh scripts/paula/test_cm5_hdmi_pcm.sh` (includes legacy C2);
`python3 scripts/paula/test_build_config.py`. The mock verifies register
isolation, stereo ordering and partial submissions, saturation, parity,
block phase, failure cleanup and repeated ownership. It cannot characterize
real FIFO pacing, underruns or monitor lock. Target build and CM5
hardware validation are separate. AI-assisted implementation with OpenAI
ChatGPT under Björn Hutmacher's development direction.

## CM5-C4 — CPU1 runtime PCM diagnostic (experimental)

Independent fork, BCM2712/PiStorm only, default OFF. Build with
`CM5_HDMI_RUNTIME_TEST=ON` and every other Paula/CM5 diagnostic option OFF.
CPU0 remains the M68K owner; CPU2 and CPU3 follow the upstream housekeeping
and optional PPC startup policy unchanged. No Paula capture, emulation, guest
ABI, Split-Bus hooks, or extra bus transactions are introduced here.

The BCM2712 startup path normally does not start CPU1. C4 requests it only
after successful acknowledgements from the required upstream secondaries,
only with async-log absent, and only if PSCI AFFINITY_INFO confirms CPU1 OFF.
PSCI CPU_ON uses the existing secondary bootstrap and a dedicated 64 KiB
stack, after all upstream secondary startup. Do NOT write the CPU1 warm
reload mailbox (overlaps the upstream Split-Bus stop flag). If confirmation,
allocation, CPU_ON or the one-second readiness handshake fails, the test
is skipped; a late worker cannot take a cancelled session. The stack is
retained until cold reboot. This diagnostic is deliberately cold-boot-only;
an already-online CPU1 is not commandeered.

CPU1 publishes readiness after releasing boot_lock. CPU0 displays a brief
pre-guest readiness message, then releases the one-shot gate immediately
before MainLoop, after M68K context, cache setup, housekeeping and PPC-start
release. CPU1 alone owns the PCM backend. Afterward CPU1 returns to the
existing idle path; no automatic migration or retry. It is not powered off.
Gate transitions use acquire/release atomics and SEV/WFE; no heap or bus
access, framebuffer drawing or logging inside the sample submission loop.

The diagnostic submits 4,608,000 stereo frames at 48 kHz: five seconds
silence, six repeats of five seconds left, five seconds right, five
seconds both, and one second silence (96 seconds total). Same low-amplitude
1 kHz triangles as C3. 100 s streaming deadline and 10 ms no-progress
deadline, plus bounded packet handshakes. All output uses the exact
C1 firmware-selected HDMI0 1080p60 signature.

Keep the display at that physical mode. Do not explicitly modeset, unplug
HDMI, reset/reboot or use another HDMI audio driver during the test.
Every 10 ms and before close, a read-only best-effort guard checks the
mode, packet slot and MAI enable. If ownership/mode no longer matches,
stop submitting and do not write stale saved registers into the changed
mode (RESULT=6, RESTORE_SKIPPED=1); power cycle to recover. This is not
a synchronization mechanism with arbitrary video/audio drivers and is
not general hotplug/reset/modeset support. If an explicit mode is already
unsupported at open, reject without taking ownership.

Results go to existing kprintf UART/SWD telemetry, NOT the active
framebuffer. Expected values in hex: CPU=1, PCM_TEST_SECONDS=00000060,
FRAMES=00465000, WORDS=008ca000, ELAPSED_MS near 00017700,
PARTIAL_FRAME=0, RESULT=0, SESSION_RESULT=0 and RESTORED_PACKET_CFG as
at C3. FIFO_WAITS counts polls, not underruns. SESSION_RESULT=7 means
open rejected/failed; codes 1-5 follow C3 where applicable. Normal boot,
six audible cycles and stable RTG/USB/storage demonstrate simultaneous
operation; exact counters/cleanup require the existing debug log.
No new guest-readable status address is added.

Host: run `sh scripts/paula/test_cm5_hdmi_pcm.sh` (includes C2/C3 and
C4 gate, simulated pacing, channel isolation, FIFO, cancellation,
timeout, mode drift and restoration tests), plus
`python3 scripts/paula/test_build_config.py`. Host checks do not
validate PSCI startup, real HDMI pacing, contention, or hardware reset.
Test physically on CM5 only. AI-assisted implementation with OpenAI
ChatGPT under Björn Hutmacher's development direction.

### CM5-D1: logical write capture diagnostic (experimental)

The independent BCM2712/PiStorm build option `CM5_PAULA_CAPTURE_TEST`
defaults to OFF. All other Paula and CM5 diagnostic options must be OFF.
This is capture-only, not a supported CM5 Paula audio configuration.
The existing CPU0 logical write hook observes guest Chip RAM and audio
register writes without adding physical transactions or installing an HDMI
worker. PPC-enabled boots leave capture disarmed. The queue is drained on
CPU0, including CIA LED transitions; this stage does not seed CIA state
from physical hardware, render PCM, or service the sample cache. A trace
is bounded, disabled until explicitly armed, and cleared on guest bus reset.
Existing CM4 behavior is unchanged by the option when OFF.

Stream 0 adds diagnostic kind `PD_CM5_CHIP_WRITE | n`, where n is 1..4,
a is the byte address and b is the right-aligned big-endian payload.
Larger accesses are split into consecutive records of up to four bytes.
These are **logical** CPU writes, not evidence that a posted Split-Bus
transaction has completed electrically. Physical readback and cache
service/ordering are separate validation stages. As before, odd or
byte-wide custom register accesses are not reconstructed.

The build advertises a separate six-cell `zyonee,paula-cm5-capture`
capability rather than claiming the mixer ABI. Run the new
`PaulaCM5CaptureTest` guest utility with all audio players stopped.
It verifies capability and trace availability, obtains one audio channel,
writes a muted register sequence and known Chip RAM values, then checks
ordered trace records, physical guest readback and loss counters.
The test does not check Copper/Blitter writes, interrupt timing, playback
or cache coherency. See `scripts/paula/test_cm5_capture.sh` for the
host-side decoder, trace limit, reset and no-extra-read regression.

### CM5-D2 experimental integrated BCM2712 runtime

This independent-fork port enables `PAULA_HDMI=ON` for `TARGET=bcm2712`,
`VARIANT=pistorm`. It reuses the established Paula renderer, reconstruction,
mixer and sample history. It does not implement native Copper write capture,
C790/Unicam or hardware Paula replacement.

* Only dedicated CPU1 may own HDMI audio (cold PSCI startup with its own stack).
  CPU0 services the cache; CPU2 remains the housekeeper and CPU3 remains
  reserved for upstream PPC. Async logging takes priority; PPC enabled,
  unsupported core selection or explicit HDMI1 disables this CM5 feature.
* Enable with `dtoverlay=paula,enabled=on,core=1,hdmi_port=0,reconstruction=blep`.
  Absent overlay/enable, no live capture or optional CPU1 startup is requested.
* HDMI0 only, 48 kHz stereo; at D2 the C1/C3 validated 1080p60 register
  state was required. E2/E3/E3.1 subsequently extended the guard (see E4). No PHY, video, PLL or clock changes, hotplug or dynamic modeset
  support. A visible mode/ownership change or FIFO failure stops the worker
  and disables capture until cold boot. See `PP_MAI_ERROR`: 3 FIFO timeout,
  4 restore failed, 5 PCM failure, 6 changed mode, 7 open/preflight failed.
* Cache fills run at CPU0 dispatch points, one page per service, using 64
  aligned tagged longword reads after observed Split-Bus idle. A timeout,
  even if recovered by the normal bus machinery, rejects the whole page.
  This conservative implementation was not yet performance-qualified at D2.
* The physical reset paths park the audio worker before discarding sample
  and replay metadata. On acknowledgement timeout, disable capture and stop
  rather than reset queues with a potentially active reader.
* Developer-only `CM5_PAULA_CACHE_TEST=ON` is separate from live audio and
  D1; it has no renderer or audio worker. With all other Paula and HDMI
  diagnostic flags OFF, build the guest test from the source root:
  `m68k-amigaos-gcc -m68020 -mcrt=nix20 -O2 -Wall -Wextra -Iinclude scripts/paula/amiga/paula_cm5_cache_test.c -o PaulaCM5CacheTest`.
  Run on a fresh diagnostic boot with PPC off. It checks full pages, posted
  writes, write-through, refill, and cleanup, expecting three successful
  fills, eleven cached write bytes, no stale fills and zero rendered frames.
* Existing CM4 options and mixer ABI remain unchanged. CM5 sample audit
  and the CM4 boot tone are excluded from live BCM2712 builds. Host tests
  cover the cache publication model; actual Split-Bus throughput, audio
  quality and reboot behaviour require CM5 hardware validation.

## CM5-E4: dual-platform release candidate

This stage consolidates the CM5 hardware results and tests the transition
from developer options to the normal live-audio build. It changes no
renderer, bus, HDMI register programming, CPU allocation, guest ABI or
overlay parameters. The independent fork remains experimental.

### BCM2712 qualification

The CM5/PiStorm32-Lite A1200 tests through E3.1 covered native module
playback, AHI Paula playback, mixer controls, multitasking and these
physical HDMI0 output modes:

| Physical mode | 50 Hz | 60 Hz |
| --- | --- | --- |
| 1280x720 | E3 passed | E3 passed |
| 1280x800 | E3.1 passed | E3.1 passed |
| 1920x1080 | E3/E3.1 passed | E3 passed |

The E3.1 change fixes the mode-specific sync polarity check for
1280x800. The host PCM fixtures cover all 26 explicit progressive
mode signatures; the other 20 combinations are not hardware-qualified.
Firmware-negotiated modes beyond 1080p are not qualified by the guard.
The physical HDMI mode is distinct from the guest RTG canvas size.

The E3.1 profiled BLEP snapshots at 1080p50, 1280x800p50 and
1280x800p60 contain about 7.9 million frames in total, with average
worker rendering time 0.409–0.415 microseconds per frame and reported
peak at most 3.056 microseconds. No over-budget frames, event drops,
cache misses, history failures, MAI errors or guard failures were
recorded in those snapshots. Two cumulative replay-silent frames
were reported at 1080p50. This is measured renderer work, not total
CPU0/cache/HDMI transport load or a guarantee of glitch-free playback.

### Normal build and configuration

For BCM2712 use the normal target build with these additional options
(explicit OFF values also clear options left in a developer CMake cache):

```sh
cmake -S . -B build-cm5-master \
  -DTARGET=bcm2712 -DVARIANT=pistorm \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchains/aarch64-linux-gnu.cmake" \
  -DCMAKE_INSTALL_PREFIX="$PWD/build-cm5-master/install" \
  -DENABLE_DISASM=OFF -DENABLE_SWD_68K=OFF \
  -DPAULA_HDMI=ON -DPAULA_CAPTURE=OFF -DPAULA_HDMI_PORT=0 \
  -DPAULA_DIAGNOSTICS=OFF -DPAULA_PROFILE=OFF \
  -DPAULA_SAMPLE_AUDIT=OFF -DPAULA_PCM_CAPTURE=OFF \
  -DPAULA_HDMI_TEST=OFF -DCM5_HDMI_PROBE=OFF -DCM5_HDMI_TONE=OFF \
  -DCM5_HDMI_PCM_TEST=OFF -DCM5_HDMI_RUNTIME_TEST=OFF \
  -DCM5_BOOT_TRACE=OFF -DCM5_PAULA_CAPTURE_TEST=OFF \
  -DCM5_PAULA_CACHE_TEST=OFF
cmake --build build-cm5-master -j"$(nproc)"
cmake --install build-cm5-master
```

Install Emu68-pistorm5.gz and its matching overlays, keeping the proven
boot configuration and a backup of the working kernel. For example:

```ini
kernel=Emu68-pistorm5.gz
dtoverlay=vc5-hdmi,width=1920,height=1080,refresh=50
dtoverlay=paula,enabled=on,core=1,hdmi_port=0,reconstruction=blep,latency=50
```

Use only one active physical mode override. For CM5-E4, PPC was excluded;
CM5-P7 supersedes that restriction for non-diagnostic builds. Leave
asynchronous logging disabled for CM5 Paula. No boot test tone is expected. Missing
or disabled Paula overlay leaves audio capture and worker inactive.
Basic runtime counters, mixer controls, guard checks and failure
reporting remain present without profiling or diagnostic traces.

CM5 requires dedicated CPU1, HDMI0, progressive RGB 8-bit HDMI
without scrambling. Unsupported modes, DVI, HDMI1 and occupied CPU1
remain excluded. The original E4 PPC exclusion is superseded by P7 for
non-diagnostic builds. Hotplug, physical mode changes
during audio, other HDMI audio owners and automatic worker migration
are not supported. The read-only guard is a fail-closed check, not an
ownership interlock with arbitrary drivers. Cold reboot after changing
the physical mode. C790/Unicam support is independent of this work.

### Release acceptance

* Run `sh scripts/paula/test_release.sh <previous-tested-ref>` and
  `sh scripts/paula/test_live_performance.sh` from the source root.
* Cross-build the normal BCM2712 target and, separately, the BCM2711
  raspi64/pistorm target with live Paula and developer flags OFF.
  The latter is a compile check only; no CM4 hardware test is required
  for this CM5 development stage.
* On CM5 cold boot with normal live audio at 1080p50 and 1080p60,
  verify native and AHI Paula playback, mixer changes, multitasking,
  RTG, storage and USB. Repeat a 1280x800 mode as a polarity regression.
* Use the matching AmigaOS PaulaPerf utility to save snapshots during
  active playback. For example, `PaulaPerf > USB:CM5-E4-1080p50.txt`.
  Decode on the host using
  `python3 scripts/paula/read_performance.py --cm5 <snapshot>`.
  Flags 0x7, growing rendered/submitted/nonzero counts, zero MAI
  error and no latched guard failure are expected. Check drop, replay
  and cache counters rather than treating FIFO polls as underruns.
  No active performance interval is normal with profiling OFF.
* Cold boot without the Paula overlay and verify normal operation and
  inactive audio/mixer state. Re-enable the overlay for daily use.
* Tag only the exact source that passes the target build and these
  hardware checks. Retain the previous CM4 release candidate and its
  test history; this does not establish CM4 hardware compatibility of
  the new merged branch or independent Pi 5 compatibility.

No claim of complete hardware Paula accuracy is made: the existing
CPU-originated register capture, Copper/Blitter observation, replay
timing, analog response and modulation limitations still apply.

## CM5-P2: serialize sample-cache publication for PPC (preparation)

For future simultaneous execution in the independent fork, CPU0's
CM5 live sample-cache service uses the existing Emu68 guest bus ticket
when PPC is enabled. The lock spans selection/claim, the checked page
read, live/history baseline copy, request retirement and publication
of ready state. A PPC write that would otherwise be ignored while
the page is still loading must wait until publication. Posted-write
draining and error checks remain in the existing page reader. CPU1
does not acquire the bus lock, and no lock is acquired when PPC is
disabled or the service is idle. The service processes at most one
page per ticket; this is not a measured bound on elapsed bus hold time.

All existing CM5 PPC exclusions remain active, including the page
reader's PPC rejection. P2 does not enable simultaneous operation
or change reset handling, the guest ABI, overlays, core assignments,
the renderer, the Split-Bus protocol or the BCM2711 cache path.
Before lifting the exclusions, resolve reset quiescence and verify
all guest write producers are serialized with the same ticket.
Host regression uses the real mirror/queue and a deterministic
mock of guest-bus ownership. It checks delayed competing writes,
history, cross-page write-through, timeout, retry, queue priority,
stop while waiting and queue wrap. It does not validate target
memory barriers, bus latency or simultaneous hardware execution.
Run `sh scripts/paula/test_cm5_ppc_lock.sh` (also in the release suite).


### CM5-P3: experimental Paula/PPC coexistence

Independent fork only. Build with `TARGET=bcm2712`, `VARIANT=pistorm`,
`PAULA_HDMI=ON`, `CM5_PAULA_PPC_EXPERIMENTAL=ON` and
`PAULA_DIAGNOSTICS=OFF`. At this historical stage the option defaulted OFF and was not supported
on BCM2711 or in developer capture/tone builds. P7 retires the option. Ordinary profiling is
optional. CPU0 remains M68k and the single cache refill dispatcher;
CPU1 remains the exclusive HDMI/renderer worker, CPU2 housekeeping, and
CPU3 PPC. No automatic migration or core sharing. Async logging still
takes priority; existing PSCI startup and HDMI preflight remain required.

A PPC-enabled live refill uses the P2 guest ticket through ready
publication. Ordinary trapped guest writes run their capture hooks under
the same ticket. This is not proof of coverage for every PPC access,
notably exclusive load/store instructions targeting physical Chip RAM.
No direct PPC hardware access or upstream JIT behavior is changed.

In the original P3 through P3.2 builds, when PPC is configured and the
live session is active, a guest reset requests permanent audio stop and disarms capture, retaining allocation
and queue contents; no destructive queue reset or automatic rearm.
The existing worker stop path relinquishes HDMI independently. This
does not guarantee PPC quiescence or change upstream PPC reset handling.
A full Emu68 reboot is required to restore audio. A cold initial guest
reset before the session is armed is unaffected. Ordinary no-PPC reset
behavior remains unchanged. See CM5-P5 below for the guarded replacement.

Use 1080p60 for the first CM5 hardware test. First test PPC off, then
with `dtoverlay=ppc` and the normal Paula overlay. Verify actual PPC
execution separately, then concurrent playback and PPC computation
before exercising additional shared-bus workloads. Compare PaulaPerf
snapshots, cache/replay loss and HDMI guard status. Do not treat a
configured PPC flag as proof of PPC execution. Keep the prior verified
kernel available. Warm-reset/rearm qualification is handled in CM5-P5.

### CM5-P3.1: boot decision observation

The experimental P3 build records the CPU0 startup decision in otherwise
inactive physical sample-audit words 55–60 of the existing 128-word
PaulaPerf bank. Signature P3B1 identifies the layout. Records survive
mixer initialization and guest reset without changing mixer or probe ABI,
the HDMI guard words 51–54, or any core startup decisions.
Use `PaulaPerf > USB:CM5-P3.1-PPC-enabled.txt` even if audio is inactive.
Decode with `python3 scripts/paula/read_performance.py --cm5 <file>`.
The CPU2/3 acknowledgement records the existing boot-lock observation,
not proof of PPC execution. CPU1 result is the last PSCI call (affinity
or CPU_ON, identified by flags). No extra PSCI calls, bus reads or delays.

### CM5-P3.2: bounded PPC initialization wait

P3.1 hardware snapshots report successful CPU3 PSCI CPU_ON but no
boot-lock acknowledgement; CPU1 is never attempted. For the opt-in live
Paula/PPC configuration only, after a successful CPU3 request and a
confirmed CPU2 startup, wait up to five seconds using the architectural
counter instead of the upstream five-million-poll limit. Do not waive
the acknowledgement requirement, change core assignments or reuse an
unconfirmed secondary's stack for Paula. On timeout, keep the existing
upstream fallback and skip Paula. CPU3's entry, InitPPC entry/completion,
and boot-lock release are reported by independent atomic flag updates,
including late completion. This observes initialization, not guest PPC
execution. The longer wait is a hypothesis test, not a confirmed fix.

### CM5-P4: concurrent workload hardware evidence

On A1200/PiStorm32-Lite/CM5, Dhrystone 2.1 (5,000,000 iterations)
reported 1,880,406 M68k and 4,716,981 PPC Dhrystones/s without playback,
and 1,877,581 M68k and 4,716,981 PPC Dhrystones/s during BLEP playback.
Both verification checks passed. PaulaPerf before/after showed 914,594
additional nonzero PCM frames, zero added event drops, cache misses,
history failures, silent frames or resynchronizations; no HDMI error.
Rendering intervals averaged 0.395 and 0.384 microseconds per frame.
These are one benchmark pair and sampled rendering intervals, not a
general PPC throughput or shared-bus contention guarantee. The P3.2
warm reset disabled Paula as designed; DhryPPC passed after reboot.

### CM5-P5: guarded PPC-enabled warm-reset rearm

Still opt-in, using the existing experimental build option. CPU0 first
requests the existing PPC reset pause. A new checked return value confirms
a fresh CPU3 parked acknowledgement, after its JIT has stopped and its
reset cleanup has completed; absence of a running PPC, or timeout, is
not proof of quiescence. Other reset callers retain the upstream void
interface and timeout policy. Next CPU1 pauses and closes the PCM session,
acknowledging only after relinquishing renderer/cache references. CPU0
then disables capture and performs the existing hardware reset. Neither
core's acknowledgement is awaited while holding the guest bus ticket.

After Split-Bus restoration, overlay and CPU0 reset work, require the
saved PIO configuration, matching nonzero gateware handshake signature,
BUS_IDLE and released KBRESET before rearming with PPC. These checks
are evidence of reset recovery, not exhaustive hardware validation.
Before releasing PPC, reset the existing Paula queues and diagnostics,
retain allocated storage and mixer requests/defaults, seed reset CIA
state, and release CPU1 into a fresh guarded HDMI session. No new sample
storage allocation or direct CPU1 bus access. A missing acknowledgement,
failed link check or failed mirror rearm permanently disarms Paula for
this Emu68 boot; no destructive queue clearing on missing quiescence.
A late acknowledgement cannot revive it. Existing PPC timeout behavior
outside Paula is not changed. The startup P3B1 flag word adds sticky
milestones for PPC parked, audio parked, link ready and rearmed; these
are diagnostic evidence only and never authorize future resets.
Each reset requires fresh acknowledgements. A successful rearm milestone
does not by itself prove the subsequent HDMI session opened successfully.

Host policy/state tests exercise the actual CPU0 reset controller using
mock acknowledgements and hardware state, including failure and repeated
reset paths. Physical CM5 validation is required for both software and
keyboard warm resets, sustained playback after reset, and PPC execution.
No physical CM4 validation. Existing non-PPC warm reset rearm still
uses the CPU1 acknowledgement, now after overlay/JIT restore.

### CM5-P6/P6.1: upstream reset handshake and HDMI reopen

P6 integrates upstream's PPC parked/running handshake and reset hold.
The fork's checked wrapper calls the upstream pause and tests the running
state before permitting the audio reset transaction; it does not change
the upstream timeout. P6.1 corrects explicit-modeset HDMI reopen validation:
HD_VID_CTL bit 19 is accepted at startup, as it already was during live
playback, and the latched runtime expectation is masked consistently.
Firmware-mode startup validation, polarity, timing, PLL and ownership checks
remain strict. The host test reproduces the observed 0xc0090000 readback
and six session reopens.

Hardware validation of P6.1 on A1200/PiStorm32-Lite/CM5 covered six
consecutive warm reboots with PPC enabled, native Paula and AHI 14-bit
playback, PaulaMixer and DhryPPC verification. With PPC disabled, native
and AHI playback, mixer, two warm reboots, RTG, USB and storage also passed.
The corresponding BLEP snapshots reported:

| P6.1 snapshot | Mean work (µs/frame) | Peak (µs/frame) | Rendered / submitted frames |
| --- | ---: | ---: | ---: |
| PPC enabled, before reset | 0.385 | 2.389 | 4263338 / 4263338 |
| PPC enabled, after reset 6 | 0.368 | 2.167 | 2762130 / 2762130 |
| PPC disabled, after testing | 0.416 | 2.593 | 3088517 / 3088516 |

All three reported zero frames over budget, replay lag, replay-silent
frames, cache misses, dropped events, history failures, MAI errors and
latched HDMI guard failures. Resync counters were 7, 9 and 9 respectively;
zero recovery events are not claimed. Reset flags are sticky milestones,
not per-reset acknowledgements. These samples measure renderer work, not
bus contention or long-term latency. Full host release regression against
paula-hdmi-rc3 passed (120 configurations, 17 bit-identical PCM/DMA/IRQ/reload
scenarios); BCM2711 physical hardware was not retested.

### CM5-P7: consolidate the PPC coexistence build policy

The regular `TARGET=bcm2712`, `VARIANT=pistorm`, `PAULA_HDMI=ON`,
`PAULA_DIAGNOSTICS=OFF` build now selects exactly the existing P6.1
coexistence compile-time path. No new runtime logic or core assignment
is introduced. `PAULA_PROFILE` remains optional. With the Paula and PPC
overlays both enabled, CPU1 renders audio while CPU3 runs PPC. The usual
async logging, startup, guest-bus and reset safety checks remain.
Failure to confirm PPC/audio pause or link recovery disarms audio until
a full Emu68 reboot. No live Paula runs unless its overlay enables it.

The old CMake option `CM5_PAULA_PPC_EXPERIMENTAL` is retired and ignored
with a migration warning for either cached value; the name is retained
only as an internal compile definition for the proven path. Remove the
cached variable with `cmake -U CM5_PAULA_PPC_EXPERIMENTAL ...`.
Diagnostic live builds still exclude PPC, including PCM capture.
Capture-only and other developer builds cannot acquire this definition.
BCM2711 keeps its existing core-selection and PPC conflict policy.
The default build with `PAULA_HDMI=OFF` is unchanged.

Before tagging RC4, repeat the release suite, cross-build both live targets
with diagnostics OFF, and cold boot CM5 with PPC both enabled and disabled.
Repeat the warm resets, native/AHI playback, mixer and DhryPPC checks,
and confirm normal operation with Paula disabled. Test PPC with diagnostics
enabled separately for the expected fail-closed audio policy if using
that developer configuration. No new physical CM4 or Pi 5 qualification
is implied. Concurrent PPC execution with arbitrary direct hardware
access, unobserved bus-master writes and all PPC applications remains
outside the demonstrated test coverage.
