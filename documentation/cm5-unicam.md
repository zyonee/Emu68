# Experimental BCM2712 C790 support

CM5-U1 is an audit and a read-only AmigaOS device-tree probe, separate
from Paula HDMI. It does not enable video capture or modify the kernel,
overlays, embedded resources, or the physical hardware.

## Baseline and architecture

The tested Paula HDMI RC4 baseline maps the full RP1 register window
at guest 0xf3000000 and the VC7 window at guest 0xf4000000.
The existing unicam.resource (source revision 8b990d857b95) is embedded
in Emu68 but is maintained separately. Its legacy implementation uses
BCM283x/BCM2711 GPIO, BSC I2C, Unicam and VC4/VC6 display-list registers.
It initializes the TC358743 bridge with a 576p EDID, RGB888 and one
CSI lane. The guest resource API can be retained; the register backends
cannot simply be reused on BCM2712.

The CM5/CM5 Lite IO-board DTBs shipped with Emu68 describe:

| Block | Guest address (existing mapping) | Symbol |
| --- | --- | --- |
| RP1 CSI0 CFE | 0xf3110000 | rp1_csi0 |
| RP1 CSI1 CFE | 0xf3128000 | rp1_csi1 |
| RP1 camera 0 I2C | 0xf3088000 | i2c_csi_dsi0 |
| RP1 camera 1 I2C | 0xf3070000 | i2c_csi_dsi1 |
| RP1 GPIO | 0xf30d0000 | rp1_gpio |
| RP1 clocks | 0xf3018000 | rp1_clocks |
| VC7 HVS | 0xf4580000 | hvs |

The DT addresses describe the reference carrier, not necessarily the
user's actual wiring; confirm the camera connector before selecting
an I2C or CSI instance. The CFE and DSI nodes share hardware windows.
Do not reset RP1 globally or disturb PiStorm's ongoing PIO/DMA activity.

Recommended path:

* U1: verify live DT and camera connector; no hardware register access.
* U2: bounded discovery of the selected RP1 control bus and C790 chip ID.
* U3: board-specific bridge setup (reuse the existing 576p RGB888 mode).
* U4: RP1 CSI/DPHY and CFE DMA capture to an exclusively owned buffer;
  validate guest/physical/DMA addressing, bounds and cache coherency.
* U5: display a captured frame using VC7 safely, respecting the existing
  mode and HVS ownership. No HDMI audio register programming.
* U6: integrate with unicam.resource and VideoCore.card for RTG/native
  switching and scaling.
* U7: regression tests with Paula HDMI, PPC, resets and normal boot.

The capture path should use AmigaOS 68k drivers and actual hardware; it
does not require another ARM worker core. Initial capture tests should
avoid automatic boot-time startup so failure is recoverable.

## Probe

Build from the repository root:

    sh scripts/unicam/amiga/build_probe.sh

Copy build/unicam-tools/C790Probe to the transfer drive, run from
AmigaShell with a normal RC4 kernel (leave unicam boot disabled):

    USB:C790Probe > USB:CM5-U1.txt

The probe enumerates published metadata and makes no hardware register
reads or writes. A disabled DT node does not imply a hardware fault.
It prints raw big-endian DT cells, not guessed hardware addresses.
The guest compiler and physical target must validate the probe.

## References

* https://github.com/michalsc/unicam.resource/tree/8b990d857b95ce8fbd21369ece80e1afafb8976c
* https://github.com/michalsc/devicetree.resource/blob/9366c2489e219374674fc3780a35b89766a3a5eb/sfd/devicetree_lib.sfd
* https://docs.kernel.org/next/admin-guide/media/raspberrypi-rp1-cfe.html
* https://wiki.geekworm.com/C790

## CM5-U2A: selected carrier and register preflight

The PiStorm32-Lite CM4 carrier schematic routes the 15-pin J4 connector
to CM4 CAM1, which uses CM5 MIPI0 on the same module pins. Control
signals are I2C6 SDA/SCL on RP1 GPIO38/39, and CAM_GPIO on GPIO34.
All are in RP1 GPIO bank 2. GPIO51/52 can also route I2C6, so their
existing mux state is recorded. Do not select GPIO0/1 or I2C0.

Run with unicam boot disabled:

    sh scripts/unicam/amiga/build_probe.sh
    USB:C790Probe MMIO > USB:CM5-U2A.txt

The first command runs on the build host; copy the resulting executable
to USB: before running the second command on the Amiga. No new kernel
or overlay is required. With no argument, the original U1 device-tree
dump is retained. The MMIO option checks the BCM2712 DT and all relevant
published address ranges before reading RP1 registers. It reads only
GPIO bank 2 and non-destructive I2C6 registers; it does not alter pin
mux, pulls, clock rates, camera power, IRQ masks, or FIFOs. A reported
DesignWare controller ID is not a TC358743 bridge chip ID.

The next step requires interpreting the actual pin configuration and
I2C controller state before attempting a bounded bridge-ID read.

* https://github.com/PiStorm/cm4board/blob/master/CM4_PiStorm32Lite/CM4_PiStorm32Lite.kicad_sch
* https://datasheets.raspberrypi.com/cm5/cm5-datasheet.pdf
* https://datasheets.raspberrypi.com/rp1/rp1-peripherals.pdf
* https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/pinctrl/pinctrl-rp1.c

## CM5-U2B: temporary bridge-ID transaction

U2A on the CM5 Lite found the DesignWare component signature 0x44570140,
an idle disabled I2C6, GPIO38/39 disconnected (CTRL=0x9f, PAD=0xd6),
and GPIO34 high. GPIO51/52 are not muxed to I2C6. This is not a
measurement of the bridge supply voltage.

    sh scripts/unicam/test_c790_i2c_probe.sh
    sh scripts/unicam/amiga/build_probe.sh

Copy the updated C790Probe to USB: and, with the C790 attached and
the unicam overlay disabled, run on the Amiga:

    USB:C790Probe READID > USB:CM5-U2B.txt

This action is explicitly opt-in. The original MMIO and DT-only modes
remain available. READID checks the same address ranges and requires the
observed idle state and disconnected pin muxes before touching anything.
It masks I2C6 interrupts, saves five controller registers, configures
standard-speed master mode with conservative timing counts (1600/1800),
selects I2C6 FSEL3 on GPIO38/39 and enables pull-ups and open-drain I2C.
It uses one combined write-address/read transaction at 7-bit address
0x0f, register 0x0000, two response bytes (little endian), repeated
START and STOP. No bridge configuration register is written. The
controller is polled, with finite limits; the Amiga task is temporarily
forbidden from switching (interrupts remain enabled). No global
clock/IRQ/reset, GPIO34 or CSI receiver configuration is changed.
All touched pin and controller configuration is restored and checked
on normal success, NACK or timeout where hardware permits restoration.
If restoration cannot be confirmed, the log instructs a power-cycle.

Result codes: 0=accepted chip ID, 1=preconditions rejected,
2=configuration readback mismatch, 3=enable timeout,
4=bus not released or idle, 5=transfer abort, 6=transfer timeout,
7=unexpected chip ID. A successful response requires two bytes and
STOP with no transfer error; the high byte of CHIPID should be zero.
A zero high byte identifies a candidate, not an independent hardware
authentication. The low byte is the revision.

The host regression uses the same transaction implementation with
mocked register access. Physical I2C timing and electrical behaviour
must be tested on the carrier. No kernel rebuild is necessary.

References:
* https://datasheets.raspberrypi.com/rp1/rp1-peripherals.pdf
* https://github.com/torvalds/linux/blob/master/drivers/i2c/busses/i2c-designware-master.c
* https://github.com/torvalds/linux/blob/master/drivers/media/i2c/tc358743.c
* https://github.com/raspberrypi/linux/blob/rpi-6.12.y/arch/arm/boot/dts/overlays/tc358743-overlay.dts

## CM5-U3: C790 bridge initialization and incoming HDMI status

U2B passed on the CM5 Lite: I2C6 type 0x44570140, no abort, empty
FIFOs, CHIPID 0x0000 (revision 0), and verified restoration.

U3 generalizes the same validated transfer path to bounded register
transactions of up to 16 payload bytes, with a temporary controller
claim and restoration for each transaction. It uses the hardware
register settings and exact 256-byte 576p EDID data from the existing
C790 profile (michalsc/unicam.resource src/c790.c revision 8b990d857b95).
The existing one-lane RGB888 configuration is retained, not replaced
with a new PLL or two-lane policy. Both EDID checksums and all programmed
EDID bytes are verified before the final TX-buffer enable. Each
transaction must succeed, and TX enable must read back. The two
200 ms waits and one 20 ms wait are rounded conservatively to DOS ticks.
No Amiga task is forbidden during waits or output logging.

Build on the host:

    sh scripts/unicam/test_c790_i2c_probe.sh
    sh scripts/unicam/amiga/build_probe.sh

With the C790 attached and its HDMI input connected to the usual native
video source, copy the new tool to USB: and run on the Amiga:

    USB:C790Probe INIT > USB:CM5-U3-init.txt

The INIT option intentionally programs the bridge and leaves that
configuration active so the next capture stage can use it. It does NOT
configure the RP1 CSI receiver, DMA, HVS, display output, audio output,
kernel, or overlays. Normal RTG continues unchanged. A failure during
initialization may leave the bridge partially programmed: power-cycle
before retrying (also power-cycle the bridge if independently powered).
No recovery I2C writes are attempted after the first failed step.

After the source has settled, read its live status without bridge
configuration writes:

    USB:C790Probe STATUS > USB:CM5-U3-status.txt

INIT result=0 plus INIT PASS means the profile and EDID/TX readback
passed. LINK is independent: 5V, TMDS, RX PLL and sync, active dimensions,
interlace and measured frame interval. A 720x576 progressive ~50 Hz
candidate requires matching status flags before and after the timing
reads. Fields can be stale if lock is absent. Neither a bridge ID nor
a timing candidate is proof of successful CSI capture. The other
original C790Probe modes are unchanged.

INIT result codes: 0=OK, 1=chip-ID failure, 2=register write failed,
3=EDID write failed, 4=EDID or TX readback failed. Any I2C transaction
failure also logs the existing U2B transfer result and restore state.

No kernel recompilation is required. Target hardware and cross-compiler
validation are still required; host mocks exercise actual I2C command
packing, profile progression, failures and EDID verification.

Reference for the numeric bridge profile and EDID:
https://github.com/michalsc/unicam.resource/blob/8b990d857b95ce8fbd21369ece80e1afafb8976c/src/c790.c

Reference for measurement register masks:
https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/media/i2c/tc358743_regs.h

## CM5-U4A: incoming timing and receiver preflight

U3 passed on the CM5 Lite (78 steps, EDID readback and transmitter
enable verified). Two independent reports showed SYS_STATUS=0x8f,
CSI_STATUS=0x1244, active 800x601 progressive, interval 168 (0.1 ms).
The receiver reports a locked DVI-mode signal, not the requested
720x576p50 EDID mode. The reported active dimensions are not yet
verified against CSI packet geometry. Do not silently round the height
to 600 or assume a 576-line DMA buffer is safe.

U4A adds the total timing fields and CSI transmitter status and errors
to the existing status output. RXCHECK additionally validates the
published RP1 clock and CSI0 register windows and requires the CSI0
DT node to be disabled. It reads system and MIPI0 configuration clock
control/divider/selection first. If either clock is not confirmed
enabled, no receiver registers are read. If both are enabled, check
the CSI/DSI mux before reading the bounded CSI0 and DPHY register list.
The tool does not write those registers, clear interrupts, reset
hardware, change clocks, configure DMA or enable display output.
The I2C claim/read/restore procedure remains as in U3.

Host:
    sh scripts/unicam/test_c790_i2c_probe.sh
    sh scripts/unicam/amiga/build_probe.sh

Copy C790Probe to USB:. With the existing unicam overlay disabled,
run INIT if the bridge has lost its configuration since U3.
Then, with the original HDMI source/mode unchanged:

    USB:C790Probe RXCHECK > USB:CM5-U4A.txt

If the input source offers 720x576p50, an additional RXCHECK snapshot
in that mode is useful. Do not change the Pi's HDMI output mode for
this purpose. A clock/mux skip is an expected diagnostic result, not
a failed test. Neither a locked input nor a register snapshot proves
that the CSI receiver is functional or that a frame was captured.
No kernel rebuild is needed.

Host tests verify the read allowlist and skip paths; actual register
access and guest compilation still require target validation. Before
DMA capture, validate receiver clock and reset sequencing, lane speed,
packet geometry, DMA bus address translation, cache coherency and
buffer bounds.

Register references:
* https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/clk/clk-rp1.c
* https://github.com/raspberrypi/linux/tree/rpi-6.12.y/drivers/media/platform/raspberrypi/rp1_cfe
* https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/media/i2c/tc358743_regs.h

## CM5-U4B: temporary RP1 MIPI0 clock and CSI mux claim

U4A hardware logs confirmed locked DVI video in two source modes:
800x601 active / 1057x629 total / 16.7 ms in RTG Workbench,
720x577 / 929x598 / 19.6 ms on native PAL. The repeated extra
line may be a bridge timing counter convention; packet geometry
remains unverified. Both showed TXACT=1 and CSI_ERR=0.

The RP1 system clock is always enabled in hardware (clk-rp1.c);
its observed CTRL=2, DIV=1, SEL=4 selects PLL_SYS. U4A incorrectly
required an enable bit on this critical clock. U4B recognizes
the observed system clock state without writing it.

RXTRIAL also requires the CSI0 and overlapping DSI0 DT nodes to
be disabled, with their known register ranges. It temporarily
enables only MIPI0_CFG from the observed CTRL=0, DIV=1, SEL=1
(xosc, divide by one) state. It validates readback, checks that
the existing mux is 0 or 1 and interrupt enables are zero,
temporarily selects CSI if necessary, reads the receiver
snapshot, then restores mux and clock in that order. Task
switches are excluded during the bounded transaction, interrupts
remain enabled. No delays or DOS calls occur while forbidden.
No reset, DPHY test-port, receiver, DMA, IRQ, global clock or
display configuration is written. If mux restoration fails,
leave the clock on rather than disable it in an uncertain state.
Any restoration failure requires a power-cycle.

RXTRIAL result: 0=snapshot with nonzero non-all-ones DPHY
version and verified restoration, 1=initial clock precondition,
2=clock enable/readback, 3=mux rejected/readback, 4=interrupt
enable nonzero, 5=invalid or incomplete receiver snapshot,
6=restoration failure. None of these establishes CSI packet
reception. The values in the snapshot describe the temporarily
enabled state; clock_after describes the restored state.

Host:
    sh scripts/unicam/test_c790_i2c_probe.sh
    sh scripts/unicam/amiga/build_probe.sh

Keep legacy unicam disabled and do not use DSI. Copy the updated
C790Probe to USB:. Run INIT if the bridge has lost configuration.
Then on the Amiga:
    USB:C790Probe RXTRIAL > USB:CM5-U4B.txt

If it freezes, power-cycle and report the last visible message.
A valid version and restored=1 are the next milestone; the DPHY
has not yet been initialized. Host mocks verify the write allowlist,
clock and mux preconditions, failures and cleanup. Target compilation
and hardware behavior still need validation. No kernel rebuild.

## CM5-U4B.1: DSI0 register map correction

U4B rejected the hardware device-tree preflight before any MMIO access.
The CM5 Lite IO-board firmware DTB contains three 0x1000-byte DSI0
register windows at 0x40118000, 0x4011c000 and 0x40120000 (RP1 bus
address cells 0xc0). U4B mistakenly specified 0x100 for the first two
lengths. Correct those values, retaining exact register and disabled
status checks; do not bypass the DSI ownership guard. If preflight
still rejects the live DT, dump the relevant nodes and DSI aliases
without accessing MMIO. The default DT-only mode also lists those
aliases. The RXTRIAL transaction itself is unchanged.

Rebuild C790Probe (no kernel rebuild required) and repeat RXTRIAL:

    USB:C790Probe RXTRIAL > USB:CM5-U4B.1.txt

## CM5-U4B.2: preserve clock enable failure evidence

U4B.1 passed the live DT guards but returned RXTRIAL result=2,
clock_touched=1, mux_touched=0, restored=1. The previous report
only retained the initial and restored clock values; it did not
show the actual rejected enable readback. Record first and last
CTRL reads, bounded poll count, DIV and SEL before cleanup, and
the failing check (1=CTRL, 2=DIV/SEL). Also validate DIV and SEL
against the original values after clock restoration. The required
enable value and existing mux/receiver access guards are unchanged.
No new register writes are introduced.

Rebuild C790Probe and run:

    USB:C790Probe RXTRIAL > USB:CM5-U4B.2.txt

## CM5-U4B.3: accept hardware-observed clock enable readback

U4B.2 returned stable CTRL=0x10000800 after writing 0x800;
DIV=1, SEL=1, with CTRL=0 after restoration. Linux clk-rp1
checks bit 11 for clock enable. The additional bit 28 appears
with the enabled clock on this CM5, but its precise meaning
is not established here. Allow only bit 28 as an additional
readback bit, retaining the exact expected enable and source
configuration. Reject every other unexpected control bit;
require divider and selector both equal to 1. No change to
the clock writes, device-tree guards, mux or restoration.
Host mocks reproduce the hardware value, reject unrelated bits
and test the full transaction and restoration.

Rebuild C790Probe and run:

    USB:C790Probe RXTRIAL > USB:CM5-U4B.3.txt

Reference: https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/clk/clk-rp1.c

## CM5-U4C: one-shot D-PHY bring-up and packet observation

U4B.3 passed, with MIPI0 already muxed to CSI, clock restored,
DPHY VERSION=0x3132302a (v1.20), N_LANES=3, RESETN=0,
SHUTDOWNZ=0, RSTZ=0. CSI controller and IRQ masks were zero;
each channel CTRL=0x08020000 (DMA_EN bit 0 clear).

RXPHY is deliberately a one-shot, no-DMA experiment. It requires the
exact existing bridge PLL/lane profile, the observed idle clock
configuration, disabled CSI0/DSI0 DT nodes, existing CSI mux
selection, zero IRQ masks and exact inactive channel/PHY state.
It enables the MIPI0 configuration clock only; it does not change
the mux. Before releasing the D-PHY it mutes the TC358743,
disables its buffers, selects noncontinuous clock and requires
three spaced TXACT=0 observations. The nominal lane rate is
822 Mb/s assuming the 27 MHz bridge reference from the existing
profile (PLL PRD=9, FBD=274, FRS=0); physical clock rate remains
unmeasured. Use the 800–849 Mb/s D-PHY range (test code 0x44,
data 0x52), the existing RP1 reset/test-port sequence, one
data lane, and conservative DOS tick waits.

After reset release and readback, verify all DMA channels remain
inactive and all masks disabled; then request continuous clock,
unmute and enable bridge buffers. Take five samples spaced 5 DOS
ticks apart after one muted baseline. Read CSI discard status and
counts (including last DT/VC); do not clear them or program any
DMA addresses, channels or interrupt registers. A changed discard
counter with RGB888 DT=0x24 would be evidence of packet arrival,
not yet a complete video frame. Result=0 means sequence completed,
not necessarily successful packet reception.

At the end attempt to mute/disable the bridge again. Once the PHY
has been touched, deliberately leave its configuration and clock
on: the RP1 Linux driver warns that resetting the host mid-packet
may leave the interface stuck. No attempt is made to restore the
test-port configuration. Cold power-cycle after RXPHY before any
further C790 tests. If the experiment hangs, power-cycle.
Before any PHY write, an early failure attempts clock restoration;
if the bridge was touched, also require a cold boot.

Results: 0=sequence completed, 1=initial profile/clock mismatch,
2=clock or mux precondition, 3=receiver idle precondition,
4=initial mute failure (if cleanup succeeds), 5=PHY readback
or DMA/IRQ precondition, 6=stream start failure, 7=mute cleanup
failure, 8=clock restoration failed. Output clock_on means clock
enable was attempted and has not been confirmed restored.

Host:
    sh scripts/unicam/test_c790_i2c_probe.sh
    sh scripts/unicam/amiga/build_probe.sh

Keep legacy unicam and DSI disabled, close other applications,
copy C790Probe to USB:, and run from RTG Workbench:
    USB:C790Probe RXPHY > USB:CM5-U4C.txt

Do not run INIT first if the existing bridge setup is still active.
Transfer the log, then cold power-cycle before further tests.
Host regression checks the write allowlist, ordering, inactive
DMA guard and failure cases. Target compilation and actual
packet reception still require testing.

References:
* https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/media/platform/raspberrypi/rp1_cfe/dphy.c
* https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/media/platform/raspberrypi/rp1_cfe/csi2.c
* https://github.com/raspberrypi/linux/blob/rpi-6.12.y/drivers/media/i2c/tc358743.c

## CM5-U5A: isolated test buffer and DMA address audit

U4C hardware result=0, clock_on=1, phy_touched=1, muted=1.
DPHY RESETN/SHUTDOWN/RSTZ=1, LANES=0 (one lane). When muted,
RX=0x10000, STOP=0x10001 and CSI status=0. Streaming produced
RX=0x30000, STOP=0, STATUS=0x00800000 (unmatched packets).
The unmatched counter grew from zero to 185264 with last DT=0x24
(RGB888) and VC=0. Other discard counters remained zero.
This demonstrates CSI-2 packet reception, not image integrity or
actual packet geometry; do not infer the frame rate from that count.

Before programming a DMA address, reserve an isolated 8 MiB region
using the existing Emu68 unicam-mem reservation, **without** the
legacy /emu68/unicam node. The kernel's mmu_init reserves this below
1 GiB and removes it and a preceding 2 MiB guard hole from the guest
RAM description. boot maps it identity-wise with MMU_ATTR_UNCACHED.
The diagnostic overlay only requests memory; it enables no device.
Do not use the legacy unicam overlay simultaneously.

The BCM2712 support code configures PCIe2 RC_BAR2 for inbound
0x10_00000000 -> physical address zero; existing RP1 DMA drivers
use BCM2712_RP1_AXI_HOST_DRAM_BASE=0x1000000000. The previously
observed RP1 DT dma-ranges agrees, but live PCIe2 setup can differ
from this initialization path. Validate the live address conversion
and CSI address/length encoding before any DMA experiment.

DMAINFO inspects only the live DT: opt-in marker and resolved buffer
bounds, disjoint updated guest /memory ranges and guard hole, VC4/CMA
reservations, RP1 mapping and observed dma-ranges, and xHCI dma-hi.
It also reports the PCIe2 parent properties for review. A successful
report is only a candidate address, not proof of actual DMA routing.
No MMIO, buffer reads or writes nor DMA is performed.

Build from the repository root:
    sh scripts/unicam/test_c790_i2c_probe.sh
    sh scripts/unicam/amiga/build_probe.sh
    dtc -@ -I dts -O dtb -o build/unicam-tools/c790-dma-test.dtbo scripts/unicam/c790-dma-test.dts

Install only the diagnostic overlay in the boot partition overlays/
and C790Probe on USB:. Keep legacy unicam disabled and add:
    dtoverlay=c790-dma-test

Cold boot (mandatory after RXPHY). From RTG Workbench run:
    USB:C790Probe DMAINFO > USB:CM5-U5A.txt

INIT is unnecessary. Do not run RXPHY as part of this test.
Remove the diagnostic overlay and cold boot to release its memory.
The reservation and address are experimental and only for this branch;
no kernel changes, Paula changes or HVS changes are introduced.

## CM5-U5B: bounded RGB888 frame capture

U5A verified the 8 MiB reservation at physical 0x3b000000,
the guest RAM ending at 0x3ae00000 (exclusive), and the 2 MiB lower
guard hole. CMA begins at 0x3ba00000 and VC4 at 0x3c000000.
The RP1 and PCIe2 DT ranges match the 0x10_00000000 inbound bus
offset. This stage also validates the live RC_BAR2 window,
UBUS remap, link status and MISC_CTRL size field against Emu68's
BCM2712 initialization before permitting any RAM or CSI writes.
If the firmware supplied different register values, stop and report
rather than guessing or changing the PCIe configuration.

CAPTURE requires the U5A overlay and the cold U4C receiver preconditions.
The legacy bridge profile must be initialized and the measured input
must be stable progressive 800x600/601 or 720x576/577. Other modes
are rejected. Fill and verify the isolated reservation with a sentinel.
Use the middle 2 MiB region at base+1 MiB and leave all other bytes
as guards. With the bridge muted and PHY configured by the established
U4C sequence, program CSI0 channel 0 for RGB888, VC0, normal DMA mode,
PACK_LINE, EOP_IS_EOL and no AUTO_ARM. Stride and length are in 16-byte
units. The 64-bit RP1 address is shifted by four and ADDR0 is written
last, latching the buffer. No HVS, interrupt routing or other channels
are configured. Channel status enables allow polling FS and FE_ACK.

Poll for FE_ACK or fatal overflow/length status for up to 30 DOS ticks.
Mute and stop the channel even on a failed or timed-out capture.
Latch FORCE twice using the same reserved target, not address zero.
Leave PHY and clock on as in U4C; cold power-cycle before repeating.
Check the entire reservation only after mute and DMA_EN clear.
Only if completed with FE_ACK, changed payload and intact guards,
write the 2 MiB raw capture to USB:. This first test does not assert
that the image has the expected geometry or channel ordering.
The frame stride, status, programmed descriptors and buffer evidence
are printed in the log. The output includes sentinel padding.

The capture uses the documented register behavior of Raspberry Pi's
Linux rp1_cfe/csi2.c (rpi-6.12.y), with an independent one-shot
implementation. Host regressions cover the bounded descriptor, no
auto-arm, timeout/error path, stop latch, address window validation,
and hook cleanup ordering. Hardware validation remains necessary.

From a cold boot with c790-dma-test.dtbo still enabled:
    USB:C790Probe INIT > USB:CM5-U5B-init.txt
    USB:C790Probe CAPTURE > USB:CM5-U5B.txt

If bridge init fails, stop and send the logs. Send CM5-U5B.txt and,
if generated, CM5-U5B.raw. Do not retry CAPTURE without a cold boot.

## CM5-U5B.1: verify disabled DMA descriptor latch

U5B hardware confirmed exact live PCIe2 BAR2 high/low=0x10/0x15,
UBUS remap=0/1, link up and MISC_CTRL size field=21. Input 800x601
progressive, stride=2400. PHY release and bridge mute passed.
Length, stride and frame size read back correctly but ADDR1=0
before ADDR0 was written (expected 1). The test refused to arm DMA
and did not export a file.

The RP1 CSI2 reference driver writes ADDR1 before ADDR0, which
triggers double buffering. The preliminary readback may expose
the old latched value rather than the staged register; this is a
hypothesis, not a confirmed hardware property yet.
Latch the exact in-reservation address with CH_CTRL=0 and the
bridge muted. Wait two ticks and verify disabled CTRL, both address
words, length and stride. If the upper bits remain zero or any
field disagrees, do not enable DMA. Otherwise stage the identical
descriptor, enable channel 0 and latch it again, verifying CTRL
and both address words before releasing the bridge. Log pre-latch,
disabled-latch and active readback; keep the existing timeout,
guard checks and mute/FORCE cleanup. Mark an active arm attempt
before writing CTRL, so even a failed active readback triggers
the stop latch using the already verified destination.

Host regression reproduces the initial zero and a correct upper
value only after the ADDR0 latch, as well as a persistent zero
which must never arm DMA. No PCIe remap or alternate address is
attempted. The U5A overlay and existing kernel remain unchanged.

From a cold boot on RTG Workbench:
    USB:C790Probe INIT > USB:CM5-U5B.1-init.txt
    USB:C790Probe CAPTURE > USB:CM5-U5B.1.txt

The raw output, if validated, is USB:CM5-U5B.1.raw.

## CM5-U5B.2: inspect active descriptor with source muted

U5B.1 reported IDLE_LATCH=1, CTRL=0, ADDR=0:0 with the correct
length and stride. No DMA was armed. Both address registers may expose
live state rather than the staged descriptor, or the latch may depend
on the channel enable bit. Neither explanation is confirmed.
The upstream Linux driver does not gate streaming on address readback.

For the exact both-zero case only, re-verify the bridge mute, then
require two consecutive receiver snapshots with RX=0x10000,
STOP=0x10001 and no channel status or discard activity (the U4C
cold-muted signature). Arm the same bounded descriptor, with the
source still muted, wait one tick, read back CTRL and both address
words, and repeat the quiet check. Only allow the bridge to stream
if that active descriptor is exactly correct. A partial/nonzero
idle mismatch, unexpected controller state, mute failure, unexpected
packet evidence or any active mismatch aborts. The FORCE cleanup
runs after every arm attempt. No additional PCIe mapping, alternate
target, auto-arm or HVS changes. The test deliberately permits DMA_EN
during the muted diagnostic; source quiescence is not hardware DMA
isolation. If active readback is still zero, do not release the source
or inspect/export the buffer and investigate register semantics
before attempting further capture.

Host tests cover exact zero until active latch, persistent zero,
partial mismatch, quiet gate failures, bridge mute failure, active
mismatch and stop cleanup. Hardware validation is still required.

From a cold boot on RTG Workbench:
    USB:C790Probe INIT > USB:CM5-U5B.2-init.txt
    USB:C790Probe CAPTURE > USB:CM5-U5B.2.txt

The raw output, if validated, is USB:CM5-U5B.2.raw.

## CM5-U5B.3: case-insensitive diagnostic commands

U5B.2 hardware reported exact active CTRL=0x2000b201 but both
active address words remained zero. All three muted receiver snapshots
matched the expected quiet signature; shutdown succeeded and no
stream was released or raw file written. The active-address gate is
retained pending further evidence about RP1 register semantics.

All C790Probe command names now accept upper, lower or mixed ASCII
case, with exact full-token matching. Extra arguments, prefixes and
unknown commands are still rejected. Device-tree strings remain
case-sensitive. No capture, address validation or ownership changes.
The CLI-only update does not require rerunning DMA hardware tests.

## CM5-U5C: PCIe inbound-window inventory

U5B.2 observed zero in both idle and active DMA address readback
under the muted test conditions. Do not
remove the existing active-address gate. Instead investigate hardware
containment for a future isolated capture boot. The normal RC_BAR2
covers 64 GiB and cannot be narrowed while RP1 USB and other clients
are running normally.

DMAAUDIT uses the same validated DT layout as DMAINFO, then reads
the PCIe2 status, revision, MISC/UBUS control and all ten RC inbound
window configuration/remap pairs twice. Size decoding follows the
BCM2712 Linux pcie-brcmstb implementation. The raw fields remain
authoritative; a configured size does not alone establish a reachable
target. A stable report is not DMA authorization or proof of isolation.
No MMIO writes, source init, reserved-buffer access, CSI clock or DMA:

    USB:C790Probe dmaaudit > USB:CM5-U5C.txt

Keep c790-dma-test enabled. No kernel changes or reboot required for
this read-only command on a normal boot. Do not run CAPTURE again
until the address-validation problem is resolved. Host checks verify
the register allowlist, size encoding, snapshot comparison and CLI.
Reference: https://lists.infradead.org/pipermail/linux-arm-kernel/2024-June/938445.html

## CM5-U5D: boot-only PCIe aperture programming rehearsal

U5C found the reserved capture region at 0x3b000000 (8 MiB), with
BAR1 mapping the MSI target and BAR2 mapping 64 GiB of host memory;
BAR3 through BAR10 were disabled. PiStorm's RP1 DMA interrupt mirror
also uses host memory, so do not narrow the aperture from Workbench.

The optional c790-isolation-test overlay requests a bounded BAR2
programming/readback rehearsal on CPU0 immediately after PCIe2 init,
before the RP1 PIO firmware client, secondary cores and guest start.
It also requires c790-dma-test, the exact audited buffer and window
layout, a valid RP1 chip/link and PCIe capability, idle RP1 DMAC
channels and no reported endpoint transactions pending. The endpoint
PCI command bus-master bit is cleared and verified before programming;
the test waits for the bounded quiet check and a 1 ms settling delay.
BAR1 is preserved. BAR2 is temporarily narrowed to the 8 MiB region
(PCIe 0x10_3b000000 -> physical 0x3b000000), read back and restored.
The endpoint command is restored only after the original window has
been verified. A failed restore stops boot rather than continuing
with a potentially broken mapping. There is no CSI or DMA operation,
no buffer access and no change to the CAPTURE address gate.

Build the kernel and compile the two development overlays separately
with dtc. Use both overlays, without legacy unicam, on a cold boot:

    dtoverlay=c790-dma-test
    dtoverlay=c790-isolation-test

After Workbench starts, using the updated tool:

    USB:C790Probe DMAAUDIT > USB:CM5-U5D.txt

The c790-isolation-result property contains 22 native big-endian
32-bit cells: version, result, base, original command, disabled command,
restored command, original DMAC_CHEN; then three five-word snapshots
(original, narrowed, restored), each LO/HI/REMAP_LO/REMAP_HI/MISC.
Result 0 means matching readback and successful restoration; 1 = unmet
precondition, 2 = bus-master disable readback mismatch, 3 = quiet
timeout, 4 = aperture readback mismatch (restored), 5 = fatal restore
failure (boot stops). Snapshots not reached remain zero.
This rehearsal does not prove that the PCIe fabric actually rejects
out-of-window requests or that all posted transactions drained.

Do not run INIT or CAPTURE for this test. If boot fails, power off,
remove the isolation overlay, restore the known-good kernel if needed
and cold boot. Remove the isolation overlay after the test in any
case. Host tests use a register model; kernel compilation and physical
readback must be validated on the target. No isolated streaming is
authorized by a successful rehearsal alone.

## CM5-U5E: bounded in-window DMA path test

U5D hardware verified result=0, endpoint command 0x0146 -> 0x0142
-> 0x0146, no enabled DMAC channels, a narrowed BAR2 of
0x10:3b000008 / remap 0:3b000001 and exact restoration of the original
64 GiB mapping and MISC value. This proves register programming and
readback, not DMA acceptance/rejection by the interconnect.

With a third explicit overlay, c790-dma-path-test, the U5D boot-only
rehearsal now optionally executes one 32-bit memory-to-memory transfer
on RP1 DW-AXI-DMAC channel 1 while BAR2 is narrowed. It is not a CSI
test and deliberately does not attempt an out-of-window access.
The positive transfer requires the exact U5D memory layout and no
PPC overlay, disabled endpoint bus mastering, no active DMAC channel
or pending status on the selected channel, and the exact narrower
aperture. The existing BCM2712 uncached 1 GiB alias addresses a single
4 KiB scratch page at 0x3b100000 within the dedicated reservation.
The whole page is initialized and verified before programming DMA.
Source 0x10:3b100100 holds 0x13579bdf; destination 0x10:3b100200
starts with 0xa55ac33c. All remaining words hold the same sentinel.
The descriptor uses one 32-bit beat, no linked list or reload, and
must read back exactly before the endpoint bus-master bit is enabled.
No channel interrupt is routed; completion/error is polled (10 ms
maximum software wait) using the existing DW-AXI-DMAC register layout.
All 1024 words are checked after successful completion.

The test disables the channel, disables endpoint bus mastering and
requires a bounded idle check before restoring the original inactive
descriptor, interrupt masks and controller configuration. The outer
U5D sequence then restores the original window and PCI command.
A DMA timeout/error or unconfirmed cleanup halts before aperture
expansion; a cold power cycle and disabling the test overlay are
required. A hardware MMIO stall could also stop progress. There is
no claim of universal DMA containment yet.

From a cold boot with original U5D test layout and no legacy Unicam,
Paula or PPC enabled, use all three overlays:

    dtoverlay=c790-dma-test
    dtoverlay=c790-isolation-test
    dtoverlay=c790-dma-path-test

After Workbench starts, use the rebuilt C790Probe:

    USB:C790Probe DMAAUDIT > USB:CM5-U5E.txt

The c790-dma-path-result property has 22 32-bit cells. Version is 1.
Result codes: 0 pass, 1 not run/precondition, 2 busy, 3 descriptor
readback rejected, 4 BME enable rejected, 5 completion timeout,
6 DMA error, 7 scratch data mismatch, 8 cleanup failure.
The remaining cells are labelled by DMAAUDIT. On pass expect
data=13579bdf, guard_errors=0, CHEN after zero, command-after=0142
(BME still disabled at this point), U5D result=0 and final BAR2 and
endpoint restored. A fatal failure may prevent any guest log export.

Do not run INIT or CAPTURE. Remove both isolation and DMA path test
overlays after testing. If boot hangs, power off, comment out the test
overlays and restore the previous working kernel before booting.
The existing CAPTURE address gate remains unchanged. This test does
not prove rejection of writes outside the window, nor validate
the RP1 CSI descriptor's actual destination.

Host model tests cover a single transfer and readback, scratch
sentinels, rejected descriptors, busy channel status, timeout and
error with no aperture expansion, and U5D's existing rollback tests.
Target compilation and hardware validation remain required.
Register semantics cross-check: Linux drivers/dma/dw-axi-dmac/dw-axi-dmac.h
(https://github.com/torvalds/linux/blob/master/drivers/dma/dw-axi-dmac/dw-axi-dmac.h)
and Emu68's existing BCM2712 RP1 DMAC helpers.

### CM5-U5E.1: accept the observed upper memory range

The U5E guest log confirmed isolation restoration, but both DMA path
properties were absent: the third overlay was not active. The log also
showed an upper guest bank of 0x36600000 bytes instead of 0x32600000.
Accept exactly these two upper-bank lengths, with every other memory
cell unchanged. The reserved DMA region, VC and CMA ranges, PPC exclusion,
PCIe/DMAC checks and fatal cleanup requirements remain unchanged.
DMAAUDIT now explicitly reports when the DMA path test was not requested
or a valid result is unavailable. Successful DMAINFO and isolation
results alone do not qualify the DMA path.

Reinstall the kernel, probe and c790-dma-path-test.dtbo, verify all three
test overlays are loaded in the active config.txt section and cold boot
with the U5E precautions. Collect USB:CM5-U5E.1.txt using DMAAUDIT.

### CM5-U5E.2: boot-time layout rejection evidence

U5E.1 still returned NOT_RUN with zero source and destination, despite
the guest-visible layout matching the expected bounds. Capture the
actual property lengths and values at the boot-time gate rather than
assuming the guest view or kernel revision. The separate 19-cell
c790-dma-path-layout property contains version (1), failure mask,
memory/VC/CMA property byte lengths, PPC property presence and runtime
flag, then eight memory, two VC and two CMA cells. Missing properties
have length 0xffffffff. A mask of 0xffffffff means the gate was not
reached; 0 means pass; bits 0/1/2/3 identify memory/VC/CMA/PPC
rejection respectively. No memory or isolation checks are relaxed;
the runtime PPC flag is also checked defensively. The original
22-cell DMA path result ABI is unchanged. With all existing U5E
precautions and overlays unchanged, rebuild and install both kernel
and C790Probe, cold boot and export USB:CM5-U5E.2.txt via DMAAUDIT.
An absent layout property means the new kernel evidence is unavailable,
not that the memory test passed.

### CM5-U5E.3: validate at the correct boot phase

U5E.2 hardware reports failure mask 1, with all other gates passed,
PPC property and runtime flag both clear. Its early upper memory bank
is 0x42000000 + 0x39600000 (918 MiB); the guest-visible bank is
0x42000000 + 0x36600000 (870 MiB). The difference is exactly
0x03000000 = 48 MiB, corresponding to KERNEL_RSRVD_PAGES (24)
times 2 MiB. In the RC4 upstream startup sequence, platform_init
and the DMA test precede the kernel reservation and subsequent
device-tree memory update. Earlier stages used late guest memory
lengths for an early boot test.

Validate only the measured early layout, not either late layout.
All lower memory cells, reservations, PPC exclusion, narrowed
aperture, idle and endpoint bus-master checks remain unchanged.
The boot layout and DMA result properties retain their existing
formats. Rebuild/install kernel and C790Probe and cold boot under
the existing U5E precautions. Collect USB:CM5-U5E.3.txt using
DMAAUDIT. On a completed successful test expect layout mask 0,
DMA result 0, observed 0x13579bdf, no guard errors and exact
isolation restoration. This is still only a single in-window DMA
test, not authorization for CSI streaming or out-of-window DMA.

### CM5-U5E.4: descriptor pre-arm evidence

U5E.3 hardware passed the early memory gate (mask 0) and returned
DMA result 3, with source/destination and the nine reported descriptor
words matching. The destination remained at 0xa55ac33c, controller
channel bits were zero, and BAR2 and PCI command were restored exactly.
The exact failed test is not identifiable from those nine words alone.

Keep the existing exact readback and idle/aperture checks. Record all 16
descriptor and interrupt-mask register values (saved, intended and actual),
a mismatch bitset, and the last pre-arm stage. The separate 53-cell
c790-dma-path-prearm property (version 1) has five header cells:
version, stage, mismatch, controller CFG readback, BME command readback;
then 16 saved, 16 intended, 16 actual values. Stages 0 through 8 are
not reached, controller CFG, register verification, pre-BME idle,
pre-BME window, BME command, post-BME idle, post-BME window, armed.
The original layout and DMA result properties are unchanged.
DMAAUDIT decodes all values and labels mismatches; no relaxed comparisons
or extra descriptor writes are introduced. A mismatch still prevents
bus mastering and DMA launch. Existing cleanup and fatal containment
remain in force.

Reinstall both kernel and C790Probe. Keep existing U5E prerequisites
and overlays; cold boot and export USB:CM5-U5E.4.txt via DMAAUDIT.
Do not use INIT or CAPTURE. If boot stalls, power off and remove the
isolation and DMA path overlays before restoring the known-good kernel.

### CM5-U5E.5: RP1 interrupt register access and restoration

U5E.4 passed the layout and isolation gates. All twelve descriptor
words matched, but the four interrupt-enable slots differed (mask
0x0000f000). The lower status-enable and signal-enable words both
read back with extra bits 0x07c08004 (bits 2, 15, 22 through 26).
These are undefined in the DesignWare AXI DMAC interrupt definitions.
The upper words read as all ones; the interrupt registers are
accessed as 32-bit registers in the Linux driver.

Do not access the interrupt register upper words. Sample the real
channel state after enabling the controller and confirming that
it is idle with no defined interrupt pending. Preserve the observed
reserved bits in the raw readback expectation, and write only
defined interrupt bits. Restore and verify the saved channel
registers before restoring the original controller enable state.
All twelve descriptor words still require exact readback, and
defined interrupt bits must match exactly. Repeat the controller
and pending interrupt checks before and after enabling bus mastering.
Keep the original aperture, single-word transfer, guard checks and
fatal containment unchanged.

The 53-cell pre-arm property is version 2; indices 13 and 15 are
unused and the updated probe labels them as not accessed. Older
version 1 reports remain readable. The layout and transfer properties
are unchanged. Reinstall both kernel and C790Probe, cold boot using
the same three overlays and U5E prerequisites, and export
USB:CM5-U5E.5.txt via DMAAUDIT. Do not use INIT or CAPTURE.

## CM5-U5F: early boot bridge and receiver preflight

U5E.5 hardware passed: all 14 implemented register words matched,
pre-arm stage 8, DMA interrupt 2, destination 0x13579bdf, no scratch
guard changes, stopped channel, and exact PCIe window restoration.
The saved IRQ mask registers still read all ones even when enabled;
the successful test establishes only the tested programmed/readback
and restoration behavior, not the reason for the original values.

Before a CSI capture can run in the narrowed aperture, qualify the
existing I2C and CSI clock routines at the earlier boot phase (before
the RP1 PIO firmware client and before secondary cores or AmigaOS).
The new c790-boot-preflight overlay requires all three U5E overlays.
After the one-word path test succeeds and bus mastering is disabled,
validate the exact DT register ranges and disabled CSI0/DSI0 nodes.
Use the same hardware-tested I2C chip-ID routine (no bridge register
configuration) and temporary MIPI0 clock/mux trial as the guest tools.
The RP1 register offsets are translated to the existing kernel BAR1
mapping, not the guest MMIO alias. Require the previous cold receiver
signature, including all four channels inactive and no IRQ enabled.
Check the narrow aperture, command and quiet state before/after;
a restoration failure halts before reopening the aperture.
No CSI DMA, stream enable, EDID or HVS programming is introduced.
The old CAPTURE address gate remains unchanged.

DMAAUDIT prints a separate 29-cell c790-boot-preflight-result property.
Version 1; result 0=pass, 1=not run, 2=DT mismatch, 3=clock mismatch,
4=bridge ID/transaction failure, 5=CSI signature/trial mismatch,
6=restoration failure (fatal), 7=isolation precondition failure
(fatal). The hardware-verified idle mux value is 1. Expected command
before/after is 0x142, both restore flags 1, PHY version 0x3132302a,
clock after 0, IRQ enable 0, all four channel values 0x08020000.
A successful preflight is not address-latch validation or permission
to relax the CSI DMA gate.

Compile the fourth overlay separately with dtc and add
    dtoverlay=c790-boot-preflight
alongside the three U5E overlays. Keep legacy Unicam, Paula and PPC
disabled. Rebuild/install both kernel and C790Probe, cold boot, and
export USB:CM5-U5F.txt via DMAAUDIT. Do not use INIT or CAPTURE.
If boot stalls, power off and remove all isolation/path/preflight
overlays before reverting to the known-good kernel. Remove those
overlays again after the test. Host tests use register models;
cross compilation and hardware validation remain required.

## CM5-U6A: muted boot-time CSI address latch

U5F hardware passed the early boot gates, with bridge ID 0, I2C
transaction/restoration success, clock active 0x10000800 and restored
to zero, PHY 0x3132302a, all channels 0x08020000 and no IRQ enabled.
The preceding isolated one-word DMA path again completed successfully.

Before allowing a frame transfer, repeat the U5B.2 descriptor latch
in the isolated early boot environment. Require all four previous
test overlays and a successful same-boot U5F result. Reuse the U3
bridge initialization and U4C receiver sequence, with kernel timer
delays replacing DOS ticks. The initial bridge profile is programmed
while receiver DMA is inactive and endpoint bus mastering is off.
Once the receiver is ready, mute the bridge and verify two quiet
snapshots before attempting the same 800x601 test descriptor at
host 0x3b100000 / RP1 0x10_3b100000. Input timing is observed but not
used for this diagnostic: the Amiga may not yet be supplying video.

The address is staged/latching exactly as in the earlier guest test.
Even if the active readback is exact, the hook always refuses to
execute the subsequent transmitter-start sequence. Stop the channel
with FORCE and the same address latch twice. Confirm mute, idle
receiver, all DMA_EN bits off and the unchanged narrow aperture and
disabled command before restoring the PCIe mapping. No additional DMA
transfer or buffer access is attempted. As in U4C, leave the receiver
clock enabled after touching the PHY rather than resetting it.
Fatal restoration or I2C ownership failure halts boot; power off and
remove the experimental isolation, path, preflight and latch overlays
before restoring the working kernel. Do not retry without a cold boot.

The 54-cell c790-boot-latch-result property version 1 reports
result 0=exact active address, 1=not run, 2=bridge/timing access
failure, 3=address/quiet gate rejection after arm, 4=PHY/prepare
precondition failure, 5=cleanup failure (fatal), 6=isolation failure
(fatal). PHY result 9 is intentional: the prepare hook always stops
before transmitter restart. Expected encoded address=1:03b10000.
A repeat of both-zero address readback is useful diagnostic evidence,
but does not prove that the registers are write-only. No relaxation
of the existing guest CAPTURE gate.

Compile the fifth overlay separately and load it with the four U5F
overlays:
    dtoverlay=c790-boot-latch
Rebuild/install kernel and C790Probe. Keep legacy Unicam, Paula and PPC
disabled. Cold boot and export USB:CM5-U6A.txt via DMAAUDIT.
Do not run INIT or CAPTURE. No raw image is expected for this test.
Host tests exercise the shared bridge and PHY routines and the
muted latch hook; target compilation and hardware validation remain.

## CM5-U6B: qualify the narrowed aperture with a reserved sentinel

U6A hardware reproduced both-zero CSI ADDR0/ADDR1 after the idle and
muted-active latches, with exact CTRL/geometry, successful forced stop,
and full aperture restoration. The initial HDMI input was 720x577
progressive. In an RP1 CSI troubleshooting discussion, a zero ADDRESS0
readback was explained as no memory writes having occurred yet:
https://forums.raspberrypi.com/viewtopic.php?p=2385482
Linux's RP1 CFE driver also writes ADDR0 last without comparing an
immediate address readback. This is evidence against interpreting a
zero as proof of a failed latch, but not a full register specification.

Before testing actual CSI payload DMA, qualify a negative PCIe
window case without touching any non-reserved RAM intentionally.
After the original U5E one-word transfer, disable endpoint bus
mastering and reduce BAR2 from 8 MiB to 4 MiB (size encoding 7).
Keep the same bus-to-RAM offset. Run the existing positive one-word
test again under the smaller aperture. Only on success, try one
32-bit transfer from 0x10_3b100100 to 0x10_3b500200. Both CPU
scratch pages are within the original verified 8 MiB reservation;
the second is outside only the reduced 4 MiB PCIe window.
Verify both whole pages. All CSI, I2C, HVS and bridge activity is
excluded from this test. Never expand the window after an uncertain
completion, timeout, descriptor-restoration failure or DMA error.
This is experimental: an unsupported posted write could cause a
PCIe error or hang requiring a cold power cycle. A successful
negative result demonstrates this tested address only, not a
general IOMMU guarantee or the CSI register semantics.

Load only the three U5E overlays and c790-aperture-negative; remove
c790-boot-preflight and c790-boot-latch. The latter two are mutually
exclusive with this test. Keep Paula, PPC and legacy Unicam off.
Install the rebuilt kernel and C790Probe. Cold boot and run
    C790Probe DMAAUDIT > USB:CM5-U6B.txt
No INIT, CAPTURE or raw image. The report uses the same 22-cell
layout as the positive test. Negative result 9 means the second
transfer completed but the excluded destination/guards remained
unchanged (0xa55ac33c); result 10 means at least one unexpected
memory modification. If the reduced-window positive control fails,
its result and in-window destination are reported instead. A DMA
error or timeout is fatal even if the excluded destination might
have been protected: do not reopen the aperture on uncertainty.
If boot stalls, power off, remove the experimental overlays and
restore the known-good kernel. Do not retry automatically.
Host-model tests cover the drop, acceptance/breach, timeout and
error cases; target compilation and hardware validation remain.

## CM5-U6C: isolated boot frame capture

U6B hardware passed: result 9, excluded destination 0xa55ac33c
unchanged, zero guard errors, completion IRQ 2, CHEN=0, disabled
command 0x142 and original PCIe windows restored. The narrowed
window blocked the tested posted write despite the DMA completion.

U6C explicitly requires c790-dma-test, c790-isolation-test,
c790-dma-path-test, c790-boot-preflight, c790-aperture-negative
and c790-boot-frame. Do NOT load c790-boot-latch. The original boot
layout, PCIe/DT/ownership and preflight checks run before the positive
and negative controls in the 4 MiB aperture. The new capture never
starts unless the negative result is 9 on this same boot.

Only the boot-only hook accepts both-zero idle and active address
readback, with the original validated register order, exact active
control, length/stride, geometry, and all three muted samples.
A nonzero mismatch or a failed quiet check is still rejected.
The ordinary guest CAPTURE command retains its previous strict gate.
Recheck input lock/geometry twice; only supported progressive input
is accepted (720x576/577 or 800x600/601). Fill and verify the entire
8 MiB reservation with the sentinel before the DMA arm. Only enable
endpoint bus mastering with the validated 4 MiB window, all other
CSI channels disabled, source still muted, and one non-AUTO_ARM
descriptor at 0x10_3b100000 with length 2 MiB. No HVS writes.
The hardware address readback remains an uncertainty; the negative
test demonstrates only the tested address, not global IOMMU isolation.

Poll for frame-end acknowledgement for at most 30 ticks. Mute, force
stop, disable endpoint bus mastering, check quiescence and inactive
channels, then scan the whole original reservation. A mismatch in
guard memory, incomplete changed buffer, uncertain stop or uncertain
restoration is fatal: keep the narrowed window and stop boot rather
than re-enable other RP1 clients. A clean no-data result can be
reported as a failed capture. No automatic retry.

The 33-cell boot-frame result reports geometry, timing, BME, status,
stop, changed words, guard errors, and FNV-1a hash of the 2 MiB
region. DMAAUDIT is read-only. BOOTFRAME has no device writes and
exports only a successful boot result with the correct same-boot
negative test and restored aperture, valid layout and matching
buffer checksum. It writes USB:CM5-U6C.raw; no guest INIT or CAPTURE.

Cold boot once and run:
    USB:C790Probe DMAAUDIT > USB:CM5-U6C.txt
    USB:C790Probe BOOTFRAME
If the second command reports no validated frame, no raw file is
expected. If boot stalls, power off and remove all six experimental
overlays before reverting to the known-good kernel. This remains an
experimental boot-only diagnostic, not continuous video capture.

## CM5-U7A: bounded second frame observation

U6C recorded a recognisable RGB888 Kickstart image with exactly 256
changed rows (552960 bytes) of the reported 720x577 input. Its checksum
matched and the aperture/guard checks passed. This proves pixel transfer,
not complete-frame capture. A missing top portion of the first frame
has also been reported with the TC358743 in raspberrypi/linux issue 4058.

Keep the six U6C overlays and cold-boot-only authorization unchanged.
Use two disjoint 0x170000-byte slots at reservation offsets 0x100000 and
0x280000, both within the same tested 4 MiB PCIe aperture, with 64 KiB guard gaps between and after them. The first
descriptor uses the previous muted-arm checks; after its completion,
clear its channel events and submit exactly one second descriptor while
the source remains active. Require the exact existing aperture, BME
state, quiet PCIe/DMAC gate, active channel state, disabled IRQs and
other channels, bounded length/stride, and exact or both-zero address
readback under the same isolated conditions. No AUTO_ARM, no guest
DMA, no HVS access. Always mute, stop and disable BME before scanning.
Do not retry after failure. The original guest CAPTURE path is unchanged.

The version 2 result records the first completion and both independent
checksums, changed-word totals, counts of rows containing changed words,
and writes beyond the reported image geometry. Counts of touched rows
are evidence, not proof of an intact scanline. A guard or tail breach
fails closed. BOOTFRAME exports the second slot only after all existing
isolation and final hash checks. It is still a diagnostic export even
if the second frame is incomplete. Use the rebuilt C790Probe:

    USB:C790Probe DMAAUDIT > USB:CM5-U7A.txt
    USB:C790Probe BOOTFRAME

Expect USB:CM5-U7A.raw (1507328 bytes) only if the second descriptor
completes and passes the evidence gates. Return the log and raw file.
Keep the known-good kernel available and remove all six overlays if a
cold boot stalls. Target and hardware validation remain required.

## CM5-U7A.1: completed-frame DMA pointer readback

U7A hardware acquired 176 rows of 720 RGB888 pixels (380160 bytes),
with a first FE_ACK, zero changed words in slot 2, and no guard or
tail writes. The second latch was attempted but its immediate address
readback was 0x00000001:03b15ccf, not the requested slot 2 base
0x00000001:03b28000. The former is exactly the final 16-byte block
of the completed first frame: 0x03b10000 + 176*2160/16 - 1.
CH_DEBUG was 0x000100b0. This supports, but does not prove, active
write-pointer semantics while the pending descriptor is latched.

Version 3 of the boot result records the pointer before the second
latch, length/stride readback after it, and the address match kind
(0 rejected, 1 exact new base, 2 previously qualified both-zero,
3 unchanged exact completed-first-frame pointer). Kind 3 is limited
to the observed debug high half and a nonzero bounded line count
whose exact computed end address matches both samples. No arbitrary
in-range address, shortened length, changed stride or control is
accepted. All original aperture, BME, stale-ACK and cleanup checks
remain. The extra match class only permits a bounded wait; fresh
completion, independent slot 2 changes, matching first row count
for kind 3, clean tails/guards and export hash are still required.
Do not infer a complete frame from ACK or touched rows alone.

No overlay changes; cold boot with the same six U7A overlays. Rebuild
the Amiga tool as well (banner CM5-U7A.1) and use:

    USB:C790Probe DMAAUDIT > USB:CM5-U7A.1.txt
    USB:C790Probe BOOTFRAME

BOOTFRAME exports USB:CM5-U7A.1.raw on a validated completion only.
The host tests reproduce the exact U7A pointer, reject mismatches,
and test stale ACK/timeout and ordinary export guards. Target build
and hardware verification are still required.

## CM5-U7B: bounded four-frame buffer reuse

U7A.1 hardware completed two 720x577 frames (each 1246320 bytes,
311580 changed words, FNV-1a 0x5be54ebd, no tail or guard changes).
The second buffer exported a complete RGB888 Kickstart image. DEBUG
advanced from 0x00010241 to 0x00020482, consistent with a frame
counter and cumulative line counter.

Keep the six U7A overlays. The first two descriptors follow U7A.1
unchanged. After their fresh completions, require PCIe/DMAC idle,
disable endpoint BME, verify that it is disabled, then scan both
slots and every guard. Reuse slot 1 and then slot 2 exactly once
more, each time clearing the destination to the original sentinel
with BME disabled and verifying the entire fill. The opposite slot
must remain byte-hash and coverage consistent. Reenable BME only
within the same verified narrow aperture, clear stale ACK and latch
one bounded descriptor. Require the previous exact end pointer
before queueing; after queueing only that pointer or the new exact
base is accepted. Require fresh ACK, bounded DEBUG deltas and complete
coverage for frames 2 through 4. A partial first frame remains valid.
No AUTO_ARM, no guest DMA, no HVS operations, no timing claims:
the expensive scans deliberately allow video frames to be skipped.

Version 4 of the boot report contains four independent records and
a completion/attempt/stage/fault summary. After muted stop and BME
disable, both final slots must match the last two validated hashes
and guard checks. BOOTFRAME exports the final slot 2 only on success
to USB:CM5-U7B.raw. Rebuild the guest probe, cold boot, and run:

    C:C790Probe DMAAUDIT > USB:CM5-U7B.txt
    C:C790Probe BOOTFRAME

Host tests model four distinct frames including a partial first one,
verify CPU slot refill only with BME off, and exercise a third-frame
timeout and a guard breach. Target and hardware testing are pending.

## CM5-U7C: bounded rapid manual frame capture

U7B hardware confirmed four captures on the CM5 Lite: 345 lines
during stream startup, then three complete 720x577 frames. Both
slots were reused successfully; all guards and tails remained
unchanged. The exported final slot was byte-identical to U7A.1.

Retain the complete four-frame preflight. With BME disabled,
clear and verify both slots once. Then manually arm at most 60
additional descriptors, alternating the two fixed slots inside the
same verified aperture. Keep BME enabled between these descriptors
but never use AUTO_ARM. No CPU buffer reads or writes are allowed
during the rapid run. Each descriptor requires fresh FE_ACK, an
exact complete-frame DEBUG increment, an exact terminal pointer,
idle PCIe/DMAC, unchanged aperture, disabled unrelated channels
and interrupts, and the original length/stride/control checks.
Poll at 100 microsecond intervals, at most 1000 times per frame.
Stop on any error or unexpected readback without retrying.

After stopping and blocking BME, independently scan both slots
and all guards/tails. Export only on a successful run. This checks
the final two buffers, not the contents of every intervening frame.
Version 5 of the boot report records the attempted/completed count,
fault stage, first/last DEBUG and final pointer, elapsed microseconds,
minimum/maximum inter-completion gaps, and final slot 1 evidence.
The first completion gap is excluded from min/max. These timings
measure the manual capture cadence, not the HDMI source refresh
rate directly. No guest DMA, HVS presentation or live video yet.

Use the same six overlays, rebuild kernel and probe, cold boot:

    C:C790Probe DMAAUDIT > USB:CM5-U7C.txt
    C:C790Probe BOOTFRAME

The final slot 2 is exported as USB:CM5-U7C.raw only when validated.
Host tests exercise successful reuse, lack of CPU RAM accesses with
BME enabled, timing, timeout, pointer mismatch and final guard scan.
Target build and hardware verification are still required.

## CM5-U7D: manual capture cadence measurement

U7C hardware completed all 60 rapid descriptors in 1767406 us
(approximately 33.95 captures/s), with observed inter-completion
gaps of 19621 to 39117 us. Both final slots contained complete
720x577 frames with matching FNV-1a 0xfbe000f5, no tail or guard
changes, and the negative aperture sentinel was preserved. The
raw image differed from U7B only in the Kickstart disk animation.

Keep the U7C preflight and all ownership, address, counter, fresh
ACK, stop and aperture requirements. Change the rapid-run polling
delay from 100 us to 5 us. Allow at most 20000 polls or 100 ms of
architectural timer time per completion, whichever occurs first.
Record the software-observed ACK tick before the idle and pointer
checks; also record maximum time from this observation until the
next address latch completes. No checks are bypassed or reordered
ahead of completion, and there is no AUTO_ARM or guest DMA.

Version 6 of the report adds first ACK time, maximum rearm time,
sum of inter-ACK gaps and counts in three disjoint bins: up to
25 ms, over 25 through 50 ms, and over 50 ms. Bins exclude the
initial wait. They describe cadence rather than independently
proving source frame loss; compare with observed source timing.
The final two slots remain independently checked after stop.

Use the same six overlays, rebuild kernel and probe, cold boot:

    C:C790Probe DMAAUDIT > USB:CM5-U7D.txt
    C:C790Probe BOOTFRAME

The final slot 2 is exported as USB:CM5-U7D.raw on success.
Host tests exercise the faster polling and elapsed timeout,
rearm measurement, timing bins, ABI validation and previous
failure containment. Target and hardware verification are pending.

## CM5-U8A: stopped-frame HDMI splash preview

U7D hardware completed all 60 rapid frames in 1177184 us.
The 59 inter-ACK intervals were 19574–19581 us (approximately
51.08 Hz), maximum measured rearm time was 21 us, and all guards
and tails were intact. Both final slots had hash 0xe4e8be89.
Manual rearm is sufficient for this bounded boot-only run.

Capture remains unchanged. Enable the separate experimental
overlay c790-boot-preview in addition to the existing six
capture overlays. Only after a successful frame report, positive
and negative aperture controls, verified PCIe restoration and
the existing splash initialization, present the final stopped
slot using CPU 24-bit-to-little-endian RGB565 conversion
(see U8A.1 for the corrected channel order). Require
the exact successful mailbox framebuffer allocation, depth,
geometry, pitch, byte bounds and physical non-overlap with the
reserved capture/CMA region. Recheck the source hash over the
entire slot before writing any pixel. Fit the source raster with
nearest-neighbour scaling and black borders; preserve its raster
aspect ratio rather than adjusting PAL pixel aspect. Verify the
visible destination bytes against the generated RGB565 hash.

No CSI, PCIe, HVS, mailbox modeset or clock operations are added
to presentation itself. No additional framebuffer is allocated.
The preview replaces the boot splash and is held for three
seconds on success; normal boot then continues, and the next
display owner may replace it. The original splash is not restored.
This is a static preview, not live capture alongside AmigaOS.

Compile the new overlay manually:

    dtc -@ -I dts -O dtb -o build-cm5-unicam/install/overlays/c790-boot-preview.dtbo scripts/unicam/c790-boot-preview.dts

Copy it to the SD card overlays folder and add:

    dtoverlay=c790-boot-preview

Rebuild the kernel and probe. Cold boot and observe HDMI,
then export:

    C:C790Probe DMAAUDIT > USB:CM5-U8A.txt
    C:C790Probe BOOTFRAME

The preview result is a separate 12-cell DT property (result 0:
pass, 1: capture not ready, 2: framebuffer or layout rejected,
3: source hash mismatch, 4: destination verification failed).
BOOTFRAME retains the previous capture validation and exports
USB:CM5-U8A.raw. Host tests exercise conversion, rectangle bounds,
pitch padding, overlapping memory rejection, source mismatch
and framebuffer readback. Target/hardware validation is pending.


## CM5-U8A.1: correct C790 preview colour order

U8A hardware displayed the captured Kickstart screen successfully,
but red and blue were exchanged. The exported 720x577 raw frame,
decoded as BGR888, matches the reference Kickstart palette. The
tested C790/CSI configuration uses RGB888 on the wire and the
captured bytes in memory are ordered blue, green, red.

Convert byte 2 to RGB565 red, byte 1 to green and byte 0 to blue.
Leave bridge/CSI configuration, DMA, capture report ABI, source
hashing and raw export byte order unchanged. The destination
remains little-endian RGB565, with unchanged scaling and bounds.
Host tests cover all primary colours, white, an asymmetric mixed
colour, the full blit and unchanged source bytes.

Use the same seven overlays and cold boot after rebuilding the
kernel and probe. Verify the preview palette, then export:

    C:C790Probe DMAAUDIT > USB:CM5-U8A.1.txt
    C:C790Probe BOOTFRAME

BOOTFRAME exports USB:CM5-U8A.1.raw in original BGR888 memory
order. Hardware revalidation of the corrected preview is pending.

## CM5-U8B: bounded multi-frame CPU handoff and replay

U8A.1 hardware confirmed correct colours and an uncorrupted custom
Kickstart 3.9 splash after a normal cold boot. The exported frame
and the independently calculated RGB565 framebuffer hashes matched
the hardware audit exactly. A software failure captured on an earlier
boot was observed after a rapid power-cycle; the next boot was normal.

U8B adds an opt-in intermediate ownership test before attempting
continuous native presentation. Keep the existing 60-frame run,
but after every fifth complete frame and verified terminal pointer,
disable BME, require the same narrow aperture and quiet state, and
copy the completed slot to CPU-owned heap memory. Snapshot only
after BME is disabled and before the next descriptor is latched.
Validate the unused slot tail, then decimate both dimensions by two
(retaining the last odd row) with the original BGR byte order.
The twelve snapshots occupy at most 4,334,400 bytes of temporary heap.
Failure to allocate skips the sequence while retaining static capture.
A copy or ownership failure stops the sequence via existing cleanup.
No extra capture slot, framebuffer or DMA aperture is allocated.

After the original stop/mute, guard scan and PCIe restoration, replay
the sequence on the existing verified splash framebuffer with a 100 ms
hold per snapshot, then present the original full-resolution final
frame. Verify every snapshot hash before drawing and every destination
hash after drawing. Free the temporary heap before guest execution.
The original frame report and raw export ABI remain unchanged.

This is sampled replay, not concurrent live display, and neither
capture cadence nor playback duration is guaranteed to match the
source timing. The original boot-time source may remain static.
The sequence report records count, differing consecutive snapshots
(including the first), maximum copy and blit time, and endpoint hashes.
Results: 0 pass, 1 not ready, 2 allocation failure, 3 capture incomplete
or failed, 4 presentation incomplete or failed.

Keep the seven existing overlays and additionally compile/enable
c790-boot-sequence. Cold boot and export:

    C:C790Probe DMAAUDIT > USB:CM5-U8B.txt
    C:C790Probe BOOTFRAME

Expect sequence result=0, captured=12, shown=12, original static preview
result=0, all 60 captures completed, no guard/tail changes, negative
aperture test still blocked, and normal boot. Cadence can differ from
U7D because the CPU handoff temporarily blocks BME. The last raw frame
is still exported at full resolution as USB:CM5-U8B.raw.
Host tests cover BME-off ordering, snapshot failure, BGR decimation,
tail rejection, replay hashes and all earlier gates. Target build and
hardware checks remain pending.

## CM5-U8C: byte-exact faster boot preview

U8B hardware passed the complete 60-frame capture, all twelve
snapshots and presentations, final full-resolution preview and
PCIe restoration. The maximum measured snapshot copy was 6362 us
and the combined display/verification maximum was 53633 us at
1920x1080. The source period was about 19578 us. Eleven intervals
were about two source periods, corresponding to the eleven snapshot
handoffs preceding the last frame. This is not a continuous
50 Hz presentation path.

Optimize only the CPU presentation stage: convert each source row
once, reuse repeated rows, compute the same floor nearest-neighbour
mapping with an integer accumulator, and widen aligned Normal-memory
framebuffer stores and hash reads to 64 bits. Use endian-correct
packing and byte/16-bit fallbacks where needed; never touch row
padding or cross a row boundary. Preserve the existing source and
destination FNV-1a checks, layout and ownership gates, and all capture
and PCIe configuration. No new overlay or memory allocation is
required; the row workspace uses 5440 bytes of CPU stack.
The original final frame and sequence reports remain unchanged.

A new five-cell c790-boot-preview-perf property separates maximum
verified sequence draw and verification times, plus final draw
and verification times (all microseconds, excluding holds).
Draw includes the source hash and destination generation/hash;
verify includes the independent framebuffer readback hash.
Zero timing means no successful measurement. The sequence maximum
draw and verify need not have occurred on the same frame.
Host tests compare every output byte against an independent scalar
reference for up/downscaling, odd widths, pitch and alignment,
including padding and mismatch rejection. Hardware timing and BE
target compilation remain pending.

Use the same eight overlays and cold boot. Export:

    C:C790Probe DMAAUDIT > USB:CM5-U8C.txt
    C:C790Probe BOOTFRAME

Expect all U8B capture and presentation gates to pass. Compare
combined max_blit_us and split timings to the U8B result; do not
assume a full-rate live path merely because a single render is fast.

## CM5-U8D: bounded live boot presentation

U8C hardware validation: 60/60 frames, 12/12 snapshots, no guard
errors and exact final preview. At 1920x1080 the maximum cached
snapshot draw was 6336 us, independent readback 30837 us and
snapshot copy 6488 us. Source cadence was about 19.58 ms, with
eleven doubled gaps during snapshot handoffs. Move the draw into
the capture handoff and defer physical readback until the end.

Replace c790-boot-sequence with c790-boot-live; retain the other seven
overlays. This is still a pre-guest experiment. It does not enable
continuous CSI capture during AmigaOS or change any PCIe address
or DMA window. The existing firmware splash is allocated earlier
only for the explicit live trial with the original layout gates,
and its allocation, pitch, dimensions and non-overlap are checked
before drawing. Both overlays together disable live and sequence
presentation. With live disabled the previous splash timing is
unchanged.

For each of 60 completed frames, verify the terminal pointer and
quiet aperture, disable BME, copy a half-resolution BGR888 image
into one CPU-owned heap buffer (at most 361200 bytes), render it
using the existing byte-exact renderer, barrier, verify the aperture
and terminal pointer again, then rearm. Source hashes are checked
on every draw. Do not read the entire framebuffer on every frame.
After capture stop, final guard scan and successful PCIe restoration,
independently verify the last framebuffer hash and release the
snapshot buffer before guest execution. Normal final full-resolution
static preview and raw export remain unchanged.

This is not a tear-free or frame-synchronized display pipeline;
draws can miss source frame boundaries, and source content may
not change during the finite capture. The report counts completed
CPU draws, not physical HDMI vblanks. The c790-boot-live-result
property reports version, result, attempted and shown, decimated
dimensions, changes including first, maximum copy/draw/combined
times, final source and destination hashes, verification time
and splash dimensions. Result 0 means all 60 draws and final
readback passed; 1 not ready, 2 layout, 3 allocation, 4 capture,
5 draw or incomplete capture after a draw, 6 final verification.

Cold boot with PPC and Paula HDMI disabled and export:

    C:C790Probe DMAAUDIT > USB:CM5-U8D.txt
    C:C790Probe BOOTFRAME

Expect live result=0, attempted=60, shown=60, final preview pass,
rapid 60/60 with no fault, no guard errors, negative aperture
blocked, PCIe restoration, and boot into Workbench. Observe any
motion before the final still, colour correctness and boot delay.
The raw export remains full resolution as USB:CM5-U8D.raw.
If the boot path fails, cold power off and remove c790-boot-live;
restore the sequence overlay to return to the previous trial.
Host tests exercise both sampling periods, BME-off ordering,
callback failure and final readback mismatch. Target build and
hardware validation remain required.

## CM5-U8E: shorten the live capture handoff

U8D hardware: 60/60 captures and draws, 17 image transitions
(including the first), intact guard regions, successful aperture
restoration and final framebuffer verification. The observed gaps
were 39152–39162 us (approximately two source frame periods),
and maximum rearm time was 13828 us. Copy and draw took at most
6457 and 6330 us respectively, with a combined maximum of 12784 us.
The independent exported raw hash and half-resolution hash matched.

Use the same eight overlays as U8D. Optimize the completed-slot
copy with endian-correct aligned 64-bit reads: three words per four
decimated pixels, plus wide fill-pattern tail validation. Unaligned
input uses the previous byte path. Preserve the exact decimation,
source hash and tail checks.

Keep BME disabled until the completed slot has been copied and the
next descriptor can be latched. Defer CPU-only RGB565 rendering
until after the next validated descriptor is latched, while the
next isolated capture can progress. Only the private CPU snapshot
and verified non-overlapping splash framebuffer are accessed during
rendering, never the DMA slot. Recheck exact command and aperture
before and after CPU presentation; still wait for fresh FE_ACK,
bus idle, exact line count and terminal pointer before accessing
the next slot. A presentation failure waits for the in-flight
completion where possible and uses the existing stop/containment
path. The final snapshot is drawn with BME disabled. Final guard
scan, BAR restoration and independent framebuffer verification
remain mandatory. No change to DMA aperture, destination or guest
runtime. The report's max_total_us spans copy start through draw
completion, now including descriptor rearm. ACK times are CPU
observations; a draw spanning a completion can delay observation.

Host regression tests compare aligned and unaligned copies against
a scalar reference across both supported widths and odd/even
heights, reject tail damage, and check deferred draw ordering,
in-flight and last-frame callback failure, and BME-off slot access.

Cold boot with the same configuration. Export:

    C:C790Probe DMAAUDIT > USB:CM5-U8E.txt
    C:C790Probe BOOTFRAME

Expect 60/60 captures and draws, zero guards, successful isolation
restoration and final verification, and normal boot. Compare
max_copy_us, max_rearm_us and the gap histogram to U8D; improved
cadence is a hardware-dependent goal, not a pass requirement.
The full raw frame is saved as USB:CM5-U8E.raw. Target build and
hardware validation remain required.

## CM5-U8F: isolated continuous-BME ping-pong trial

U8E hardware passed 60/60 frames and draws, with intact guards and
restored PCIe aperture. Independently verified full raw, decimated
source and both destination hashes. Maximum copy decreased from
6457 to 3384 us and maximum rearm from 13828 to 4428 us, yet
every gap remained about 39157 us (two source frame periods).

Add c790-boot-pipeline alongside the existing eight U8D/U8E
overlays. This deliberately changes completed-slot CPU ownership
only for the opt-in, bounded pre-guest experiment. It does NOT
change the RP1 DMA mappings, enable AUTO_ARM, add DMA destinations,
enable other RP1 clients or authorize running the experiment while
AmigaOS is active. Without the new overlay the U8E path is unchanged.

After fresh FE_ACK, exact line count and terminal pointer, and
the existing idle/channel gates, keep BME enabled and latch
only the other reserved slot. Once descriptor readback passes,
copy the old completed slot (read-only, uncached Normal memory)
to the private CPU snapshot, then render. The next frame may
complete while this copy or draw is running. Do not write either
capture slot or rearm the completed slot until CPU access has
finished and the next fresh completion is validated. Preserve
exact aperture/command checks around the callback, bounded waits,
stop/mute and all final guard scans. On failure finish the in-flight
capture where possible and use the original containment path.
The last snapshot is copied and drawn with BME disabled. After
stop and restoration, independently recompute the decimated hashes
of both final slots and require equality to the respective latest
snapshots, in addition to the framebuffer readback. This validates
the final two slot contents, not every intermediate DMA lifetime.

The prior boot tests demonstrated explicit disjoint slots with
BME left enabled, but concurrent CPU reads during the opposite
transfer are a new hardware assumption being tested here. A pass
does not establish general safety with the normal broad RP1 aperture
and guest/USB/PIO traffic. That requires separate design and validation;
do not restore the normal aperture while CSI capture is active.

Host tests exercise completion of the other slot during snapshot
copy, exact completed-slot selection, no BME toggles within the
rapid phase, callback failures, final pair hash mismatch, and all
previous stop/ownership paths. Target build and hardware validation
remain pending.

Compile c790-boot-pipeline.dtbo, add dtoverlay=c790-boot-pipeline,
retain c790-boot-live and the other seven overlays, and cold boot
with PPC and Paula HDMI disabled. Export:

    C:C790Probe DMAAUDIT > USB:CM5-U8F.txt
    C:C790Probe BOOTFRAME

Expect pipeline marker=1, live result=0, 60/60 draws and captures,
zero guard errors, final pair and framebuffer hash verification,
restoration and normal boot. Compare gap histogram and rearm times
to U8E; near-source-rate cadence is a goal, not a pass requirement.
Raw export: USB:CM5-U8F.raw. Disable only the new overlay to revert
to U8E-style BME-off copying, or all experimental capture overlays
to boot without the experiment. Cold power-cycle on containment halt.

## CM5-U9A: continuous-pipeline counter-wrap qualification

U8F hardware passed all 60 captures and draws, zero guard errors,
the two final slot checks and final framebuffer verification.
All 59 measured gaps were 19574–19583 us, maximum rearm 21 us,
and the rapid phase lasted 1188083 us including the first ACK.
The four independently computed raw/preview hashes matched.
The sustained observed source cadence is about 51.08 frames/s.

The previous 60-frame tests cannot exercise the lower 16-bit
cumulative line counter wrapping, which at 577 lines/frame
occurs approximately every 114 frames. Continuous capture must
qualify this behaviour before attempting a guest-runtime worker.
Add c790-boot-endurance to the existing nine overlays. It selects
240 frames only with the live pipeline enabled, using the same
two slots and a single CPU snapshot buffer. No new DMA destination,
aperture, software owner or guest execution is introduced.
At the measured rate this is about 4.7 seconds of rapid capture.

The four startup/preflight frames retain their strict original
counter checks. During the endurance phase only, require independent
16-bit modulo frame and line deltas of exactly 1 and the configured
height respectively. This is a hardware hypothesis: saturation,
carry into the upper half, skipped frames, unexpected line counts
or terminal pointer mismatch must fail, not be normalized away.
The fresh ACK, exact terminal address, channel checks, blocked
negative aperture, bounded waits, ten-second elapsed limit,
final guards, pair hashes, stop/mute and restoration gates remain.
No unbounded run or changes to the standard 60-frame path.

Version 7 of the boot-frame report identifies the 240-frame target
without changing the 102-cell property layout. The updated tool
accepts version 6 (60 frames) and 7 (240 frames), validates the
appropriate final counter arithmetic and cadence histogram, and
will not export a partial endurance capture. The live report
still counts the actual number copied and drawn.
Host tests exercise two counter wraps, saturation rejection,
wrong counter deltas, the extended report and partial rejection,
a draw failure after a wrap, final slot hashes and prior regressions.

Compile/enable c790-boot-endurance.dtbo in addition to the prior
nine overlays, with PPC and Paula HDMI off. Cold boot and export:

    C:C790Probe DMAAUDIT > USB:CM5-U9A.txt
    C:C790Probe BOOTFRAME

Expect version 7 / target 240, 240/240 captures and draws,
239 cadence intervals near the observed source period, no guard
errors, successful final pair/framebuffer verification and
normal boot. If the hardware counter instead saturates or
behaves unexpectedly, collect DMAAUDIT even if BOOTFRAME is
rejected; never force an export. Remove just the new overlay
to return to the 60-frame pipeline. Cold power-cycle on a
containment halt. Target compilation and hardware validation
remain pending. Actual guest-runtime capture also needs shared
RP1 resource/address ownership and independent native/RTG display
ownership; those are not established by this isolated test.

### CM5-U9B: Full-resolution isolated presentation and guest handoff audit

U9A hardware completed 240/240 frames and draws at 51.08 frames/s
with zero guard errors, 19574–19583 us gaps, 9755 us peak combined
copy/draw time, two line counter wraps and successful restoration.
U9B retains that capture geometry and the isolated boot ownership
model and adds an optional c790-boot-fullres overlay. It requires
the live pipeline and preserves all existing containment gates.
The full BGR888 CPU-owned snapshot is at most 1,442,400 bytes;
copy all pixels, check the unchanged slot tail and verify both
final snapshots against the stopped DMA slots. The decimated
path and no-overlay behavior remain unchanged. Actual full-size
cadence and performance must be hardware-qualified; a missed frame
is still rejected rather than silently dropped.

The case-insensitive RUNTIMEAUDIT command first validates the
boot report and guest memory reservation, then reads the PCIe2
inbound windows twice. It requires the known broad shared RAM
window and MSI window, no other enabled windows and a stable link.
Only then does it read the two stopped slots and compare each
whole-slot hash against the boot report, with another mapping
check afterwards. Repeat after normal guest activity. No DMA,
CSI, PCIe configuration or display writes occur. This does not
prove exclusive CSI ownership or authorize runtime DMA: those
require a distinct runtime driver and native/RTG display handoff.

Keep the U9A overlays and add c790-boot-fullres.dtbo. Leave PPC
and Paula HDMI off for this isolated experiment. Cold boot, then:

    C:C790Probe DMAAUDIT > USB:CM5-U9B.txt
    C:C790Probe RUNTIMEAUDIT >> USB:CM5-U9B.txt
    C:C790Probe BOOTFRAME

Expect 240/240 at full 720x577 (or the qualified input geometry),
no guards/faults and successful verification. After normal
guest work, repeat RUNTIMEAUDIT to a second log. A mismatch
must not be treated as permission to start runtime capture.
If full resolution misses cadence, remove just the fullres
overlay and return to the qualified decimated pipeline.

### CM5-U10A: One stopped-PHY guest-runtime capture attempt

U9B hardware qualified 240 full-resolution frames at 51.08 frames/s
with 18.455 ms peak processing time. Both boot slot hashes remained
unchanged after AmigaOS activity. U10A deliberately does not attempt
continuous capture or display integration. Add c790-runtime-capture
to the existing U9B overlays, cold boot, keep PPC and Paula HDMI off,
and use C790Probe RUNTIMECAPTURE from an Amiga shell.

The same-boot successful isolation, negative aperture, frame report,
exact guest reservations and broad RP1 mapping are mandatory. The
warm PHY must remain enabled, muted, stopped and match the original
geometry. No CSI reset, clock change, bridge reinitialization, HVS,
RP1 DMAC or global PCIe configuration writes are permitted. Require an
exact disabled address latch *before* touching slot memory or enabling
CSI DMA, then require exact active address, bounds and quiet state
before unmuting. Zero/ambiguous latch readback, tolerated only in the
isolated boot experiment, is never accepted here. A refused latch is
a useful result, not a reason to bypass the gate.

One slot is filled while disabled; the opposite slot is retained
and must match the boot hash. A deliberate single-word marker in the
guard region records consumption, and all other guards and unused
slot tail must retain the fill pattern. After one fresh FE_ACK, require
the expected frame-counter delta and exact terminal pointer for the
observed line count (initial frame may be partial). Mute, force-stop
and verify the receiver before inspecting the memory. Never disable
global BME as cleanup, since USB/PIO share it. A failure to confirm
stop requires an immediate cold power-cycle; there is no hardware
isolation under the broad shared aperture. Do not use valuable
unsaved data during the test.

The probe uses a named Exec port to serialize runtime capture attempts.
Old CSI/bridge diagnostic commands are blocked in this opt-in boot.
Do not run other CSI tools, BOOTFRAME or RUNTIMEAUDIT concurrently.
This is an experimental diagnostic, not yet a driver or protection
against arbitrary third-party MMIO. The boot raw export is stale after
a successful runtime capture; use the distinct runtime output file.

    C:C790Probe DMAAUDIT > USB:CM5-U10A-boot.txt
    C:C790Probe RUNTIMECAPTURE > USB:CM5-U10A.txt

If the result is successful, USB:CM5-U10A.raw is produced. Otherwise
send the text logs alone. Cold power-cycle after any attempt; remove
the new overlay to revert. Host validation models the successful
warm capture, ambiguous latch, active mismatch, timeout, malformed
terminal pointer and failed mapping/memory gates. Target compilation
and hardware behavior remain to be verified.

### CM5-U10A.1: Initial-state gate diagnostics

U10A hardware returned result 2 before touching CSI capture state
or memory. Channel control was zero and the retained address was
the expected terminal pointer of the final boot frame. Boot capture
and PCIe audit passed. The original short-circuit initial-state gate
did not distinguish a receiver quiet-state mismatch from bridge
register or geometry differences.

Record the individual CSI control, interrupt, channel, RX and
STOP values and all bridge mute, control, status, link and timing
reads with validity and failure masks. Stop bridge transactions on
the first I2C transfer error; unread values are marked explicitly.
The two samples are separated by the existing two-tick delay if
the first passes. Both require the original geometry. A mismatch
still refuses any CSI capture writes or slot preparation; no DMA
or address-latch rule has been relaxed.

Reuse the U10A kernel and overlays. Rebuild only C790Probe,
cold boot and repeat the one-shot test:

    C:C790Probe RUNTIMECAPTURE > USB:CM5-U10A.1.txt

If it succeeds, the output frame is USB:CM5-U10A.1.raw.
Otherwise collect the diagnostic text and cold power-cycle.

### CM5-U10A.2: Qualify current runtime input geometry

U10A.1 hardware passed every non-geometry initial-state check:
receiver stopped, bridge muted, link locked and no pending interrupts.
The boot frame was 720x577 but after guest startup the bridge reported
800x601 (VI=0). This is already a supported progressive geometry and
fits the same bounded slot (2400-byte stride, 1,442,400 frame bytes).

Use the boot report only for ownership, reservations and prior memory
evidence. Qualify the current input with the existing geometry/slot
bounds helper, then require two matching quiet samples with link lock
before any CSI writes. Derive CSI size, stride, expected terminal
pointer and guest memory scan from the new geometry. Recheck link and
geometry immediately before arm, before unmute, and after confirmed
stop; reject any detected drift. No new modes or address-latch
exceptions, shared aperture changes, global BME writes or additional
DMA slots are introduced. A source change while streaming cannot be
excluded by sampling alone; keep the native input mode fixed during
this one-shot experiment.

Reuse the U10A kernel and overlays, rebuild only C790Probe, cold boot:

    C:C790Probe RUNTIMECAPTURE > USB:CM5-U10A.2.txt

If all gates pass, USB:CM5-U10A.2.raw contains the bounded slot.
The text reports runtime dimensions/stride and actual captured lines.
Geometry check 1 is pre-arm, 2 pre-unmute, 3 after stop.
Cold power-cycle after any attempt.

### CM5-U10A.3: Disabled FORCE latch diagnostic

U10A.2 hardware accepted both 800x601 input samples with stride
2400 and all initial gates passed. It then refused the disabled
address latch: CTRL remained zero and ADDR read 1:03b3b046, exactly
the final boot slot's terminal pointer, not slot 0's 1:03b10000.
No DMA arm or slot preparation occurred. This is consistent with
the old-pointer evidence from isolated boot capture (U7A.1).

Record the initial debug counter plus CTRL, both address words,
length, stride, frame size, status, debug and discard counts after
each disabled latch. If the first latch fails solely with the exact
retained validated boot pointer and debug counter, and all quiet,
geometry, mapping and descriptor gates pass, try the existing FORCE
stop sequence with DMA_EN clear and two writes of the same intended
ADDR0. Reject unexpected pointers, packet/discard activity, counter
changes or unexpected control. Only if the address reads back
exactly may CTRL be returned to zero and the descriptor programmed
again. The final disabled descriptor and the existing active
descriptor must still read back exactly to allow any transfer.
No shared PCIe configuration writes or stale-address exception.
If the pointer remains stale this diagnostic is expected to abort
without touching either DMA slot; investigate further in the
isolated boot environment rather than relaxing the runtime gate.

Reuse the U10A kernel and overlays; rebuild only C790Probe. Cold boot,
wait for Workbench, then:

    C:C790Probe RUNTIMECAPTURE > USB:CM5-U10A.3.txt

LATCH samples 0=original disabled latch, 1=FORCE, 2=first address
write, 3=second address write, 4=reprogrammed disabled descriptor.
A raw export is optional and only occurs on full verified capture.
Cold power-cycle after any attempt.

### CM5-U10A.4: Acknowledge stable historical CSI discards

U10A.3 retained the expected boot pointer and debug counter. FORCE
was not attempted because status 0x01800000 and the inactive and
unmatched discard registers (0x24016d46 and 0x36000107) were nonzero.
The Linux RP1 CFE CSI2 driver defines status bits 24/23 as inactive
and unmatched discard indications, respectively. It acknowledges
the status and zeroes the associated counters (see
https://codebrowser.dev/linux/linux/drivers/media/platform/raspberrypi/rp1-cfe/csi2.c.html).

With the exact retained boot pointer and debug counter, two unchanged
disabled snapshots, muted receiver and verified mapping, acknowledge
only these historical status flags and clear their corresponding
counters. Reject any other status, overflow/length counters, flag
and counter disagreement or changing snapshot. Require two clean
post-clear snapshots and continue to recheck for fresh discards
before slot preparation, arm and unmute. The exact address latch
rules remain unchanged. No fresh errors are cleared or retried.
A persistent stale address still stops before any slot preparation
or DMA arm; the disabled FORCE experiment then has actual evidence.

Reuse the U10A kernel and overlays. Rebuild only C790Probe, cold boot,
wait for Workbench, then:

    C:C790Probe RUNTIMECAPTURE > USB:CM5-U10A.4.txt

The DISCARD samples log the original, stable repeat and two
post-clear observations. The raw file is produced only on verified
capture. Cold power-cycle after any attempt.

### CM5-U10A.5: Separate discard counts from retained metadata

U10A.4 verified identical historical snapshots and cleared status to
zero. Inactive and unmatched readback changed from 0x24016d46 and
0x36000107 to 0x24000000 and 0x36000000. Both counts are zero:
only the last packet type/virtual channel metadata remains in the
upper eight bits (RP1 CFE CSI2 driver, DISCARDS_AMOUNT bits 23:0,
DT bits 29:24 and VC bits 31:30). Do not require that metadata
to be zero. Mask only the amount in count tests, including the
pre-arm and pre-stream checks. Preserve full snapshots for
diagnostics and require matching consecutive post-clear snapshots.
Any nonzero count or new status still rejects capture. The
disabled FORCE trial and strict address checks are unchanged.

Reuse the U10A kernel and overlays. Rebuild only C790Probe. Cold boot,
wait for Workbench, then:

    C:C790Probe RUNTIMECAPTURE > USB:CM5-U10A.5.txt

A raw file is produced only on a verified capture. Cold power-cycle
after any attempt.

### CM5-U10B: Isolated muted restart observation

U10A.5 cleared historical discard counts successfully, but the
disabled FORCE sequence left the address and DEBUG at the prior
boot terminal values. Do not waive the shared-aperture idle or
active address gates. Instead, use the already-qualified U9B
240-frame cold-boot pipeline and positive/negative DMA controls,
then stage and arm a single descriptor with the transmitter
still muted and PCIe bus mastering disabled in the narrow 4 MiB
aperture. Accept only the exact intended address or the exact
validated prior terminal address for this observation; neither
authorizes a new DMA transfer. Preserve and compare historical
discard counts and DEBUG. Stop the channel, verify both original
slot hashes and guards and require the narrow mapping to remain
quiet before restoring the shared aperture. No new frame is
captured or exported by this diagnostic.

Keep all U9B boot overlays, remove c790-runtime-capture and add
c790-boot-restart.dtbo (dtoverlay=c790-boot-restart). Do not use
PPC, Paula or legacy unicam during the trial. Cold boot and run:

    C:C790Probe DMAAUDIT > RetroNFS:Pistorm/CM5-U10B.txt

Restart result: 0=observation complete, 1=not run, 2=initial gate,
3=idle latch rejected, 4=active latch rejected, 5=fatal containment.
Address kinds: 0=unexpected, 1=exact new base, 2=exact old terminal.
The report includes the initial, idle, active and final register
snapshots. The old boot image remains unchanged; do not invoke
RUNTIMECAPTURE on this boot. Cold power-cycle after the test.
C790Probe raw exports now use RetroNFS:Pistorm/ rather than USB:.

### CM5-U10C: Capture one frame after isolated warm restart

U10B on CM5 reported idle_kind=2, active_kind=2, stopped=1,
CMD=0x142 and guards=0. The expected new slot0 base was
00000001:03b10000, but the prior slot1 terminal pointer
00000001:03b3b046 and DEBUG 0x00f4252d stayed unchanged
even with the channel armed. Both final boot hashes were intact.
This is consistent with an active pointer being read back rather
than the queued descriptor, but does not yet show where new DMA
would go.

With the separate c790-boot-restart-capture overlay, perform the
same muted restart and require its complete safe preflight.
Under the same tested narrow 4 MiB aperture with BME off, save
slot0 to a kernel-heap buffer, fill only slot0 with the sentinel,
and verify it. Recheck the latched fields, stable historical
status and counters, geometry, receiver and aperture. Enable BME
only for one new frame after unmute; validate the descriptor
again before unmuting. There is no AUTO_ARM or second descriptor.
A fresh FE_ACK, one frame counter increment, plausible line count
and exact terminal pointer in slot0 must agree with fresh writes
in every reported row and no writes after that range. The first
frame may be partial. Disable BME, mute/stop, and require idle
before any memory read. Verify the untouched slot1 and every
guard; on verified containment restore the old slot0 from its
backup so U9B's original frame and preview hashes still apply.
No new raw file is exported. An uncertain transfer or memory
breach prevents restoration of the shared aperture and halts
boot, rather than allowing guest execution.

Codes in c790-boot-restart-capture-result (version 1):
0 pass, 1 not run, 2 allocation failure, 3 gate, 4 memory
preparation, 5 BME gate, 6 stream, 7 ACK, 8 evidence, 9 fatal.
The 25-cell report includes pre/post DEBUG and end address,
captured line/row counts, hash, guards, saved/restored flags
and command register. A stuck or rejected frame with no writes
and no fresh completion may return a safe nonzero result;
uncertain DMA is fatal. The shared guest-runtime exact-address
gate remains unchanged and is excluded by this boot overlay.

Keep U10B overlays, add c790-boot-restart-capture.dtbo and leave
PPC, Paula HDMI, legacy unicam and c790-runtime-capture disabled.
Cold boot, then:

    C:C790Probe DMAAUDIT > RetroNFS:Pistorm/CM5-U10C.txt

Do not invoke RUNTIMECAPTURE on this boot. If the machine does not
continue to Workbench, power-cycle and remove the new overlay
using the previously working config before trying further tests.

### CM5-U10D: isolated two-slot restart

U10C hardware accepted stale active-address readback and captured
five fresh lines into slot0, with exact terminal address, no tail
writes or guard changes, and unchanged slot1. The 240-frame boot
preview remained intact.

With the additional c790-boot-restart-pair overlay, save both
original slots and verify their sentinel fills with BME off.
After the first verified completion, clear only the observed
channel events and queue the disjoint second slot without muting
the bridge or reopening the aperture. Require an exact new or
prior terminal latch, one fresh frame increment, full-height line
delta and exact slot1 terminal address. Disable BME before mute,
stop and RAM inspection. Require every reported row in each slot,
no writes beyond the reported range, no guard breach and no
unaccounted completion. Restore and verify both original slots
before restoring the shared aperture. Uncertain DMA is fatal.
No shared-aperture capture, AUTO_ARM, new raw export or guest
runtime capture is enabled.

The separate 19-word c790-boot-restart-pair-result, version 1,
reports 0 pass, 1 not run, 2 allocation failure, 3 gate,
4 preparation, 5 queue, 6 ACK, 7 evidence, 8 fatal. A second
descriptor timeout with no fresh writes/completion can fail safely
while preserving the first result and restoring both slots.
In pair mode the first report's slot1_hash is the second trial's
hash; the restart report retains the restored original hashes.
Keep the U10C configuration and add c790-boot-restart-pair.
Cold boot, then C:C790Probe DMAAUDIT > RetroNFS:Pistorm/CM5-U10D.txt.
Do not invoke RUNTIMECAPTURE. If boot halts, cold power-cycle
with the preceding known-working configuration before further tests.

### CM5-U11A: Same-boot restart provenance and runtime preflight

U10D on CM5 with 800x601 input proved a partial first frame of
269 lines, followed by 601/601 lines at the exact second-slot
terminal pointer. Both restored hashes, all guards and shared
PCIe aperture restoration passed; 240/240 preview frames completed.
The retained address readback is not proof of the next descriptor.
Linux's RP1 CSI2 driver explicitly describes ADDR0 as the trigger
for the double-buffered descriptor fields. Do not waive the shared
aperture safety gate merely because an isolated restart passed.

RESTARTAUDIT requires the U10D markers and full same-boot evidence
from the isolation, boot frame, restart, capture and pair reports.
It rejects inconsistent debug/terminal addresses, unsupported
geometry, stale or failed evidence, live channel ownership,
mapping drift, changing latch state, corrupted slot hashes or
guards. The new operation uses no CSI, PCIe configuration,
bridge configuration, capture RAM or display writes. Bridge
observations use the existing bounded and restoring I2C transport
(which temporarily configures the controller). The CSI and
bridge diagnostic lock is shared with RUNTIMECAPTURE. Legacy
mutating diagnostics are excluded while the U10D marker is active.

Keep U10D kernel, overlays and config.txt. Build only C790Probe.
Run after Workbench is loaded, and again after normal guest activity:

    C:C790Probe RESTARTAUDIT > RetroNFS:Pistorm/CM5-U11A.txt
    C:C790Probe RESTARTAUDIT >> RetroNFS:Pistorm/CM5-U11A.txt

No raw file is produced. No DMA authorization, even on a passing
audit. This stage establishes whether the receiver and reserved
memory retain the verified boot provenance under the shared
mapping, before designing the runtime ownership and recovery path.

### CM5-U11B: Disabled runtime descriptor rehearsal

U11A hardware retained the exact U10D terminal, status, discard
and memory evidence even when Indivision changed from 800x601 to
720x577. RESTARTSTAGE repeats the entire U11A audit under the
same diagnostic lock, then stages the current geometry into the
first reserved slot with CTRL zero. It writes SIZE, LENGTH,
STRIDE, ADDR1, then ADDR0, checking the unchanged historical
status/debug/discards, muted bridge, live geometry, channel
ownership and mapping before each write. No CTRL write, DMA
enable, bridge transmitter enable, status clear, PCIe configuration,
HVS or capture-memory write is made.

Two stable readbacks must report the new descriptor fields and
either the exact desired base (kind 1) or the exact previously
validated terminal (kind 2). Kind 2 is evidence only, not DMA
authorization. Stage 1 restores the boot geometry and programs
the second slot's known BASE, never the previous terminal.
Require two stable readbacks and unchanged hashes and guards.
An unexpected address, changing geometry or ownership aborts
without further register writes; do not retry before cold boot.
Even on success use a cold boot for a subsequent experiment.

Keep the U10D kernel, overlays and config.txt. Build C790Probe
only. Once Workbench is loaded, run:

    C:C790Probe RESTARTSTAGE > RetroNFS:Pistorm/CM5-U11B.txt

Expected result=0 writes=10 memory=1. Each phase must have two
samples and kind=1 or 2. Capture no raw file. Repeat on a separate
cold boot with PAL Hires Interlace selected if available.
Do not invoke RUNTIMECAPTURE. This stage distinguishes a
geometry programming issue from an ambiguous address latch
without enabling DMA under the shared aperture.

### CM5-U11C: Opt-in single runtime frame

Both U11B hardware trials passed. On 800x601 and on a change to
720x577 the stopped pointer remained 00000001:03b3e025 while
stride and size followed the staged geometry and both hashes and
guards were preserved.

RESTARTCAPTURE requires the additional c790-runtime-restart
overlay and repeats the U11A audit, including same-boot isolated
pair evidence and the original memory contents. The existing
RUNTIMECAPTURE strict exact-address path is unchanged. Before
arming, check that the requested slot0 base, previous slot1 base
and exact previous terminal plus a full descriptor length all
fall inside the reserved 8 MiB region. Never program a terminal
pointer. Clear only observed historical channel/discard flags and
matched counts, check stable quiet readback, verify EOP/format,
stage the current geometry, fill slot0 and consume its marker.
Require a stable exact or qualified retained address with matching
descriptor fields and muted source before enabling the transmitter.
The completion must be fresh, exactly one frame (possibly partial),
with a matching terminal pointer and no CSI error. Stop using
FORCE/double latch before muting, check the final debug and pointer,
then require fresh rows, untouched tail/other slot/guards and
stable mapping and receiver state for export.

The shared PCIe aperture is not hardware isolation. This opt-in
experiment cannot rule out arbitrary misdirected DMA if hardware
behaves differently from the validated isolated trials. Back up
the SD card, close applications and avoid other I/O during the
test. Never change PCIe BME or inbound mapping in guest runtime.
No PPC, live Paula, AUTO_ARM, HVS writes or display updates.

Keep the U10D kernel and overlays. Build only C790Probe and the
new c790-runtime-restart.dtbo; add dtoverlay=c790-runtime-restart
to the existing config.txt. Cold boot and run:

    C:C790Probe RESTARTCAPTURE > RetroNFS:Pistorm/CM5-U11C.txt

On success the file CM5-U11C-800x601.raw (or 720x577) is the
complete reserved slot, including sentinel-filled unused rows.
Use the log's actual line count and stride when decoding. A
failure never exports RAM, and any uncertain stop prevents even
a buffer scan. Cold power-cycle after every attempt. Do not retry
in the same session, even if output redirection/export fails.

### CM5-U11C.1: Separate validated capture from NFS export

U11C hardware at 800x601 proved a fresh 536-line guest-runtime
capture with exactly 321600 changed words, terminal address
00000001:03b23a0f, zero tail and guard changes and original
slot1 hash e158c3e5. It stopped and muted successfully. Only
opening the raw output file failed. The subsequent PAL log
reported the very same boot-provenance debug counter and the
runtime terminal; the stopped-state rejection was correct.
A genuine cold power-cycle is mandatory between attempts.

Leave the kernel, overlays, config, DMA path, safety gates and
raw data format unchanged. Save the verified full slot to
RAM:CM5-U11C.1.raw instead, distinguish open/write/close errors,
and report the actual byte count. Remove incomplete files.
Copy the closed file to NFS using AmigaDOS before turning off
the machine. Only transfer when the command reports RAW_SAVED
and bytes=1507328. For example, on a fresh cold boot:

    C:C790Probe RESTARTCAPTURE > RetroNFS:Pistorm/CM5-U11C.1.txt
    Copy RAM:CM5-U11C.1.raw RetroNFS:Pistorm/CM5-U11C.1-800x601.raw

For the PAL trial, power off and back on, select PAL Hires
Interlace, then use a distinct log and destination filename.
Do not rerun capture if Copy fails; retry Copy itself.

### CM5-U12A: Bounded two-slot guest-runtime capture

U11C.1 hardware exports verified reciprocal 720x577 / 800x601
input changes. The partial captures contained 145 and 226 rows,
with exact terminal addresses, matching exported hashes, unchanged
other slot and no guard or tail changes.

RESTARTPAIR uses the same boot proof and c790-runtime-restart
opt-in as RESTARTCAPTURE. It consumes the same one-shot marker
and fills both disjoint slots only while stopped and muted.
After the first fresh completion, clear its channel events and
queue the second known slot base with the same geometry, without
restarting the transmitter or using AUTO_ARM. Bound polling,
validate exact/qualified retained latch, require a fresh complete
second frame (first may be partial), stop and mute, then validate
both slots' rows, tails and reservation guards before exporting.
No guest memory inspection during DMA, PCIe configuration writes,
HVS writes, display changes, PPC or live Paula. The shared aperture
remains a hardware risk; retain backups and avoid other I/O during
capture. Do not retry without a cold boot.

Keep the U10D kernel, existing overlays and config.txt. Build only
C790Probe. On a fresh cold boot:

    C:C790Probe RESTARTPAIR > RetroNFS:CM5-U12A.txt
    Copy RAM:CM5-U12A-slot0.raw RetroNFS:CM5-U12A-slot0.raw
    Copy RAM:CM5-U12A-slot1.raw RetroNFS:CM5-U12A-slot1.raw

Only copy after both RAW_SAVED messages. Repeat separately with
PAL Hires selected and different destination names. The full-slot
raw layout remains BGR888 with sentinel padding. A failed gate,
partial second frame, timeout, bad terminal, unexpected count or
guard change suppresses export. This is not continuous capture
or display integration; guest scheduling and full second-frame
capture still require hardware qualification.

### CM5-U12B: Bounded eight-frame guest-runtime run

U12A hardware passed at 800x601 (238 partial rows then 601 full
rows) and 720x577 (292 partial rows then 577 full rows).
All four raw exports matched their hashes and sentinel tails.
Both second frames used the qualified retained pointer readback.
The full PAL frame visibly captured the executing AmigaShell.

RESTARTRUN uses the same boot qualification, consumption marker,
and two disjoint prefilled slots as RESTARTPAIR. Capture eight
frames at most, alternating slot0/slot1. Only the initial frame
can be partial. Every subsequent completion needs a fresh ACK,
one-frame debug delta, full height, exact terminal and valid
mapping/channel state. For each new queue validate the previous
terminal and next base range, clear only the channel's observed
events, and program the known base. No AUTO_ARM or bridge restart.
Do not access either DMA buffer during the run, including between
completions. Record each completion in the local diagnostic report
and print only after stopping and muting the receiver. On any
failure stop without attempting another queue. After the run check
both final frames, guards, tails and stable stopped state.
Export only the two final buffers (frames 7 and 8); earlier
overwritten frames are validated by hardware evidence, not by
individual pixel inspection. This is a bounded reuse experiment,
not yet a guarantee of lossless continuous source-frame cadence.

Keep the kernel, overlays and config.txt unchanged. Build the
guest C790Probe. Fully power off between tests. No PPC, Paula
HDMI, display updates or PCIe/BME changes. Shared aperture risks
are unchanged; retain backups and avoid other I/O during capture.

    C:C790Probe RESTARTRUN > RetroNFS:CM5-U12B.txt
    Copy RAM:CM5-U12B-slot0.raw RetroNFS:CM5-U12B-slot0.raw
    Copy RAM:CM5-U12B-slot1.raw RetroNFS:CM5-U12B-slot1.raw

Expected result=0, frames=8, queued=7, both final buffers full,
and no tail or guard change. Only copy after both RAW_SAVED
messages. Repeat with PAL Hires on a separate cold boot using
distinct destination filenames. A missing, partial or erroneous
completion is a failure, even if earlier frames completed.

### CM5-U12C: Sustained bounded 120-frame runtime capture

U12B hardware passed both resolutions. At 800x601 the initial
capture reported 524 lines then seven complete 601-line frames.
At 720x577 it reported 561 lines then seven complete 577-line
frames. All seven queues in each test retained the qualified
previous terminal, all completed with exact new terminal pointers
and fresh frame counters. Both final raw buffers matched their
recorded hashes and retained the entire unused tail.

RESTARTRUN and RESTARTPAIR remain available. RESTARTLONG uses
the identical runtime opt-in, boot evidence, ownership gates and
two reserved slots, extending the finite run to 120 frames.
Validate each completion individually, including separate modulo
16-bit frame and line deltas. Only the initial frame can be
partial. Every later frame must be full; any late fault stops the
run and suppresses export. This crosses the 16-bit line counter
wrap at both qualified geometries, so physical wrap behavior is
a specific hardware qualification requirement.

Maintain validated slot totals, exact and retained latch totals,
poll count sum/maximum and line wraps. Retain the last seven
attempted queue records in a fixed-size local trace; a failed
pre-queue gate does not overwrite previous evidence. The debug
record is printed after DMA stops. Poll counts are bounded
wait-loop observations, not precise timing or source FPS.
Only frames 119 and 120 remain in the two DMA slots at the end.
No proof of pixel completeness for the overwritten individual
frames is claimed, nor a guarantee of zero source frame drops.

Kernel, overlays and config.txt remain unchanged. No live buffer
reads, AUTO_ARM, new PCIe configuration writes or display updates.
Shared aperture risk is unchanged. Keep backups; no PPC or live
Paula during the test. Cold power-cycle before each attempt.

    C:C790Probe RESTARTLONG > RetroNFS:CM5-U12C.txt
    Copy RAM:CM5-U12C-slot0.raw RetroNFS:CM5-U12C-slot0.raw
    Copy RAM:CM5-U12C-slot1.raw RetroNFS:CM5-U12C-slot1.raw

Expected frames=120, queued=119, slot0=60, slot1=60,
exact+retained=119, line_wraps=1, result=0 and both final buffers
full with zero guard/tail changes. Copy only after both RAW_SAVED
messages. Repeat with PAL Hires on a separate cold boot and
distinct destination filenames. If any counter or latch gate
fails, preserve the log and do not retry in the same boot.

### CM5-U13A: Stopped-frame RTG presentation

U12C hardware passed both 800x601 and 720x577: 120 validated
frames, 119 retained-pointer queues, one line-counter wrap,
60 completions per slot, full final slots and zero tail/guard
changes. These are bounded DMA tests, not continuous scanout.

RESTARTVIEW uses the existing eight-frame RESTARTRUN capture
and all of its boot, mapping, stopped-state, slot and guard
checks. After DMA stops and the bridge is muted, copy the last
complete frame (slot1) into a separately allocated packed
RGB888 CPU buffer. Convert BGR888 explicitly and hash the full
source slot as it is copied, including the sentinel tail.
Repeat mapping, latch, quiet, guard and slot hash checks
before presentation. No partially validated snapshot can be
displayed. The window never refers to reserved DMA memory.

Open a fixed 1:1 preview on the Workbench public screen via
Intuition and the public CyberGraphX V41 pixel-array API.
Require a sufficiently large 15/16/24/32-bit RTG screen.
No direct framebuffer, HVS, HDMI, or kernel changes; no
retargeting of the OS bitmap, no custom screenmode, no
scaling. Refresh uses the private snapshot after DMA has
stopped. Close the window or Ctrl-C to release resources.
The WritePixelArray return count is diagnostic only; visually
verify the image. No NFS/raw export is required for this command.

Use the same kernel and configuration as U12C. Keep PPC and
Paula off and cold power-cycle before each capture. Select a
native PAL Hires screen with visible coloured content, then
launch from a shell while that screen is visible. The preview
explicitly brings the RTG Workbench to the front. Example:

    C:C790Probe RESTARTVIEW > RAM:CM5-U13A-PAL.txt
    Copy RAM:CM5-U13A-PAL.txt RetroNFS:CM5-U13A-PAL.txt

Close the preview before copying the log. Inspect correct
colours, geometry, repaint on uncover, and restored Workbench
operation. An otherwise black native source should produce
a black preview, not fail. Each run consumes the existing boot
qualification and requires a fresh cold boot for another run.
No continuous video, DMA-to-display overlap, or automatic
RTG/native switching is claimed yet. Shared aperture risks
remain unchanged.

### CM5-U13B: Final-queue copy ownership experiment

U13A confirmed a correctly coloured 720x577 native test pattern
on the 32-bit RTG Workbench. RESTARTOVERLAP uses the same eight
frames, but allocates one private full-slot buffer before arming.
Only after completing frame 7 in slot0 and queuing frame 8 in
slot1, poll for a new-slot pointer before fresh FE_ACK. No source
read is permitted while the previous terminal pointer is retained.
The single bounded copy does not issue another descriptor or
perform video conversion, drawing or file I/O while DMA is active.
Validate control, mapping, exclusive channel, address and descriptor
fields around the copy. Normal eighth-frame completion and stop,
tail and guard checks remain mandatory.

After stopping, compare every byte of the private slot0 snapshot
against the stopped slot, then apply the same RGB conversion and
hash checks as U13A. If the receiver never exposes a new-slot
pointer before FE_ACK, no active copy is attempted: copy slot0
only after successful stop and report in_flight=0. This is a valid
diagnostic outcome, NOT evidence of concurrent access. Reject
failed ownership, copy, memory or stop checks without presentation.

No kernel/overlay/config changes. No AUTO_ARM, new PCIe writes,
continuous video or hardware-isolation claim. Keep PPC and Paula
disabled and cold power-cycle before each attempt. Use the same
native colour pattern and RTG preview test as U13A.

    C:C790Probe RESTARTOVERLAP > RAM:CM5-U13B-PAL.txt
    Copy RAM:CM5-U13B-PAL.txt RetroNFS:CM5-U13B-PAL.txt

Send the OVERLAP, OVERLAP_SNAPSHOT and final memory/preview
evidence; no raw file is generated. Only attempted=1, copied=1,
in_flight=1 and byte_match=1 plus all existing completion and
memory checks qualify the bounded copy.

### CM5-U13C: Completed-frame consumption before requeue

U13B hardware completed all eight frames, retained the old terminal
until FE_ACK and therefore correctly skipped the in-flight copy.
The stopped fallback matched every byte and displayed correct colours.

RESTARTDRAIN consumes full frames 2 through 8 while the CSI channel
and bridge remain enabled, but only after fresh FE_ACK, exact terminal
and full-height proof and before submitting the next descriptor.
The first frame can be partial and is never consumed. AUTO_ARM stays
off. A completed single-shot descriptor has no successor queued
during the copy. Revalidate channel ownership, control, completion
identity, descriptor fields and mapping both before and after each
copy. Allow unrelated source discard counts to change, not the
completed channel state. Failure stops and mutes as before.

Allocate seven independent full-slot snapshots before arming
(10,551,296 bytes). No conversion, drawing or file I/O while the
receiver is enabled. After stopping, inspect each private snapshot
for changed rows, intact sentinel tail and full-slot hash. Compare
the final two snapshots byte-for-byte to the final two stopped slots
and recheck reservation guards. Present only the final verified
snapshot. Earlier changed-row checks do not prove every pixel was
newly written; source frames may be skipped while copying. This is
not concurrent DMA and CPU access or real-time continuous video yet.

Use the same kernel, configuration and native colour pattern as
U13B. Keep PPC and Paula disabled; cold power-cycle before the test.

    C:C790Probe RESTARTDRAIN > RAM:CM5-U13C.txt
    Copy RAM:CM5-U13C.txt RetroNFS:CM5-U13C.txt

Expect eight captures, seven completed-frame copies (slot0=3,
slot1=4), seven valid snapshots and both final byte matches.
No raw export or PCIe configuration writes.

### CM5-U13D: Bounded RTG updates between descriptors

U13C hardware completed all seven private frame copies with identical
static-pattern hashes, no guard/tail changes and byte-identical final
slots. RESTARTDRAW extends the same eight-frame bounded experiment
with seven CPU snapshot conversions and RTG update calls. Allocate
the raw and RGB buffers and open the Workbench window before arming.
Do not explicitly activate the window or bring the screen to the
front until the final stopped-state and memory checks have passed.

For each full frame, validate completed single-shot ownership, copy
the private snapshot, and revalidate the descriptor. Convert only
the private snapshot and invoke the public CyberGraphX API. No new
DMA descriptor is pending during this operation. Recheck the same
completed descriptor, channel ownership and mapping after drawing.
Only then may the next descriptor be submitted. A close request,
Ctrl-C, conversion failure or ownership failure stops and mutes
capture before closing the window. No file writes during capture.

Record seven draw attempts, successful callbacks and diagnostic
WritePixelArray pixel counts. A background or obscured window may
return a clipped count; this is not proof of visible scanout.
After capture stops, retain U13C's per-frame hashes, final two
byte comparisons and guard checks. Bring the validated final
snapshot to the front and allow normal refresh/close handling.
This is not yet a continuous or full-frame-rate preview.

Use the same kernel, configuration, colour pattern and cold boot
procedure as U13C, with PPC and Paula disabled.

    C:C790Probe RESTARTDRAW > RAM:CM5-U13D.txt
    Copy RAM:CM5-U13D.txt RetroNFS:CM5-U13D.txt

Expect eight frames, seven completed copies, seven completed draw
callbacks, valid snapshots and both final byte matches. Do not retry
after failure or attempt additional captures in the same boot.

### CM5-U13E: Sustained bounded RTG updates

U13D hardware completed eight captures and seven private copies and
RTG updates, each reporting all 415440 pixels at 720x577. Both final
slots matched their snapshots and all guards and tails were intact.

RESTARTLIVE uses the same ownership checks for 120 single-shot
captures and 119 full-frame updates, skipping the initial partial
frame. Two reusable private CPU slots replace the seven-frame
archive; no new descriptor is queued until the preceding copy and
draw finish and ownership is revalidated. Validate every private
snapshot's changed rows and untouched tail while converting BGR to
RGB and computing its full-slot hash in one pass. Preserve all 119
hashes and draw counts; compare the two final stopped slots against
their independently retained snapshots.

LIVE_DRAW_STATS reports adjacent frame hash changes, full pixel
updates, and coarse AmigaDOS wall-clock timing (50 ticks/second).
Capture time includes setup and stop but not final memory validation
or the interactive window lifetime. Copy and draw timing are subsets
of that interval; draw timing includes conversion and validation.
Clock jumps can invalidate timing. The resulting throughput is
the bounded diagnostic's update rate, not the incoming video rate:
source frames can be skipped while no descriptor is queued.
A successful public RTG update does not establish visible scanout
when the Workbench is obscured. No automatic screen switching while
capturing or concurrent DMA/CPU access is introduced.

Keep the same kernel, configuration and native PAL colour pattern
as U13D, with Paula and PPC disabled. Cold power-cycle before the
test. Move the native pointer during capture, if visible, to test
changing images without changing the source mode.

    C:C790Probe RESTARTLIVE > RAM:CM5-U13E.txt
    Copy RAM:CM5-U13E.txt RetroNFS:CM5-U13E.txt

Expect 120 captures, 119 completed copies and draws, drain slot
counts 59/60, valid final snapshots, zero guard/tail changes, both
final byte matches, and a stopped/muted channel. Adjacent hash
changes establish observed motion; zero changes leave motion
unverified. Do not retry after failure without a cold boot.
No raw export or PCIe configuration writes.

### CM5-U13F: Bounded private-snapshot rendering pipeline

U13E hardware completed 120 captures and 119 RTG updates at 720x577,
with 117 of 118 adjacent hashes changing during pointer movement.
Both final snapshots matched and all guards/tails were intact.
Measured capture interval: 477 ticks at 50 Hz (9.54 s), approximately
12.47 updates/s. A separate static black 800x601 run also completed.

RESTARTPIPE preserves the 120-frame limit, the single-shot alternate
descriptor queue and both stopped-slot comparisons. The completed
DMA slot is still copied only after exact full-frame completion,
before the next descriptor is queued. After queueing the next
descriptor, convert and draw the previous **private CPU snapshot**
while the receiver may be active. Never read or write either DMA slot
in that callback. The final snapshot is drawn in the existing
completed-state path. No new threads, interrupt changes or concurrent
DMA-slot CPU access. Validate active state, mapping, descriptor fields,
error flags and permitted pointer range on both sides of the callback;
the normal fresh ACK, exact terminal and frame/line counter checks
still qualify each new capture before any copy.

PIPELINE attempts/complete count the 118 callbacks after another
descriptor is queued. pending_before counts those starting without
FE_ACK; ack_during counts the subset that observed FE_ACK afterwards.
These are overlap opportunities and completion observations, not proof
of the precise instant the DMA engine wrote pixels. The final draw is
not included in PIPELINE. No automatic foreground switch or file
writes during capture are added. Keep existing U13E command available
as a sequential reference. Retain all of its timing and hash evidence.

Same kernel and configuration as U13E; cold power-cycle before the
test, Paula and PPC disabled. Start from RTG Workbench and use:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTPIPE >RAM:CM5-U13F.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer until the final RTG preview opens. Close it
and copy RAM:CM5-U13F.txt to RetroNFS:CM5-U13F.txt. Expect 120 frames,
119 copies/draws, 118 pipeline callbacks, motion, both byte matches,
zero tail/guard changes and stopped/muted state. Any failure requires
a cold boot before further experiments. No raw export expected.

### CM5-U13G: Aligned 32-bit private snapshot copies

U13F hardware completed 120 captures, 119 draws and 118 pipeline
callbacks at 720x577. Every intermediate draw began with a capture
pending and none observed FE_ACK during the draw. All 118 adjacent
hashes changed. Final stopped slots and snapshots matched, and guards
and tails were intact. Capture interval was 412 ticks at 50 Hz
(8.24 s, 14.44 updates/s); copy time was 119 ticks and draw time 109
ticks. This is approximately 15.8% higher throughput than U13E.

RESTARTFAST shares RESTARTPIPE's exact DMA sequencing, error checks,
memory bounds and rendering. Change only the completed-slot copy
from volatile byte reads to aligned volatile 32-bit reads and
native-order 32-bit stores into the independent CPU allocation.
No endian swap is performed: the old and new copies must produce
the same byte sequence on the same host. Reject misaligned,
overlapping or incorrect-length copies; check alignment before arming.
Do not read outside the entire reserved slot, including its sentinel
tail. The existing final byte-wise comparisons remain independent
of the word copy implementation, and all per-frame validations
and hashes are retained. The older byte-copy command RESTARTPIPE
remains available as the reference. WORD_COPY reports completed
slot copies, bytes per slot and the load width.

The test does not change the source geometry, deinterlace, alter
hardware registers or switch the foreground while capturing.
Any observed alternating-line pointer displacement may be due to
source field timing; do not conclude that it is DMA tearing on the
basis of that artifact alone.

Keep the U13F boot configuration and kernel, Paula and PPC disabled.
Cold power-cycle, run from RTG Workbench:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTFAST >RAM:CM5-U13G.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer until the final RTG preview opens. Close it
and copy RAM:CM5-U13G.txt to RetroNFS:CM5-U13G.txt. Expect 119 word
copies, 118 pipeline callbacks, 120 captures, 119 draws, both final
byte matches, zero tail/guard changes and stopped/muted state.
Compare copy and total capture time against U13F. No raw export.

### CM5-U13H: Fine-grained phase timing

U13G hardware completed 119 word copies and RTG draws, 118 pipeline
callbacks and 117 changing adjacent hashes. Both byte matches and
guard/tail checks passed, with clear video and reported pointer
combing. The measured total interval fell from 8.24 to 6.02 seconds
(19.77 updates/s). The coarse DOS counters reported 119 copy ticks
and zero draw ticks; the latter cannot mean zero rendering work.
Do not attribute the entire speedup to a specific phase using those
per-call quantized measurements.

RESTARTTIMED runs the identical U13G word-copy pipeline, additionally
opening timer.device using a private request before arming and
reading its public V36 ReadEClock function. No submitted timer I/O
or direct clock register access. RESTARTTIMEDBYTE is identical
except that it uses U13F's byte copying. Both commands keep the
existing coarse measurements. ECLOCK reports validity and frequency;
ECLOCK_PHASE reports count, accumulated, minimum and maximum ticks,
and zero-length samples for the complete capture interval, copying,
conversion/validation and paint separately. Divide ticks by the
reported frequency to obtain seconds. Account for the timer call
overhead and possible clock emulation details; phases may overlap
the receiver activity. Invalid or unavailable E-Clock measurements
do not authorize new capture paths; coarse timing remains available.

Keep the same kernel and configuration, Paula and PPC disabled.
Cold power-cycle for each run. Start from RTG Workbench:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTTIMED >RAM:CM5-U13H.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer until the final RTG preview opens. Close it
and copy RAM:CM5-U13H.txt to RetroNFS:CM5-U13H.txt. Optionally repeat
after a cold boot with RESTARTTIMEDBYTE and CM5-U13H-byte.txt. Expect
120 captures, 119 draws/copies, 118 pipeline callbacks, both final
byte matches and zero guard/tail changes; valid E-Clock evidence has
one capture interval and 119 samples per copy/convert/paint phase.
No raw export or display/capture scheduling changes.

### CM5-U13I: Short completion polling

U13H hardware, both at 709379 E-Clock ticks/s: byte copy took 8.310 s
(14.32 displayed updates/s), word copy 6.049 s (19.67 updates/s).
Mean word copy 4.00 ms, conversion/validation 9.59 ms and paint 0.81 ms;
remaining 36.44 ms/update includes setup, receiver waits and other
work. This does not isolate the receiver wait itself.

RESTARTMICRO opts into the same 120-frame pipeline and 32-bit copy
as RESTARTTIMED, but opens timer.device UNIT_MICROHZ rather than
UNIT_VBLANK. Only the fresh completion wait changes: check immediately
in bursts of 16 reads, then yield using a private synchronous 1000 us
TR_ADDREQUEST. Check a 200 ms E-Clock deadline before/after each sleep
and on ACK, plus a separate 200-burst cap. This assumes timer.device
returns from synchronous requests; it is not an interrupt watchdog.
No busy-spin over the entire interval, no new DMA mechanism, no
changes to bridge/settling delays, buffer ownership, or stop/mute.
A timer error, invalid clock, deadline or poll cap takes the existing
failed capture cleanup path. Missing timer prevents arming. Earlier
commands retain their original polling behaviour.

SHORT_POLL reports sleep count, requested duration and deadline.
ECLOCK_PHASE name=wait measures each successful ACK wait (120 samples
including the initial partial frame), independent of conversion/paint.
Actual resolution and latency depend on the target timer.device.
No change to the kernel, overlay or config.txt. Keep Paula/PPC off.
Cold power-cycle, run from RTG Workbench:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTMICRO >RAM:CM5-U13I.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer until the final preview, close it, and copy
RAM:CM5-U13I.txt to RetroNFS:CM5-U13I.txt. Expected safety evidence
is unchanged: 120 captures, 119 complete copies/draws, 118 pipeline
callbacks, both final snapshot matches, zero tail/guard changes and
confirmed stop/mute. Measure performance rather than require a fixed
frame rate; no input timing changes in this stage.

### CM5-U13J: Qualified early queue and overlapping slot copy

U13I hardware passed 120 captures, 119 complete draws/copies, 118
pipeline callbacks, both stopped-slot byte matches and all guards.
At 709379 E-Clock ticks/s the measured run was 5.492 s (21.67
displayed updates/s), 10.1 percent faster than U13H word copy.
Mean completion wait 23.51 ms; longest 39.18 ms. The raw source
cadence in the earlier isolated U9A boot test was about 51.08 Hz.
The measured interval includes setup and shutdown, and waits alone
do not establish the number of skipped source frames.

RESTARTHANDOFF retains RESTARTMICRO's 32-bit copies, 120-frame
limit, private conversion and RTG preview, fresh ACK requirements
and synchronous microsecond polling. Before copying a fully proved
old slot, clear the completed ACK and queue the other known slot.
Neither slot is moved or enlarged. A retained old terminal is not
proof: wait for a new-slot pointer with valid line/frame evidence,
or an exact fresh full-frame ACK. Revalidate immediately before
copying; only read the old slot, never the active new one.
Validate progress, address, ACK state, channel/descriptor and
mapping around copy and private draw. A completed ACK cannot
disappear and observed progress cannot regress. No third descriptor
until the copy/draw has returned and the usual exact completion
checks pass. The final slot is consumed using the original completed
descriptor path. No new PCIe writes, AUTO_ARM, new DMA destinations,
bridge settings or display mode changes. Shared aperture risks remain.

The ownership wait and subsequent ACK wait each have the U13I
200 ms E-Clock deadline and independent 200-burst cap; both assume
the synchronous timer request returns. A failure goes through
the existing stop/mute path. The earlier opt-in commands are unchanged.

HANDOFF reports 118 attempts and completions, pending vs already-ACK
at copy start and ACK during copy, and ownership poll totals.
ECLOCK_PHASE name=handoff records 118 separate ownership wait
measurements (zero time is possible for immediate readback).
The 120 ACK wait samples exclude the handoff/copy/draw interval;
capture ticks still include all phases. No fixed FPS requirement.

Keep the same kernel, config, overlays and Paula/PPC-disabled setup.
Cold power-cycle, run from RTG Workbench:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTHANDOFF >RAM:CM5-U13J.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer until the final RTG preview. Close it and
copy RAM:CM5-U13J.txt to RetroNFS:CM5-U13J.txt. Expect 120 captures,
119 word copies/draws, 118 proved handoffs and pipeline callbacks,
both final snapshot byte matches, zero tail/guard changes and
confirmed stop/mute. Pending plus already-ACK should sum to 118.
This is still a bounded diagnostic, not continuous scanout or a
production driver; no kernel changes and no raw export.

### CM5-U13K: Finer completion polling and measured rearm cadence

U13J hardware completed 120 captures, 119 draws and 118 handoffs,
with both slot matches and no guard damage. The elapsed 5.491 s
was effectively unchanged from U13I. The mean ownership wait was
20.18 ms and the mean separate completion wait was 3.77 ms.
Frame hashes changed, but do not identify a visible mouse pointer.

RESTARTQUICK retains the U13J ownership wait at 1000 us and
requests 250 us sleeps only while waiting for completion ACK.
The independent completion cap is 800 bursts; the 200 ms E-Clock
deadline and 200-burst ownership cap remain. The actual delay
depends on timer.device scheduling. No change to DMA descriptors,
bridge timing, mapping checks, ownership proofs or stop behavior.
Existing commands retain their existing timing and limits.

Two additional E-Clock statistics describe the observed ACK-to-ACK
interval and the interval from observed ACK to return of the next
descriptor low-address write (119 samples each). The latter includes
software and validation overhead, not proof of hardware latch timing.
These intervals overlap other reported phases; do not add them to
capture time. The first ACK has no preceding gap and the last ACK
has no requeue. A failed clock callback stops capture safely.

Keep the same kernel, overlays and config. Cold power-cycle and
run from RTG Workbench:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTQUICK >RAM:CM5-U13K.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer over the center of the color bars until
the final preview. Close the preview and copy RAM:CM5-U13K.txt
to RetroNFS:CM5-U13K.txt. Expect the same safety and frame counts
as U13J plus 119 ACK gaps and 119 rearm observations. No required
FPS improvement; the measurements determine the next optimization.

### CM5-U13L: Bounded immediate completion polling

U13K hardware passed with a visibly moving (combed) pointer.
119 observed ACK gaps averaged 39.16 ms (38.49–39.90 ms);
mean ACK observation-to-queue return was 82.5 us, with a
maximum of 744 us. This cadence is about half the isolated
boot-time rate of 51.08 Hz. It is consistent with missing every
other source frame, not proof of the particular hardware cause.

RESTARTSPIN replaces only completion sleeps with immediately
repeated, bounded bursts. Each burst checks the E-Clock deadline
(200 ms), the unchanged mapping and the channel error status.
The independent cap is 20000 bursts even with a stalled E-Clock;
the existing 800-burst cap for RESTARTQUICK is unchanged.
There is no timer sleep or explicit task switch between completion
polls, but interrupts and normal scheduling remain enabled.
Handoff remains at the original 1000 us sleep and 200-burst cap,
with the same ownership proofs and copy/draw path. No new DMA
settings, destinations, interrupt masking or PCIe writes.

This is a diagnostic tradeoff: higher guest CPU use during a
120-frame run is expected; it is not the final driver policy.
SPIN_POLL records completion bursts; SHORT_POLL sleeps now counts
only ownership waits. The previous timing and result fields remain.
Compare ACK-gap and rearm timing to U13K.

Keep the same kernel, config, overlays and Paula/PPC-disabled setup.
Cold power-cycle, run from RTG Workbench:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTSPIN >RAM:CM5-U13L.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer over the bars; close the final preview
and copy RAM:CM5-U13L.txt to RetroNFS:CM5-U13L.txt.

### CM5-U13M: Capture-only guest cadence control

U13L hardware passed with 120 captures and 119 draws. Its mean
ACK interval was 39.16 ms, unchanged from U13K. Eliminating
completion sleeps did not improve cadence. The mean observed
rearm time was 87.7 us. Earlier boot-only U9A captured at 51.08 Hz.

RESTARTCADENCE uses the same shared-aperture, bounded manual
120-frame capture sequence and immediate completion polling as
RESTARTSPIN, but has no in-flight memory consumer, copy, handoff,
conversion, RTG window or drawing. It retains the full mapping,
fresh ACK, frame counter, address and descriptor checks before
every requeue, never changes PCIe configuration or uses AUTO_ARM.
After confirmed stop and mute, verify both slots' complete rows,
tails, guards and stable hashes. No export or preview. ACK-gap
and rearm measurements retain the same meanings. Copy/convert/
paint sample counts and timer sleeps must all be zero.
No independent snapshot comparisons are possible in this mode.

Keep the same kernel and configuration. Cold power-cycle.
From RTG Workbench run:

    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTCADENCE >RAM:CM5-U13M.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Wait at least 30 seconds; manually close MultiView and copy
RAM:CM5-U13M.txt to RetroNFS:CM5-U13M.txt. No live preview is
expected. Require 120 captures, 119 requeues, 60 frames per slot,
119 ACK gaps and rearm measurements, zero guard/tail changes,
confirmed stop/mute and CADENCE_STOP verified=1.

### CM5-U13N: ACK observation and low-address requeue

U13M passed capture-only: 120 frames, 119 requeues, 60 frames
per slot, stopped verification, no live reads/draws or sleeps.
Mean ACK gap 39.16 ms, mean checked-ACK-to-requeue 78.9 us.
The rate did not improve without the preview.

RESTARTEDGE uses the U13M no-consumer path, but observes the
first FE_ACK before the full mapping check. Record raw_check
(120 samples, observation to checked ACK) and raw_rearm
(119 samples, observation to next descriptor write return).
Keep the existing measured checked-ACK-to-requeue interval.
Also read the existing bridge input timing registers before
capture and after a successful stopped check, outside timing.

For requeues only, leave the already checked length, stride
and high address unchanged. Both slots must have identical
high address; their original bounds and exact pre/post-clear
descriptor and mapping checks remain mandatory. Write only
the new low address, then retain all previous post-write,
completion and stop checks. If hardware requires full descriptor
rewrites, the normal fail-closed paths apply; no retry.
The first arm and all earlier commands are unchanged.

Same kernel/config; cold power-cycle. From RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTEDGE >RAM:CM5-U13N.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Wait 45 seconds, manually quit MultiView and copy RAM log
to RetroNFS:CM5-U13N.txt. No preview is expected.

### CM5-U13O: receiver progress timing

U13N confirmed stable input lock at 720x577, interval 196 x 0.1 ms
(approximately 51 Hz), while ACK spacing remained 39.16 ms.
Raw ACK to low-address requeue averaged about 108 us. No preview,
no sleeps and three fewer descriptor writes did not change cadence.

RESTARTPHASE keeps U13N's exact DMA write/validation protocol.
For queued frames only, sample DEBUG and both address words once
per pending polling burst. Record first observed partial line
counter advance and separately first observed in-slot pointer
strictly beyond the base and before the terminal. Time each from
the descriptor write return and to the first observed ACK.
These are sampled observations, not proof of actual CSI start
or CPU ownership. Missing observations are counted independently
rather than inventing times; the complete frame checks remain
mandatory. Ignore the initial partial frame for these phases.
No changes to mapping, descriptor writes, buffer ownership,
preview, source mode or AUTO_ARM. Same kernel and overlay.

Cold power-cycle, run from RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTPHASE >RAM:CM5-U13O.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Wait 45 seconds, manually quit MultiView and copy RAM log
to RetroNFS:CM5-U13O.txt. No preview is expected.

### CM5-U13P: isolated rearm delay sweep

U13O measured 20.14 ms from next descriptor write to first line
advance and 18.90 ms from line advance to raw ACK (119/119).
The stable 19.5–19.6 ms input period and 39.16 ms completion
spacing indicate one missed start rather than slow capture.
U8F/U9A native boot captured at 19.58 ms spacing with rearm
at most 21 us. To test whether the approximately 100 us guest
rearm time exceeds the receiver's window, add a delay to that
already qualified isolated native loop, not the shared guest
DMA path.

Opt in with c790-boot-rearm-sweep alongside the existing
full-resolution endurance pipeline overlays. The 240-frame
run is divided into six consecutive 40-frame blocks:
0, 25, 50, 100, 200, 0 us added after the prior ACK and
BEFORE existing validation and requeue. The first frame has
no preceding measured gap, so bin counts are 39/40/40/40/40/40.
Report actual ACK-to-write and ACK-to-ACK timing (min/max/sum)
and count of gaps <=25 ms in each block. The final zero-delay
block tests recovery. This adds no destinations, mapping
changes, AUTO_ARM, new CPU ownership or relaxed gates.
The separate result property is marked complete only after
the full normal memory, display and isolation checks pass.
The old frame report ABI and all guest capture modes stay
unchanged. Without the overlay no delay or sampling is added.

Rebuild/install kernel, compile new overlay, and update
C790Probe. Keep existing boot configuration, add
dtoverlay=c790-boot-rearm-sweep. Cold power-cycle and let
the normal boot preview complete; no manual native screen
test is needed. From AmigaOS run:
    C:C790Probe DMAAUDIT > RAM:CM5-U13P.txt
    Copy RAM:CM5-U13P.txt RetroNFS:CM5-U13P.txt

Remove the sweep overlay to restore undelayed native capture.
PPC and Paula remain disabled for this experiment.

### CM5-U13Q: compact guest rearm

U13P isolated the deadline: 21 and 46 us rearm sustained
19.58 ms spacing, while 71/121/221 us doubled it. Returning
to 21 us immediately recovered full cadence. The guest U13O
rearm was about 118 us. Test a narrower guest critical path
before introducing a native runtime service.

RESTARTREARM is capture-only, uses the existing 120-frame
spin and low-address-only requeue policy, and removes the
duplicate pre-clear mapping audit and latch snapshot.
The prior post-ACK mapping audit and exact completion proof
remain mandatory (including static fields on the first frame).
No consumer intervenes. Re-read status before acknowledging;
retain the full post-clear descriptor, channel and mapping
checks before the next address write, and the post-write checks.
No changes to DMA writes, ranges, buffer access, bridge,
kernel, or existing RESTARTEDGE/RESTARTPHASE behavior.

Remove c790-boot-rearm-sweep from config.txt, retain all other
existing configuration, and update C790Probe. Cold power-cycle.
From RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTREARM >RAM:CM5-U13Q.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Wait 45 seconds, manually quit MultiView and copy RAM log
to RetroNFS:CM5-U13Q.txt. No preview is expected.

### CM5-U14A: queue the second descriptor during frame start

U13Q retained clean memory at half cadence, even after removing a
redundant post-ACK mapping audit. Follow the RP1 Linux CFE driver's
double-buffered CSI2 descriptor sequence instead of attempting to beat
the narrow post-ACK deadline: queue LENGTH, STRIDE, ADDR1, then ADDR0
during frame reception. Unlike the sustained stream in Linux, this
diagnostic submits only one additional descriptor, after observing FS
and a progressing slot0 address with no FE/ACK/error. Recheck status
immediately before ADDR0. No AUTO_ARM, IRQ, PCIe/BME or kernel changes.

Both completions must independently match exact terminal addresses and
frame/line counter deltas. The first frame may be partial, the second
must be full. No consumer is called; both reserved slots and guards
are checked only after DMA stop and bridge mute. Failure stops rather
than requeueing; a cold power-cycle is required for another attempt.
A successful pair is a feasibility test, not yet proof of sustained
full-rate capture. A missing FS, retained pointer, or racing EOF is
not permission to relax ownership checks.

Keep the U13Q configuration; replace only C790Probe. Cold power-cycle.
From RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTEARLY >RAM:CM5-U14A.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Wait 45 seconds, manually quit MultiView and copy RAM log
to RetroNFS:CM5-U14A.txt. No preview or raw file is expected.

### CM5-U14B: bounded early-queued cadence

U14A observed two independent completions 13,881 E-Clock ticks apart
at 709,379 ticks/s (19.57 ms), with guards and both slot tails clean.
Extend the same opt-in sequence to 120 frames with no live CPU readers
or rendering. Keep RESTARTEARLY unchanged for two-frame comparison.
RESTARTEARLYLONG submits 119 following descriptors during reception,
alternating the two known slots only after prior exact completion.
Clear each consumed FS while FE/ACK are still absent and verify the
clear; clear FE/ACK after completion without touching a possible new FS.
Each queue requires a fresh FS and an in-slot advancing pointer.
All subsequent frames must prove full height, exact terminal and
counter deltas, including wrap. Stop after the last ACK without
submitting another address. Retain the usual stopped-slot, tail and
guard checks. No new kernel, overlay or PCIe settings.

Keep U14A config.txt, install the new C790Probe, cold power-cycle.
From RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTEARLYLONG >RAM:CM5-U14B.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Wait 45 seconds, manually quit MultiView and copy RAM log
to RetroNFS:CM5-U14B.txt. No preview or raw file is expected.
A pass requires 120 captures, 119 early queues and FS clears,
60 completions per slot, and clean post-stop guards and tails.
Use the ACK gap distribution to assess sustained cadence, not merely
successful completion. This remains a capture-only qualification.

### CM5-U14C: copy completed frames before early reuse

U14B captured 120 frames with 119 queues and FS clears, 60 frames
per slot, clean memory, and an average 19.58 ms ACK interval.
RESTARTEARLYCOPY extends this bounded stream with 118 concurrent
copies of frames 2 through 119, plus a final copy of frame 120
after its ACK. Ignore the initial partial frame. Before copying
a completed slot, require the other slot to have fresh FS, an
in-range advancing pointer, and no completion/error. No following
descriptor has yet been queued, so the completed slot cannot be
reused by DMA during the copy. Revalidate after the callback;
if the active frame completed or state changed unexpectedly,
stop without submitting another descriptor.

Use two aligned private rolling snapshots, longword copy and a
private word-based row presence/tail check. These checks do not
prove fresh pixels in every frame; independently compare the
last two snapshots byte-for-byte to the stopped DMA slots.
Report copy and verification timings separately. No conversion,
preview, rendering, raw file, PCIe/BME, kernel or overlay changes.

Keep U14B config.txt, install C790Probe, cold power-cycle.
From RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTEARLYCOPY >RAM:CM5-U14C.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Wait 45 seconds, manually quit MultiView and copy RAM log
to RetroNFS:CM5-U14C.txt. Require 120 captures, 119 queues and
FS clears, 118 in-flight copies, 119 checked snapshots and two
stopped-slot matches. Check ACK spacing independently.

### CM5-U14D: convert private snapshots after early requeue

RESTARTEARLYRGB preserves the U14C exclusive copy and presence/tail
validation before descriptor reuse. After queuing and clearing FS,
convert the copied BGR888 frame into a separate private packed RGB888
buffer. No live DMA reads during conversion; no display calls. Require
the current slot pointer and counters to remain consistent, including
an exact terminal if ACK occurs during conversion. The final frame is
converted after its exclusive completion. Independently compare both
final RGB buffers to the raw snapshots after stopping.

Use the U14C configuration and replace only C790Probe. Cold power-cycle.
Run the same delayed PAL MultiView test with RESTARTEARLYRGB and capture
CM5-U14D.txt. Require 120 captures, 119 queues, copies, checked snapshots
and conversions, 118 conversion overlaps, no live paint, both raw and
RGB stopped matches, and valid EClock timings. ACK during private
conversion is allowed; ACK during the pre-requeue copy is not.

### CM5-U14E: present private RGB frames after early requeue

U14D hardware passed 120 captures, 119 copies and conversions, 118
overlaps and both raw/RGB final matches. Mean conversion was 0.93 ms,
maximum 1.67 ms; mean ACK gap remained 19.58 ms (51.08 frames/s).

RESTARTEARLYVIEW uses the same early stream and ownership gates as
RESTARTEARLYRGB, with a pre-opened background RTG Workbench window.
After private conversion, submit only its packed RGB allocation to
the existing CyberGraphX painter. Require successful full-pixel
submission; cancellation or short draw stops the bounded run. Retain
the exact ACK, slot and progress gates around the combined callback.
No display access to a DMA slot. Count and time conversion and paint
separately. After both stopped raw/RGB comparisons and guard checks
pass, bring the final private frame to the front for inspection.
Presentation submissions are not a measurement of actual scanout.

Same boot config, overlays and kernel as U14D, Paula/PPC disabled.
Install C790Probe, cold power-cycle, run from RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTEARLYVIEW >RAM:CM5-U14E.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer until the final RTG preview opens. Close the
preview before exporting the RAM log to RetroNFS:CM5-U14E.txt.
If no preview opens, wait 45 seconds, manually quit MultiView and
export the failure log; cold power-cycle before retrying.
Expect 120 captures, 119 copies, conversions and full-size paint
submissions, 118 overlapping callbacks, clean stop and both matches.

### CM5-U14F: sustained bounded RTG capture

U14E hardware completed 120 captures, 119 complete RTG submissions,
119 full copies/conversions and both stopped-slot matches. Mean
ACK gap 19.58 ms (51.08 frames/s); mean paint 0.82 ms.

RESTARTEARLYSTRESS extends the same opt-in pipeline to 1200 frames,
using the same two DMA slots and two private raw/RGB buffers.
No per-frame array growth; the trace still retains only the final
seven entries. All copy/queue/ACK/guard/geometry checks are unchanged.
A separate cooperative 60-second run deadline is checked at polling
boundaries and on completion; it cannot interrupt a blocked library
call. The ordinary 120-frame command remains unchanged. This is
not yet a continuous kernel service. No kernel/overlay, PCIe or BME
changes.

Keep the same config and disabled Paula/PPC. Cold power-cycle.
From RTG Workbench:
    Echo "Wait 15" >RAM:C790Test
    Echo "C:C790Probe RESTARTEARLYSTRESS >RAM:CM5-U14F.txt" >>RAM:C790Test
    Run >NIL: Execute RAM:C790Test
    SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN

Move the native pointer during the run, until the final RTG preview
opens (about 24 seconds after capture starts, plus setup/checks).
Close it and copy RAM:CM5-U14F.txt to RetroNFS:CM5-U14F.txt.
If no preview opens, wait 90 seconds, quit MultiView and export
the log; power-cycle before retrying. Require 1200 frames,
1199 queues/copies/conversions/paints, 1198 overlaps, 600 captures
per slot, clean stop, both raw and RGB matches, valid timing and
multiple counter wraps. No raw export.

### CM5-U14F.1: preserve terminal evidence at the ACK edge

U14F hardware stopped at frame 37: 36 validated frames, 35 copied and
painted, 578 lines at ADDR 00000001:03b28086 instead of the expected
577-line slot0 terminal 00000001:03b23046. The pointer was one line
into slot1; final stop/mute and both memory guards were clean.

For RESTARTEARLYSTRESS only, sample DEBUG, ADDR and DEBUG again as
soon as ACK is observed, before mapping revalidation and EClock
callbacks. Require matching DEBUG samples and asserted ACK/FE
without errors throughout observation. Retain the original exact
terminal, geometry, mapping and counter validation, including
the final stopped comparisons. If the terminal was already missed,
stop rather than reconstruct it from subsequent pointer progress.
No scheduling guarantees; a guest-side polling delay can still
miss the edge. ACK_EDGE reports samples and incoherent observations.

Same kernel, overlays and config. Repeat the 1200-frame hardware
test with the updated C790Probe. Require ACK_EDGE samples=1200
unstable=0 in addition to U14F's original success checks.

### CM5-U15A: native ARM capture-only early queue

The U14F.1 guest stress run stopped at 31 validated frames, with
consistent (not torn) ACK-edge registers already two lines into the
next slot. Both guard and tail scans were clean. Instead of further
guest polling changes, qualify the early-queue scheduler on the ARM
side, entirely inside the existing isolated boot experiment, before
the PiStorm guest runs. New combined c790-boot-native-early overlay
sets the required reservation, aperture, preflight and frame markers.
Do not combine with other C790, Unicam, Paula or PPC configurations.
No output framebuffer, guest capture, or CPU DMA-slot reads with BME
enabled. No new aperture or descriptor regions are introduced.

After the same four-frame positively qualified burst and blocked-BME
fill of the two slots, submit 1200 alternating descriptors, queue
only after fresh FS and in-slot progress, clear FS independently,
and require exact terminal ACK, independent 16-bit counter deltas
and stable DEBUG around the address sample. Bound each phase by
100 ms and 20000 polls, and the complete native stream by 60 s.
Abort rather than infer a missed terminal. Existing stop/mute,
isolation restoration, guard and tail scan remain mandatory. A
failure that cannot satisfy existing containment may halt boot;
cold power-cycle before subsequent experiments.

Report version 8 uses the same 102-cell diagnostic format but is
deliberately excluded from the guest export/restart qualification.
Read with C790Probe DMAAUDIT after cold boot. Expect version 8,
prepared=1, attempted=1200 completed=1200 fault=0, full rows in
both slots, zero guards/tails, muted/stopped, original PCIe
configuration restored. No MultiView or final native preview.
This is a native boot timing test, not yet a runtime display service.

### CM5-U15A.1: short native trial and pre-isolation diagnostics

U15A did not reach the Amiga early startup menu; removing the
overlay restored normal boot. This establishes the opt-in path as
the trigger, not the precise failing operation. Preserve containment
and qualify eight frames first (report version 9, same 102 cells,
diagnostic-only). Version 8 remains the 1200-frame host model.
Build with CM5_BOOT_TRACE=ON for this hardware test. Initialize the
existing splash trace before narrowing PCIe, after the layout check.
Log positive/negative controls, bridge and PHY entry, burst completion,
native stream entry and result. No printing within the native stream;
on rejection block mastering and record a register snapshot only with
the known disabled mapping. Keep fatal containment unchanged. If boot
halts, photograph the Pi HDMI trace before removing the overlay and
cold rebooting. Do not treat failure snapshots as validated frames.
Native startup fault codes 21–25 distinguish disabled-window/field
validation, previous pointer/debug, event clear, enabled-window
validation and initial descriptor latch. The post-block failure
snapshot may have advanced from the precise rejection edge.

### CM5-U15A.2: intermediate native capture qualification

U15A.1 hardware completed 8/8 at 720x577 (19,576–19,581 us
inter-frame gaps), both full slots unchanged in geometry, zero
guard/tail errors, successful mute/stop and restored PCIe. Extend
only the run length to 120 frames (report version 10, still
diagnostic-only, same 102 cells). At 577 lines this crosses the
16-bit CSI line counter once and exceeds the earlier guest observed
31-frame failure. Retain the same boot trace, isolated aperture,
capture rules and fatal containment. Report version 8 (1200) and
9 (8) remain covered by host tests. No overlay or guest capture
changes. Cold boot and DMAAUDIT, expecting 120/120, 119 gaps,
full rows, zero faults and restored isolation.

### CM5-U15A.3: full native capture endurance

U15A.2 hardware completed 120/120 at 720x577, with 119 intervals
of 19,573–19,584 us, line-counter wrap, no faults, clean slot
tails and guards, successful mute/stop and restored PCIe.
Return to the original 1200-frame native test (report version 8,
same 102 cells, diagnostic-only). Keep the U15A.1 early trace
and extend its time limit to 90 seconds only for the explicit
native boot experiment; post-init tracing remains 30 seconds.
No changes to capture scheduling, safety gates, deadlines or
overlay. Host tests now exercise both near-wrap and observed
hardware initial counter seeds at all three run lengths.
Cold boot, DMAAUDIT, require 1200/1200, 1199 intervals, complete
slot rows, zero faults and restored isolation.

### CM5-U15A.4 — retain frame-start rejection evidence

U15A.3 stopped after 383 completions. Fault 11 covered several
conditions and the later blocked-master snapshot cannot distinguish
them. Retain the actual sampled values on rejection. FS valid=0
means no current sample, 1 means STATUS only, 2 includes DEBUG and
pointer. FS faults: 110 deadline, 111 CSI error, 112 premature
FE/ACK, 113 line delta, 114 frame delta, 115 pointer range,
116 poll exhaustion. The separate post-block readings can differ.
No extra CSI reads in the loop. Preserve the 1200-frame target,
stop/mute, aperture checks and fatal halt. Photograph the CM5 trace
if halted and disable the overlay before recovery.

### CM5-U15B — native private snapshots

The U15A.4 hardware run completed 1200 frames with 1199 intervals
of 19574–19583 us. The earlier frame-start rejection remains
unexplained. Keep its diagnostics and independent capture-only mode.
For the new experiment replace c790-boot-native-early with the single
combined c790-boot-native-copy overlay. No display or guest restart.
Report 10 plus Native copy result=0 copies=120 verified=2 expected.

Copy completed full BGR888 pixels into two alternating kernel buffers
before requeue. The first 119 copies overlap only with the opposite
armed slot. The final copy follows BME disable. Verify each tail
during copy, then rehash the last pair against the private copy hashes
and stopped full-slot scans after PCIe restoration. Free before guest
startup. Copy result 1 means not ready, 2 allocation failure, 3 incomplete
or failed verification. Fault 120 is an in-stream copy or ownership
failure, 121 post-copy deadline/status/mapping, 122 final copy.
Cold power-cycle for testing. If halted photograph the HDMI trace and
disable the copy overlay on the SD card before recovery.

### CM5-U15C stopped snapshot presentation

Replace c790-boot-native-copy with the single c790-boot-native-view overlay.
After the same 120-frame trial, require PCIe restoration and both private
hash checks. Draw each final snapshot to the verified RGB565 splash and
read it back before drawing the next. Hold the last verified image for
three seconds. Display work is outside capture. No guest launch is needed.
DMAAUDIT reports Native view result=0 drawn=2 verified=2 on success.
Results 1 through 4 indicate missing prerequisites, draw failure, readback
failure and timing failure respectively. Draw includes source verification
and the store barrier. Readback is timed separately. If halted, photograph
the trace and disable the view overlay before a cold power-cycle.

### CM5-U15D alternating boot presentation

Replace c790-boot-native-view with c790-boot-native-half alone. Keep PPC
off. Cold boot and watch HDMI during the 120-frame trial. Completions
1,3,...,119 copy slot 0 into private storage. Completions 2,4,...,118
check slot 1's unused tail and draw the preceding private image. The
last completion copies slot 1 after bus mastering stops. Verify both
final copies against the stopped scan after isolation restoration.
No framebuffer readback or hold delay during this trial. The boot trace
may overwrite the last image. On halt photograph the trace and remove
the half overlay before cycling power.

DMAAUDIT expects Native half result=0 drawn=59 and Native copy result=0
copies=61 verified=2. Half result 1 means prerequisites missing, 2 means
incomplete or failed verification. max_draw_us includes the slot tail
scan and store barrier. changes counts consecutive output hash changes.
A static source can give zero changes. Draw hashes describe CPU output,
not physical scanout. The test ends before guest startup.

### CM5-U15E same-boot copy comparison

Keep the native-half overlay and U15D display schedule. The 60 in-flight
copies from slot 0 alternate the reference routine with grouped 64-bit
loads. Both check the tail and hash the same payload in byte order.
Slot 1's final copy runs after BME is off and is excluded from both sets.
The version 2 half report appends reference and grouped count, sum and
maximum in microseconds followed by fallback count and final copy time.
Expect 30 samples per path, zero fallbacks, 59 draws and two verified
private buffers. An unaligned grouped request uses the reference path
and is counted there. Compare averages and maxima on the CM5. No change
to the capture deadline, frame count, ownership or draw algorithm.

### CM5-U15F full-rate boot trial

Replace c790-boot-native-half with c790-boot-native-full alone. Keep PPC
off. Cold boot with the U15E PAL source and watch HDMI during capture.
Each of 120 completed frames goes through grouped reads into the matching
private buffer, then source verification and RGB565 drawing. The final
frame runs after BME is off. No framebuffer readback. The trial ends
before guest startup. On halt photograph the trace and remove the full
overlay before a cold power-cycle.

For in-flight copies taking at least 6000 us, skip drawing that frame
to leave room for requeue. This experimental threshold is based on the
observed 19573 us minimum interval and 9040 us maximum half-rate draw.
It does not guarantee a deadline. Existing ownership, status, guard and
restoration checks remain in effect. DMAAUDIT reports peak draw and
combined copy-through-draw times including store barriers, excluding CSI
polling and descriptor programming. Native full result 1 means missing
prerequisites, 2 incomplete capture or verification, 3 incomplete display.
Require result 0, drawn=120, skipped=0 and both private copies verified.
The draw count measures CPU writes, not HDMI scanout or vertical sync.

### CM5-U15G sustained full-rate boot trial

Replace c790-boot-native-full with the single c790-boot-native-long
overlay. Keep the same PAL source, HDMI output and PPC-off configuration.
Cold boot and watch the native image for about 23.5 seconds before guest
startup. A static image is possible. If halted, photograph the trace,
power off and remove the long overlay before recovery.

DMAAUDIT must show report_version=11, target=1200, 1200 completions,
1200 copies, both final buffers verified, 1200 draws, no skips, no
faults and intact guards. Inspect all 1199 gap samples and the peak
copy-through-draw time. Version 10 remains the 120-frame trial.
The original 60-second run deadline and late-copy skip still apply.
No guest DMA, raw export, HDMI sync or automatic RTG handoff is added.

### CM5-U16A controlled front-screen observation

From the foreground RTG Workbench run C790Probe SCREENTEST. No boot
overlay, C790 initialization, MMIO or DMA is needed. The test locks the
Workbench public screen, opens a private non-interlaced PAL HiRes screen
behind it and draws colour bars. It requests three trips to PAL and
back, with five consecutive FirstScreen samples per phase. It only
compares known pointers under LockIBase. Calls to graphics, Intuition
screen changes, delays and logging occur outside the lock. The 100-poll
limit applies to each observation, not to OS calls themselves.

Result 0 requires all seven phases. Results 1 through 6 indicate library
setup, foreground RTG Workbench, screen open, PAL mode verification,
transition or hold failure, and close failure, respectively. Unknown
front screens never count as PAL. This tests Intuition screen order
only. The CM5 HDMI output may stay on RTG throughout. The test does
not detect games taking over the chipset or switch the HDMI source.

### CM5-U16B passive observation of a separate application

Run C790Probe SCREENWATCH from foreground RTG Workbench in the background.
After two seconds open SYS:Utilities/MultiView RetroNFS:C790-PAL.iff SCREEN,
keep the screen in front for about five seconds and quit MultiView manually.
Allow up to 1500 single-tick delays for the observer to finish. No kernel
or overlay change, screen manipulation, capture, or device access is needed.

The observer locks the Workbench public screen. Under LockIBase it compares
FirstScreen with that known pointer and copies only scalar screen geometry,
flags and ViewPort.Modes. Five identical samples confirm a stable state.
The raw modes field is not a display ID. Other screens may be native or RTG.
Result 0 requires Workbench, a distinct non-null front screen, then Workbench.
Failures 1 through 6 indicate libraries, RTG Workbench setup, initial baseline,
no stable other screen, no stable return, and event overflow respectively.

### CM5-U16C correlate foreground state and bridge timing

With the successful U15F or U15G boot still active, run SCREENLINK in
the background instead of SCREENWATCH; open and manually quit MultiView
as in U16B. No new kernel or reboot is needed. The command checks native
full-rate boot evidence, restored isolation, stopped and muted capture,
BCM2712 mappings and the absence of the legacy runtime modes. It obtains
the same process lock as the other bridge/CSI diagnostic commands. The
existing temporary I2C controller claim/restore path reads input status
and measured geometry, interval (0.1 ms units) and totals only; it does
not initialize the bridge, enable CSI TX or DMA, or touch the display.

Read at the fifth and 25th matching foreground observations, including
the final Workbench return. Samples bracket bridge reads with foreground
observations and link status at both ends. Poll counts are observation
indices, not timestamps. Absence of a foreground screen or an unstable
bracket is not an authorization to switch. A link read error terminates
the observer with result 7; unlocked samples are recorded for analysis.
Returning result 0 means the screen sequence was observed, not that
the HDMI input was continuously locked. Other RTG screens and software
that bypasses Intuition cannot be distinguished by this test alone.

### CM5-U16D timestamped foreground and input settling

U16C hardware observations showed that 800x601 at about 60 Hz and
720x577 at about 51 Hz could both appear around the Intuition screen
transitions. Unlocked samples reported 1272x1027 with inconsistent
frame intervals. Do not equate any single locked sample, or the
Workbench/other distinction, with a safe capture mode.

Use SCREENSETTLE instead of SCREENLINK on the same successful stopped
native-full boot. Keep Workbench in front for about five seconds, show
the native PAL MultiView screen for about eight seconds and quit it
manually. Wait at least another five seconds for post-return evidence
and log export. No new kernel, overlay or bridge initialization.

A private timer.device E-Clock request provides elapsed milliseconds
and duration of each bridge sample. The foreground is checked every
DOS tick, and the bridge is sampled at an observed state change or
after five further observations, using the existing claim/restore
transaction for each register. Missing foreground samples do not
access the bridge. All normal samples are kept in a bounded heap
array and printed after the observation to avoid network file writes
between samples. The probe remains serialized with the other bridge
and CSI diagnostic commands. The run is bounded by 1500 polls,
400 samples and a cooperative 40-second deadline; it cannot bound
a blocked OS call. A full five-second observed Workbench return
is required for result 0.

Log fields include front_age_ms (since the observer first saw this
screen signature), read_ms, the before/after foreground agreement,
the two bracketed input status values and all measured timing fields.
A diagnostic candidate requires a supported progressive geometry
from the two prior capture families, plausible timing totals and
interval, unchanged foreground and locked bracket. Four consistent
samples spanning at least 300 ms qualify the candidate; geometry
changes, drift from the initial timing anchor, unlock, a moving
foreground, a sample spanning or separated by over 500 ms cancel
the sequence. These tolerances are experimental and not a hardware
capture or modeset policy. Qualification is informational only.
Result 0 means the foreground sequence and final hold completed,
even if no timing candidate qualified. Results 1/2 indicate setup
failure, 3/4/5 incomplete screen sequence or return hold, 6 sample
allocation/cap, 7 bridge read failure and 8 invalid clock data.

### CM5-U16E controlled native switching policy dry run

U16D hardware: foreground PAL at 5680 ms, first observed loss at
608 ms of front age, recovered 720x577 input at 1608 ms, qualified
at 2208 ms. On return to Workbench, the old PAL timing qualified
at 515 ms, lost lock at 684 ms, and the 800x601 input locked again
at 1359 ms and qualified at 1865 ms. Link qualification alone cannot
select output ownership. Two preceding U15G Emu68Reboot tests each
completed all 1200 draws with intact guards, but the verified
800x601 buffers matched all-black hashes; the cold 720x577 animated
Kickstart image was not reproduced. A brief native software failure
screen was separately reported during one reboot and is unexplained.

SCREENPOLICY performs two controlled Workbench/PAL/Workbench cycles
using the same owned non-RTG PAL HiRes colour-bar screen and locked
RTG Workbench as SCREENTEST. It automatically holds each Workbench
phase for three seconds and each PAL phase for five seconds, using
E-Clock. Do not start MultiView or change foreground during the test.
No new kernel or reboot is needed. Requirements are the same stopped
full-rate boot evidence, bridge claim/restore and process lock as
SCREENSETTLE. The explicitly selected front must be the owned PAL
screen, not merely a different screen or a supported input timing.

This test uses the observed Indivision 800 family on Workbench and
720 family on native PAL. It requires a qualified 800-family baseline
at the end of each Workbench phase before proceeding. A new PAL
request has a 2500-ms minimum foreground hold AND requires four
consistent, supported 720-family observations spanning at least
300 ms. An old 800-family input, unlock, timing drift, excessive
sample gap or changed foreground cannot qualify. Return to Workbench,
unknown foreground and observed movement revoke the hypothetical
request immediately at the next observation; an explicit requested
return revokes before calling ScreenToFront. The final phase verifies
the 800-family baseline again. These test profiles and delays are
specific to the observed machine, not a general display-mode table.

The log records `would_show`, an informational state only, and the
first qualification time per phase. Expect result=0, phases=5/5,
ready_phases=2, baseline_phases=3, on=2, off=2, ready=0; switches
must only occur on owned PAL phases. Extra on/off edges indicate a
qualification dropout and recovery and need investigation. Unlocks
during source transitions are expected. Allocation/sample/poll
caps and elapsed deadlines bound the run cooperatively. In case of
interference, setup failure, missing qualification or I2C failure,
the test returns to Workbench and closes its private screen.
No CSI DMA, live buffer access, bridge programming, display
register writes or HDMI output selection is performed; normal
Intuition screen operations are the only display-related actions.
Do not use the test as authorization for active capture. Arbitrary
native games and other RTG screens still require authoritative
output ownership integration rather than foreground heuristics.

### CM5-U16F read-only VC7 display-list ownership evidence

U16E hardware completed all five phases, with exactly two on/off
edges, three qualified Workbench baselines, no foreground movement,
and identical first-ready times of 2634 ms on both PAL phases.
The maximum bridge read time was 11 ms.

SCREENOWNER repeats that controlled screen lifecycle and observes the
VideoCore.card VC7 HVS channel 0 list selection. Based on upstream
VideoCore.card src/vc7.h and src/vc7.c (VC7_SetSwitch and VC7_InitHVS),
the known RTG and blank list heads are 0x200 and 0x280 respectively.
Only those fixed list entries are inspected, never an arbitrary head.
The RTG candidate must contain a valid non-END first entry and the
blank candidate must contain exactly an END-only entry. A changing
head, unknown stepping (other than 0x53 or 0x54), unexpected list
or version mismatch is unknown. The guest HVS resource base/size,
containing VC7 mapping and exported version must match; otherwise
no HVS MMIO reads occur. The installed driver's behavior is to be
verified, not presumed to match the upstream source.

Each poll checks the list candidate, and both sides of each bridge
timing sample check the head and candidate. Native dry-run
qualification now requires a preceding RTG baseline, blank list,
owned PAL foreground, minimum hold and supported input family.
An unexpected HVS candidate revokes qualification at the next poll.
Workbench baselines require the RTG candidate as well as appropriate
stable input timing. If a candidate does not qualify within a phase,
SCREENOWNER continues the controlled observation of subsequent phases,
returns result 9, and reports failed_phases; this allows identifying
different installed driver behavior without trusting it.
Foreground changes, setup failures, I2C failures, timing and allocation
limits still stop the experiment as before.

Expect result=0, phases=5/5, ready_phases=2, baseline_phases=3,
on=2, off=2, ready=0, failed_phases=0. OWNER records report version,
head/after-head, first word, candidate and two-sided agreement.
The first-ready time can be later than U16E because the minimum
hold now also depends on observing the blank list. A blank list is
not proof that an arbitrary native screen is ready, nor does the
head register prove which list is currently scanning out. These
are correlated observations of driver selection, not an ownership
lease or an authorization to modify HVS or enable DMA.
No kernel or overlay changes, framebuffer access or display-list
writes are introduced. Existing screen APIs and bounded bridge
read/restore behavior are preserved. SCREENPOLICY is unchanged.

### CM5-U16G passive external-screen qualification

U16F hardware confirmed the D0 HVS version 0x00002454 and the
expected fixed heads: RTG 0x200 (first entry 0x480cc007), blank
0x280 (END-only 0x80000000). All 520 polls classified (269 RTG,
251 blank), exactly four changes and zero failed phases. Both
PAL phases qualified after 2634 ms. The input did not immediately
follow the head change: the old source was still locked and then
temporarily unlocked before settling to the new input geometry.

SCREENFOLLOW is a separate, passive dry-run against a real
application rather than the probe's own private screen. Start it
from foreground RTG Workbench in the background. After five seconds
open the known PAL image in MultiView using SCREEN, hold it for
about eight seconds, then quit MultiView manually. Wait for the
observer to finish after at least three seconds of Workbench return
with a fresh qualified 800-family RTG baseline.

The observer polls scalar foreground signatures and the verified HVS
selection. It neither owns nor dereferences a foreign Screen outside
LockIBase. It cannot distinguish two foreign screens with identical
scalar signatures, and cannot infer a native takeover that bypasses
Intuition. A fresh, stable Workbench/RTG/800-family baseline is
consumed by a distinct observed foreign-screen excursion. Missing or
changed foreign signatures revoke the epoch; subsequent qualification
requires a new Workbench baseline. Lost, unknown or RTG list selection
revokes pending/native qualification immediately at the next poll.
The foreign-screen candidate still requires blank HVS head, stable
720-family timing and the 2500-ms hold. Old 800-family timing, an
other RTG screen, torn sampling, stale timing or short excursions
cannot produce a ready candidate. A foreground change within the
I2C bracket clears the epoch. No assumption is made that arbitrary
foreign screens are inherently native.

SCREENFOLLOW success requires exactly one on and one off edge and
a qualified candidate at the observed Workbench return (or the RTG
head revoking the candidate within 500 ms before the foreground
return), plus a fresh RTG baseline at the end. An early dropout is
not success. Result 9 means the observed excursion and RTG return
completed but qualification did not pass; result 5 means the
bounded observation did not finish. Other existing setup, cap,
I2C and clock error returns are retained. The final candidate is
always inactive. armed denotes only the hypothetical Workbench
baseline, not DMA authorization.

The log holds at most 400 records, 1500 polls and a cooperative
40-second time limit. There is no network output during the
normal polling loop. Each record includes measured geometry,
HVS state before/after, foreground signature, baseline/epoch and
hypothetical would_show. No kernel/overlay change, actual display
switch, CSI capture or display-list writes are made by the probe.
This cannot qualify games that do not use normal Intuition screen
management. It also cannot prove that the selected HVS list has
latched for scanout or that the buffer or receiver is safe to use.

### CM5-U17A: bounded D0 HVS static presentation

U16G passed a real MultiView native screen excursion and return to
RTG (505 polls, 102 samples, one ready/revoke edge, no unknown HVS
owners; final ready=0 and fresh Workbench baseline armed).

DISPLAYTEST is the first actual guest HVS presentation experiment,
not a new capture mode. No kernel or overlay change is required.
Start on the foreground 1920x1080 32-bit VideoCore Workbench after
the validated native full-rate boot. No PPC, runtime capture or
legacy Unicam. Do not start other applications, switch screens,
reset, or interrupt this diagnostic while active. No INIT is needed.

After validating the existing reservation, PCIe mapping, stopped
boot report, both slot hashes and every guard, the probe prepares
a static 640x480 BGR888 pattern (white, yellow, cyan, green,
magenta, red, blue, black) at 0x3b410000 in the upper, excluded
portion of the eight MiB boot reservation. No capture slot is
modified. Each pattern word is checked before list publication.
The tested layout is D0 version 0x2454, HDMI0 HVS CH0 1920x1080,
the known 0x200 RTG unity plane (0x480cc007, 32-bit BGR ordering,
origin zero and framebuffer inside vc4-mem) and the separate
0x280 END-only list. This does not support arbitrary card builds
or modes.

The probe owns a temporary PAL screen, opened behind Workbench.
With RTG selected and the original blank words saved, it writes
only nine words in the driver's dormant blank-list reservation
(first END retained until the complete body and terminal END
have passed readback). It uses the same unity-plane layout and
UPM slot as the mutually exclusive RTG plane, with BGR888 format
and no scaling or cursor plane. It never writes the HVS head,
channel control, RTG list, HDMI clocks/timings, RP1 or PCIe
configuration. Normal Intuition ScreenToFront causes
VideoCore.card to select the blank list. For 250 DOS ticks
(about five seconds) verify the selected list and advancing HVS
frame counter. A photograph/visual observation is still required:
the frame counter and programmed list are not proof of actual
pixels on the monitor.

Return to Workbench, close the private PAL screen and require
the expected RTG list across four sampled frame-counter advances.
Then invalidate the experimental list (END first), restore all
saved words and verify readback. The HVS context word may be
changed by hardware during scanout. A dropped write before
publication can be rolled back if the inactive list is still
identifiable. Uncertain restoration preserves the reserved
pattern and rejects the test: cold power-cycle instead of
reusing potentially referenced storage. After successful list
restoration (or if no list write occurred), replace the pattern
with the original guard fill and recheck all guards, both
capture hashes and PCIe mapping. No reboot is needed following
a fully successful test.

This manually bounded diagnostic temporarily borrows a known
driver-private list, without synchronization with a cooperating
RTG driver API. It is not safe to treat as a production ownership
interface or abandon mid-run. It tests unity geometry, scanout
of the reserved physical address, BGR order and RTG restoration;
it does not yet show live native Amiga video or implement
arbitrary screen following.

### CM5-U17B: display a verified retained C790 frame

U17A hardware qualification: correct colour bars on HDMI, 250 ticks
held, 249 observed HVS frame advances, four drain advances, all nine
list words restored, zero guard errors, unchanged mapping and both
capture hashes before and after the test. The displayed version label
was stale (U16G); correct all CLI banners to U17B.

DISPLAYFRAME uses the same bounded PAL/RTG transition, but copies the
last fully qualified boot capture (slot 1, 0x3b280000) to the same
excluded physical scratch address 0x3b410000. Accept only packed
720x576/577 or 800x600/601 BGR888 with the exact width*3 stride. Use the
actual width, height, pitch and centred unity-plane position in the
D0 list. Do not flip, scale, swap red/blue, deinterlace, read a live
DMA buffer or write either original capture slot.

Before copying, require the native boot qualification, restored
mapping, RTG plane, exact END-only blank slot and all original guards
and both full-slot hashes. Check every source word, including the
unused tail, against the boot report. All-black data is valid as a
capture but not useful as visible scanout evidence; reject it without
writing scratch or HVS (copy result 3, nonzero_words=0, touched=0).
In particular, U17A's e158c3e5 slot hashes exactly match 800x601
all-black packed data with the original fill tail. A cold boot
previously captured an animated 720x577 Kickstart screen; an
Emu68Reboot did not. For a meaningful DISPLAYFRAME test, cold boot
once with the unchanged native-long overlay and test on foreground
RTG Workbench after startup. Do not INIT or enter a native application
while the test is in progress.

Copy only active words into scratch. Re-read source and destination,
compare every word and both active hashes, and recheck all guards
except the exact temporary scratch extent plus both entire source
slots before HVS publication. On mismatch, no presentation. On
completion, drain and restore the original display list before
returning scratch to guard fill. Final guard verification exempts
zero bytes. On unproven list restoration retain the image and require
a cold power-cycle.

Success: copy result=0, nonzero_words>0, active_hash=dest_hash,
mismatch=0, tail_errors=0, DISPLAYFRAME result=0, selected=1,
restored=1, safe=1, final memory=1 mapping=1 result=0, and a clear,
correctly coloured still image of the captured native screen on
HDMI for roughly five seconds with automatic Workbench return.
The image is the final retained boot frame, not current live PAL.
Do not mistake pointer immobility for a capture failure. This remains
a diagnostic borrowing the driver-private blank list; no runtime
CSI DMA, production screen-switch synchronization, or scaling.
The original DISPLAYTEST is still available.

### CM5-U17C: fresh stopped runtime frame presentation

U17B hardware passed: a 720x577 BGR888 frame, pitch 2160,
1,246,320 active bytes, matching active/destination hash, zero
tail/mismatch errors, 249 HVS advances, four drain advances, exact
list restoration, unchanged source hashes and guard/mapping proof.

DISPLAYFRESH is an opt-in single-use composition of the earlier
U12A guest restart pair and U17B stopped HVS presentation. Replace
the native-long overlay with c790-runtime-present (it contains the
earlier U10D full-resolution isolated boot/restart-pair markers and
runtime-restart authorization). Do not combine with other c790
overlays, legacy Unicam, Paula HDMI or PPC. The new overlay uses the
existing kernel code: no kernel rebuild. Cold power-cycle once to
establish the different boot provenance; do not assume an
Emu68Reboot provides an identical fresh boot proof.

On foreground 1920x1080 32-bit VideoCore Workbench, repeat the
complete read-only restart audit before touching display state.
Open a private native PAL Hires screen with eight bars, require
VideoCore.card to select its END-only blank head, wait 150 DOS
ticks with the expected front screen and head, and repeat the
whole boot/mapping/geometry/stopped-memory audit. Capture only
two frames with the existing shared-aperture restart implementation
(no PCIe register writes, no more than one requeue). Slot0 may be
partial, slot1 must be full height with exact terminal and fresh
completion, all rows written, clean tail and guards, stopped
receiver and muted bridge. No raw export; keep the existing
consumption marker so a second invocation cannot reuse the proof.
Capture failure does not authorize any HVS list writes.

Return to Workbench, close the source screen and require four
RTG frame advances. Revalidate the stopped latch, mapping, both
new full-slot hashes, guards and RTG plane before copying the
full second frame to upper scratch. Verify the copy exactly as in
U17B and again prove stopped ownership before publishing the
dormant blank list. Show the freshly acquired bars for five
seconds during a second private PAL excursion; restore RTG and
all saved words, then restore scratch guard fill only after
verified ownership. The original boot hashes deliberately no
longer describe the consumed slots. Final memory verification
uses the fresh hashes and consumption marker.

Expected: FRESH_PAIR verified=1 frames=2, FRESH_SOURCE result=0
settle_ticks=150 drained=4, DISPLAYFRESH copy result=0,
DISPLAYFRAME result=0 selected=1 restored=1 safe=1, and
DISPLAYFRESH final memory=1 mapping=1 result=0. The HDMI image
should show the eight native colour bars (white yellow cyan green
magenta red blue black), rather than the old Kickstart screen.
Both captures are stopped before presentation; this is not yet
continuous native video. No other applications or screen switches
during the diagnostic; do not interrupt it. Cold boot before
another capture; on failure or unproven restoration cold
power-cycle, removing the experimental overlay if necessary.

### CM5-U17D: two immutable presentation buffers, active pointer-only flips

U17C hardware: all 577 lines of a fresh 720x577 BGR888 frame
were captured, guards clean, copy hash matched, 249 HVS advances
and exact RTG restoration. The white right/bottom native overscan
was visually confirmed on both inputs; the native blue screen
during HDMI presentation and black return to RTG are intentional.

DISPLAYFLIP reuses the same c790-runtime-present overlay, full
stopped two-frame restart proof and private PAL colour-bar
source. No kernel changes, new overlay or additional DMA.
First copy the full second captured frame to the previously
qualified A scratch address 0x3b410000. Prepare B at 0x3b580000
as its deliberate bitwise complement (colour negative), not a
second independent capture. The two exact packed extents are
disjoint from each other, both CSI slots, CMA and VC memory.
Validate the A and B words against the stopped source, the
active hash and all guards outside the two exact extents.
Preserve the one-use capture marker and the two stopped hashes.

During a single private blue PAL excursion, publish the same
unity BGR888 plane initially referencing A. After every 50
observed HVS frame-counter changes, replace exactly the aligned
source address word of the selected plane with the other known
address, for six changes total. Hold the final A image through
350 observed advances (bounded to 700 DOS ticks). Confirm
front-screen/head/immutable-list ownership and pointer readback
before and after each short no-task-switch pointer transaction.
Never change the head, UPM configuration, context word, size,
pitch or active source memory during the experiment. Both source
buffers are immutable until RTG has returned and drained. Frame
counter changes pace the experiment, but do not constitute an
exact vblank latch or a tear-free guarantee. Visual confirmation
of the alternating images is necessary.

On any failure stop switching, return to Workbench, and use
the same proven four-advance drain and dormant-list restoration.
Accept only the previously saved/installed list words, or the
two known source addresses if a pointer update was attempted.
Unexpected pointer or immutable-list ownership retains both
buffers; require a cold power-cycle. After successful restoration
or no list publication, confirm stopped memory, mapping and
RTG/END ownership, compare both immutable buffers against the
source, refill exactly their used extents and check all guards
and stopped slot hashes including the original consumption
marker. No changes to the earlier standalone DISPLAYFRAME,
DISPLAYFRESH or DISPLAYTEST behavior.

Keep the CM5-U17C kernel, configuration and overlay. Start on
foreground 1920x1080x32 Workbench after a fresh qualified boot
(the exact same-boot checks reject an invalid restart). Run only
once per boot, no other screen switches or applications:

    C:C790Probe DISPLAYFLIP > RetroNFS:CM5-U17D.txt

Expected: FRESH_PAIR verified=1, FRESH_SOURCE result=0;
DISPLAYFLIP buffers result=0 mismatch=0 touched=1;
DISPLAYFLIP result=0 switches=6 (separate switches line),
observed_advances=350, drained=4 restored=1 safe=1;
DISPLAYFLIP immutable=1 mismatch=0 and final memory=1 mapping=1
result=0. HDMI alternates normal and negative bars six times
without intervening Workbench return; native remains blue
throughout this presentation. Workbench returns automatically.
This proves buffer-address changes under stopped capture,
not concurrent DMA, safe buffer reuse, or continuous live video.

### CM5-U17E: concurrent HVS scanout and bounded CSI capture

U17D hardware passed: six changes in 350 observed HVS advances,
matching immutable normal/negative hashes, four RTG drain advances,
exact list restoration and final memory=1 mapping=1 result=0.

DISPLAYOVERLAP uses the existing runtime-present overlay and the
first two presentation buffers without changing the kernel or
PCIe/DMA mappings. It deliberately fixes only the already verified
720x577 packed BGR888 PAL geometry (pitch 2160, 1,246,320 bytes).
The 800x601 boot geometry is allowed as provenance, not as the new
source geometry. Any other current source timing is rejected before
runtime DMA is armed.

On the foreground 1920x1080x32 RTG Workbench run the unchanged
read-only boot/restart audit with all guards intact. Reconfirm quiet,
disabled receiver, original slot hashes and mapping. Fill only A
(0x3b410000) with the verified constant 0x60606060 gray image. The
private native PAL Hires screen now shows eight colour bars rather
than the old blue presentation screen. Publish A with the same
verified dormant D0 list, allow VideoCore.card to select it once,
and hold it for 150 DOS ticks while PAL settles.

While A remains selected, re-run the full qualified restart audit
and capture pair using the existing two CSI destinations only. A
is not a capture destination. The scoped restart guard exempts only
its exact active extent, and verifies its constant contents; B and
all other guards stay fill. The original boot PCIe mapping is held
throughout this diagnostic. The runtime mapping gates also sample
the owned native front screen, exact selected A list and HVS frame
counter, bracketing the HVS sample with ownership checks. Record
CSI active samples, observed HVS counter changes between active
samples and receiver DEBUG changes during the same active interval.
Ownership loss is sticky and aborts the transaction via the existing
stop/mute path; no changes to capture gating in other commands.
A successful pair is insufficient without active HVS advance and
receiver progress observations. These are sampled progress evidence,
not a cycle-exact concurrent timing measurement.

Require the full second frame, verified stopped and muted receiver,
exact terminal, both stopped slot hashes, clean tail and guards and
unchanged A. Only then copy packed BGR to previously unreferenced
B (0x3b580000), matching every word and both active hashes with
the stopped source. B must still be guard fill before copying.
No write to A while HVS may read it, no reuse of a displayed
buffer, and no display pointer update with CSI running. After the
successful callback and ownership check, change just the aligned
source address word to B once, without an intervening RTG switch.
Hold the captured bars for 250 ticks with observed HVS advances.

Return to Workbench, require the four-advance RTG drain and exact
restoration. Verify both immutable buffers, stopped slots, consumed
marker, guards and mapping again before returning the two exact
scratch extents to fill. If capture, ownership, or memory
restoration is unproven, retain scratch and require a physical
cold power-cycle before another attempt. The test is single-use
per qualified boot. No production driver ownership API, buffer
recycling, continuous live footage or tear-free guarantee yet.

Keep the unchanged U17D kernel, runtime-present overlay and
configuration. PPC and Paula HDMI remain disabled. Run once on
foreground Workbench after a fresh qualified boot:

    C:C790Probe DISPLAYOVERLAP > RetroNFS:CM5-U17E.txt

Expected: Native shows the bars throughout the PAL excursion;
HDMI first shows a gray centred rectangle, then the captured
colour bars without an intermediate Workbench return. The log
must show FRESH_PAIR verified=1, DISPLAYOVERLAP copy result=0
with matching active/destination hash, result=0 selected=1
restored=1 safe=1, settle_ticks=150, active_samples>=2,
active_advances>0 rx_changes>0 owner_failed=0 switches=1,
immutable=1 source_match=1 and final memory=1 mapping=1 result=0.
