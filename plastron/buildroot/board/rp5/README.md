# The Retroid Pocket 5 (Snapdragon 865, SM8250): a port that has begun

**The first card ran on a unit on 2026-12-28**: the kernel starts, the picture
shows and every control answers (below). The launcher has its profile and its
device layer, Diatom its port, and there is a system for it (`rp5.flavor`),
none of which ran on a unit yet. `make check-port-complete` fails on it, as it
has no drawing, page or installer row.

```
  linux/rp5_defconfig       ROCKNIX's SM8250 kernel config, as published
  linux/rp5.fragment     what a ZyperOS card changes in it, checked line by line
  linux/patches/         ROCKNIX's patches (linux/patches/README)
  dts/                   ROCKNIX's device trees: one a panel, and what they include
  probe/                 the first card: picture, buttons, report
  rp5.flavor, rp5.config the system: configs/rp5_defconfig and what it changes
  rootfs-overlay/        its own root files
  loader/, genimage.cfg  the card: boot, root, then the games partition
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

## The second card

The system built from `configs/rp5_defconfig` with the two fragments of
`rp5.flavor`, its shelves cut to the cores `mk/fetch-vendor.sh` fetches (22 of
them). In QEMU, with a kernel that has its drivers: GRUB's menu starts it, the
first start adds the games partition, copies ZyperOS onto it and starts the
launcher, which reads the library and stops where it opens the screen, as this
image's Mesa has the Adreno's driver alone. On a
unit, 2026-12-28, the home came up, with the picture, the buttons and the
brightness. Its owner found: no sound, no Wi-Fi, no computer on the USB cable,
no bar on the volume keys (the launcher shows none without a sound card), and A
and B swapped. The last was the pad's bus: ROCKNIX's tree says USB for a pad on
a UART, so ZyperOS took it for one plugged in, whose lower face is A.

## The third card

The pad's bus right, and the first sound, Wi-Fi and cable:

- the speakers: `init.d/sound` sets the DSP's route to the two WSA881x
  amplifiers, by alsa-ucm-conf's values; `etc/asound.conf` mixes into it. The
  volume's top was 0 dB in the DSP;
- Wi-Fi: `package/rp5-radio`, the QCA6390's modules and firmware, loaded by
  `init.d/wpa_supplicant`;
- the cable: `init.d/S40usbgadget` makes the gadget and usbrole owns its link
  (`etc/default/usbrole`), by the charger's word for power coming in, which
  the kernel's own patch 05-0001 makes 0 or 1.

On a unit, 2026-12-28: Wi-Fi and the cable work. VOL+ did nothing, alone and
with HOME, and nothing was heard at half volume. The key was the new sound
card's: Qualcomm's makes a "Headset Jack" that sends KEY_VOLUMEUP for a button
on a headset's cord, and the launcher's search took it for the handheld's key
(`src/device/evown.h`, `evown_headset`).

## The fourth card

- VOL+ the handheld's own;
- the volume's top where ROCKNIX leaves the same amplifiers, 36 dB up
  (`src/device/rp5_levels.h`). The third card's `dmesg.txt` has the route
  as set and "PA Volume" at 8, which `wsa881x.c` writes (0x41) as playback
  powers an amplifier up, so the speakers were on and the level is what was
  left to be wrong. Not heard on a unit yet;
- the `curl` program, which the third card lacked: libcurl was built before
  the config asked for it, so nothing the launcher downloads came;
- ports: `board/zyperos/ports.config`, the 32-bit libraries (FLAVOR=lib32fd,
  `lib32_defconfig` with Freedreno), portkeys
  (`tools/pkdev_rp5.c`) and PortMaster's facts (`sd/rp5/portmaster.txt`).

On a unit, 2026-12-28: VOL+ works, with its bar, and PortMaster installs and
starts, with ZyperOS's menu over it. Still no sound, from the speakers or the
headphones (which have no route yet), and no volume or brightness bar over a
port, though the keys work there.

Its `dmesg.txt`, from the same unit, says why:

- sound: the mix's PCM was RUNNING with `hw_ptr` and `appl_ptr` at 0 after
  12 s. The driver (`q6asm-dai.c`) queues a period when the application's
  pointer passes it, and alsa-lib's dmix never moves that pointer, so the DSP
  was given nothing. The route and the volumes were as set;
- the bar: at 1.0714 of a unit it is 639x99 pixels, more than the 596x92
  `osdbar_render_look` had room for, so nothing was painted. The few pixels
  seen in its place come with SMMU faults of the display's as it goes: its
  buffers were freed while the panel still read them.

## The fifth card

On a unit, 2026-12-28: sound from the speakers, and the bar over a game. With
the bar to see it by, VOL- did nothing there, nor MENU with it, where the menu
has both: portkeys opened the devices with a VOL+, and this handheld's VOL-
is on one of its own (`pm8941_resin`). The sixth card's reads it. In the card:

- the kernel's own patch 05-0002 queues such a buffer round and round, and
  05-0003 lets a 32-bit program be the one that starts it;
- the bar has room for one and a half times the canvas's units
  (`OSDBAR_PX_MAX`), in games as well, and portkeys waits for two vertical
  blanks before it frees its buffers;
- the amplifiers and the headphones' codec never asleep (`init.d/sound`), as
  ROCKNIX's udev rules keep them;
- the volume's top back at 0 dB (84) from the 36 dB over it that the third
  card's silence had asked for, in the launcher and Diatom alike;
- `dmesg.txt` has the amplifiers' state and registers.

## The sixth card

On a unit, 2026-12-28: sound in the headphones, and VOL- over a port. The
headphones are `package/rp5-jack`'s. A plug moves the
mix's route in the DSP from the speakers to the WCD938x, copies the volume,
and has the mix start again by an underrun, which every player recovers from.
Tried on an emulated machine with a made-up card and plug, two programs
playing: both went on after each of six changes.

## The seventh card

The fan, the lights and sleep. All three work on a unit, 2026-12-28; how much
battery a sleep takes is not read yet.

- The fan was the kernel's from the first card (`sm8250-pwm-fan-cooling.dtsi`:
  the big cores' zone and six active trips). MENU > System > Fan now moves the
  trips: Quiet, Balanced (the tree's own) and Strong are ROCKNIX's three
  profiles for this chip.
- The lights: plastron's gauge, which writes a frame of LEDs, now also takes
  LEDs that are the kernel's multicolor class (`FRAME_CLASS`), each in its own
  `multi_index` order. Which LED of a ring is where is not known
  (`etc/default/gauge`).
- Sleep: with MENU > System > Power Button > Turn Off on Hold, a tap of POWER
  asks `usr/sbin/sleeper` to suspend, and a hold turns the handheld off. It
  does before a suspend what ROCKNIX does on this chip, and writes each one's
  battery and deep-sleep counts to `.userdata/rp5/logs/sleep.txt`. Press is
  still the default. `make check-rp5-sleeper` runs it, and the lights, on
  stand-in files; no emulator here has this chip's suspend.

## The eighth card

Bluetooth. On a unit, 2026-12-28, a headset paired, connected and played from a
port and after it, and ZyperOS itself was silent on it until then: its
`device.sh` did not name `.asoundrc` in `ALSA_CONFIG_PATH`, as the Brick's does.
It does now (`mk/card-scripts.sh` asks for it), and on the unit the headset is heard from its first connection.
No pad was tried.

The same day, on this card with the GameCube's files put over it: a GameCube
game runs. Games' and PortMaster's sound crackles, the menu's does not. Both go
through one mix; the menu's music held 2400 frames in it, 50 ms, and SDL, which
the others use, 960 (measured with the image's own libraries on an emulated
machine). Every program holds the 2400 now (`etc/asound.conf`, and
`sd/rp5/alsa.conf` for a card already written). The crackle itself was not
heard or made to happen off the unit; with the change on it, the sound is better.

Then the PlayStation 2, on ARMSX2's libretro core (`mk/build-armsx2.sh`), first
run here under qemu on Mesa's software OpenGL ES 3.2 with a BIOS written for the
test: right at 1x and 2x, NTSC and PAL, a state saved and loaded, three starts in
a row with the core unloaded between. On the unit, 2026-12-28, with its owner's
BIOS: a PlayStation 2 game runs, and well. With no BIOS the game does not load,
and the shelf names the folder.

Then Vulkan, in every core that has a renderer for it, and the shelves that
were missing. Diatom took a Vulkan core's frames only where the core was
patched to draw into images Diatom shares with the port, as PPSSPP is
(`mk/patches/ppsspp-shared-swapchain.patch`). It now draws any core's picture
into images of its own (`diatom/src/vkcopy.h`), one more pass on the GPU, so
Dolphin, ARMSX2, Flycast, Mupen64Plus-Next (paraLLEl-RDP) and SwanStation need
no such patch. `src/device/rp5_coreopts.c` asks each for Vulkan, its Core
Settings row chooses, and a game whose Vulkan start fails goes on with OpenGL
ES (`src/vkstart.h`). The cores with none are drawn by the CPU, or have OpenGL
ES alone: flycast2021, ParallelN64 and YabaSanshiro. The other shelves' cores
are built by `mk/build-cores-cpu.sh`, with this system's own compiler and no
Docker. None of this ran on a unit yet. What was seen is the general path
under qemu-user with Mesa's lavapipe, a computer's Vulkan, with small programs
written for it: a GameCube, a PlayStation 2, a Nintendo 64 and a Dreamcast one
and a PlayStation BIOS drew the right picture, twice in one process on Dolphin
and Flycast, and PPSSPP's own images reached the frontend with no copy. Turnip,
the speed and any real game wait for the unit. Until this version the card had
no shelf whose core was not built; now it has all of `config/systems.cfg`.

Then Steam, a console on the home that A starts at once, with no shelf (the
`Steam` row and the `opens` line of `config/systems.cfg`), in every image and
payload of this handheld (`ZyperOS/steam`, from `sd/rp5/steam`). It is Valve's
own client for 64-bit ARM under gamescope, as ROCKNIX runs it on this chip, in a
system of its own (`ZyperOS/steam/base.sqsh`, `mk/build-steam-base.sh`), as Steam wants
udev, PulseAudio and Xwayland, which this image has not. The client, Valve's
runtime and Proton for ARM (GE-Proton) are downloaded by the handheld at the
first start, into an ext4 image on the card (`Steam/data.img`, 32 GB unless
`Steam/size-gb.txt` says another number). Windows games run through Proton; the
x86 Linux ones need FEX on the system, which is not in it yet.

On a unit (2026-12-28) its interface opens and the touchscreen works in it. Its
network page and its sign-in code want NetworkManager, which `steam-net.c` stands
in for with what `wlan0` is; and udev called the pad a mouse for its `BTN_BACK`,
which `90-retroid-pad.rules` puts right. BACK is the Steam button. With them the
unit showed its network and address, then the internet. Its
sign-in page was the one of Valve's headset, with no QR code, so `-deckard` waits
for a sign-in (`steam-session`). HOME
stopped it with no menu to be seen: gamescope shows on another plane than the
menu, above it, and `tools/pkplanes.h` now takes that out of the way. That and a
game are not tried yet.

It was slower than ROCKNIX on the same unit (2026-12-29). Its log named one
cause: Ubuntu's driver (Mesa 26.0.3) has no `VK_QCOM_rotated_copy_commands`, so
gamescope could not turn a picture for this panel with a copy. The driver is now
the Mesa ROCKNIX runs, with its patches (`mk/build-steam-mesa.sh`), and the CPU
runs on `ondemand`, ROCKNIX's, no longer `schedutil` (`S01governor`; `Steam.sh`
for a card from before). Not tried on the unit yet, nor measured.

In a game the pad did nothing, while Steam's own screens heard it (2026-12-29).
Steam makes a pad of its own for each game and says it is USB's, and portkeys
took it for one plugged in and held it alone. What a program made is no longer
taken (`src/device/outread.c`), and on the unit Terraria hears the pad.

- The chip is the Wi-Fi's, the QCA6390, its Bluetooth on `uart6`. The driver is
  the kernel's `hci_uart` (its QCA half), which powers the chip itself and asks
  for `qca/htbtfw20.tlv` and `qca/htnv20.bin`, the files ROCKNIX's image has for
  this chip (`devices/SM8250/config/kernel-firmware.dat`). `package/rp5-radio`
  carries them with the Wi-Fi's.
- `init.d/bluetooth` is the Smart Pro S's without its attach: On puts the
  driver in, Off takes it out. A sleep takes it out too, and puts it back.
- The card has a fourth partition: `plastron-state` at 3, 16 MB, for the
  pairings, and the games at 5, the Brick's numbers. A card of an earlier
  layout is written again whole.

## How it starts

OpenABL (github.com/OpenHandheldCollective/OpenABL), which ROCKNIX's install
puts in the handheld's `abl` partitions, starts Linux from Boot Loader
Specification entries on the card. The probe's card has two, one a panel, and
shows a menu.

Without OpenABL, Retroid's own boot menu has a "Boot mode: Loader" on older
firmware, which starts Retroid's U-Boot, and that starts
`EFI/BOOT/BOOTAA64.EFI` from the card (github.com/robbyczgw-cla/pocket-ui,
`docs/INSTALL-DUAL-BOOT.md`, seen there on a Pocket Mini V2). For it the card has
GRUB. On the unit, a restart with VOLUME UP held
opened U-Boot's own menu (reset, boot, serial console gadget, mass storage,
clocks, environment, board info, bootargs, fastboot, shell, mmc 0, scsi 0 to 5),
and the card started from there. OpenABL starts GRUB too, ahead of the
entries: seen on the unit with OpenABL 1.4, its Boot source on SD card, which
then starts the card at every power-on (2026-12-29).

GRUB can't tell the two panels apart, so it starts panel 1, with no menu and
no text. An empty file named `panel2` on RP5BOOT makes that panel 2, and one
named `boot-menu` brings a menu with both (`loader/EFI/BOOT/grub.cfg`). From
there on the first picture is ZyperOS's boot animation (`package/splash`), in
the theme, language and brightness `theme.txt` keeps; the kernel writes nothing
but a panic. A start that has to be read takes `quiet loglevel=1` off
grub.cfg's `zy_line`. Seen on the unit, panel 1 (2026-12-29).

**Open, for the maintainer to decide:** ZyperOS's two system slots, their
trial starts and the way back are U-Boot script (`board/zyperos/bootstate.cmd`).
On this handheld either U-Boot is started as an EFI program and runs that
script, or the slots become boot entries, whose tries OpenABL counts itself
(`name+3.conf`). The first keeps one implementation, the second has one loader
fewer. Neither has been tried.

## What is left, in order

1. The system and `src/device/rp5*` on a unit: written, not run there. The
   slots above and the watchdog (`package/hwdog`) are not.
2. The kernel's modules in the image: Wi-Fi's alone today.
3. A USB accessory on the port, which is a computer's device for good now.
4. The charger's values: none is written before it was read on a unit.
5. The hotspot, then the drawing, the page and the
   installer (`docs/porting.md`).
