# The Retroid Pocket 5 (Snapdragon 865, SM8250): a port that has begun

**The first card ran on a unit on 2026-12-28**: the kernel starts, the picture
shows and every control answers (below). There is no ZyperOS for it yet: the
handheld is not in `config/handhelds`, has no profile, no image and no
Buildroot config.

```
  linux-rp5.config       ROCKNIX's SM8250 kernel config, as published
  linux-rp5.fragment     what a ZyperOS card changes in it, checked line by line
  patches/linux/         ROCKNIX's patches (patches/linux/README)
  dts/                   ROCKNIX's device trees: one a panel, and what they include
  probe/                 the first card: picture, buttons, report
```

The patches, the config and the trees are from ROCKNIX/distribution at
`74962532e9c9a92e47e7fa1d27a01b6d2ec5bd3e`, `projects/ROCKNIX/devices/SM8250`.
The firmware the kernel embeds is linux-firmware's, fetched at the commit and
sums in `scripts/build-rp5-kernel.sh`; none of it is in this repository.

## Building the first card

On Linux with an aarch64 cross compiler, `flex bison bc libssl-dev libelf-dev
kmod cpio genimage mtools dosfstools wget grub-common`:

```bash
KERNEL_DIR=$HOME/rp5/kernel sh plastron/scripts/build-rp5-kernel.sh
```

```bash
KERNEL_DIR=$HOME/rp5/kernel PROBE_DIR=$HOME/rp5/probe sh plastron/scripts/build-rp5-probe.sh
```

`probe/rp5-probe.txt` (in Portuguese, `probe/LEIAME.txt`) says how to use it.

## What the first card found

One unit, card 1, started by Retroid's U-Boot from the entry "Panel 1":

- The panel is the CH13726A's: 1080x1920 at 60 Hz on `DSI-1`, "Left Side Up",
  so drawn turned 270, as the Pixel 2's. Its backlight is
  `ae94000.dsi.0`, 0 to 255. The Visionox tree is untried.
- Freedreno's kernel half is up (`renderD128`, the cooling device
  `devfreq-3d00000.gpu`); nothing has drawn with the GPU.
- The battery and the charger are there (`battery`, `pm8150b-charger`), and so
  are the fan (`pwm-fan`), the touch screen (`generic ft5x06 (a0)`) and a
  motor (`spmi_haptics`). None was tried.
- No sound card: its drivers are modules, which this card has not.
- The pad's axes: sticks 0x00, 0x01, 0x03 and 0x04, -1408 to 1408, at rest
  -50, 82, -42 and -38; L2 and R2 0x14 and 0x15, 0 to 1552, at rest 14 and 16.

```
Buttons (by the name printed on each)
  A: key 0x131
  B: key 0x130
  X: key 0x133
  Y: key 0x134
  D-pad UP: key 0x220
  D-pad DOWN: key 0x221
  D-pad LEFT: key 0x222
  D-pad RIGHT: key 0x223
  L1: key 0x136
  R1: key 0x137
  L2: axis 0x14 up to its maximum
  R2: axis 0x15 up to its maximum
  SELECT: key 0x13a
  START: key 0x13b
  HOME: key 0x13c
  BACK: key 0x116
  Left stick to the RIGHT: axis 0x00 up to its maximum
  Left stick DOWN: axis 0x01 up to its maximum
  Left stick CLICK (L3): key 0x13d
  Right stick to the RIGHT: axis 0x03 up to its maximum
  Right stick DOWN: axis 0x04 up to its maximum
  Right stick CLICK (R3): key 0x13e
  VOLUME UP: key 0x073 (gpio-keys)
  VOLUME DOWN: key 0x072 (pm8941_resin)
```

These are the pad's unless named otherwise. `src/device/rp5_input.h` is written
from them.

## How it starts

OpenABL (github.com/OpenHandheldCollective/OpenABL), which ROCKNIX's install
puts in the handheld's `abl` partitions, starts Linux from Boot Loader
Specification entries on the card. The probe's card has two, one a panel, and
shows a menu.

Without OpenABL, Retroid's own boot menu has a "Boot mode: Loader" on older
firmware, which starts Retroid's U-Boot, and that starts
`EFI/BOOT/BOOTAA64.EFI` from the card (github.com/robbyczgw-cla/pocket-ui,
`docs/INSTALL-DUAL-BOOT.md`, seen there on a Pocket Mini V2). For it the card has
GRUB with the same two entries. On the unit, a restart with VOLUME UP held
opened U-Boot's own menu (reset, boot, serial console gadget, mass storage,
clocks, environment, board info, bootargs, fastboot, shell, mmc 0, scsi 0 to 5),
and the card started from there. OpenABL starts GRUB too, ahead of the
entries; that is untried.

**Open, for the maintainer to decide:** ZyperOS's two system slots, their
trial starts and the way back are U-Boot script (`board/zyperos/bootstate.cmd`).
On this handheld either U-Boot is started as an EFI program and runs that
script, or the slots become boot entries, whose tries OpenABL counts itself
(`name+3.conf`). The first keeps one implementation, the second has one loader
fewer. Neither has been tried.

## What is left, in order

1. The system: a defconfig, Mesa with Freedreno and Turnip in
   `package/mesa3d-px2` (it builds Panfrost alone today), the slots above.
2. `src/device/rp5*`: the profile, L2 and R2 as axes (`rp5_input.h`), the platform layer.
3. Sound: the ADSP's Q6 sound card and its routes (ROCKNIX has ALSA UCM files
   for it; ZyperOS sets its mixer itself).
4. The battery, the charger, the fan and sleep. No value of these is written
   before it was read on a unit.
5. Diatom, Wi-Fi and Bluetooth (QCA6390), then the drawing, the page and the
   installer (`docs/porting.md`).
