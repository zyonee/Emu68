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
