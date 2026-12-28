# The Retroid Pocket 5 (Snapdragon 865, SM8250): a port that has begun

**Nothing here has run on a unit yet.** The handheld is not in
`config/handhelds`, has no profile, no image and no Buildroot config. What
exists is its kernel and a first card that finds out what a port needs to
know.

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

## What the card answers

- Which of the two panels the unit has, and whether the picture is upright.
- The code of each button, by the name printed on it. ROCKNIX's InputPlumber
  map (`retroid_mcu.yaml`) takes `BTN_NORTH` as the left face button and
  `BTN_WEST` as the top one, the other way round from the names, and L2 and
  R2 are axes (`ABS_HAT2X`, `ABS_HAT2Y`), not keys. `src/device/rp5_input.h`
  is written from the card's report, not from that map.
- `dmesg.txt`: which drivers came up, and which did not.

## How it starts

OpenABL (github.com/OpenHandheldCollective/OpenABL), which ROCKNIX's install
puts in the handheld's `abl` partitions, starts Linux from Boot Loader
Specification entries on the card. The probe's card has two, one a panel, and
shows a menu.

Without OpenABL, Retroid's own boot menu has a "Boot mode: Loader" on older
firmware, which starts Retroid's U-Boot, and that starts
`EFI/BOOT/BOOTAA64.EFI` from the card (github.com/robbyczgw-cla/pocket-ui,
`docs/INSTALL-DUAL-BOOT.md`, seen there on a Pocket Mini V2; not confirmed on an
RP5). For it the card has GRUB with the same two entries. OpenABL starts that
file too, ahead of the entries. Tried in QEMU's UEFI firmware alone.

**Open, for the maintainer to decide:** ZyperOS's two system slots, their
trial starts and the way back are U-Boot script (`board/zyperos/bootstate.cmd`).
On this handheld either U-Boot is started as an EFI program and runs that
script, or the slots become boot entries, whose tries OpenABL counts itself
(`name+3.conf`). The first keeps one implementation, the second has one loader
fewer. Neither has been tried.

## What is left, in order

1. The card's report from a unit.
2. The system: a defconfig, Mesa with Freedreno and Turnip in
   `package/mesa3d-px2` (it builds Panfrost alone today), the slots above.
3. `src/device/rp5*`: the profile, the keys, the platform layer.
4. Sound: the ADSP's Q6 sound card and its routes (ROCKNIX has ALSA UCM files
   for it; ZyperOS sets its mixer itself).
5. The battery, the charger, the fan and sleep. No value of these is written
   before it was read on a unit.
6. Diatom, Wi-Fi and Bluetooth (QCA6390), then the drawing, the page and the
   installer (`docs/porting.md`).
