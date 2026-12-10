# Changelog

The version lives in `_VER` in `src/main.c`. Binaries are published only as the
[`latest`](https://github.com/OpenIPC/microsnander/releases/latest) release, rebuilt
from every push to `main`; this file is the change history.

## 1.56.1 — 2026-12-10

- SigmaStar ISP: a SPI NAND is found. The bridge wants its read command once per SPI command, and
  it was sent again at every read of the flash driver, which reads the id, the features and the
  status of a SPI NAND one byte at a time: every second byte was lost, and a FORESEE FS35ND02G
  (`cd eb 11`) was seen as `eb cd 11`. Tested on a SigmaStar SSD202D with a CH341A.

## 1.56.0 — 2026-12-09

- The output says what was found, one line each: `Programmer:`, `Chip:` (name, SPI NOR or
  SPI NAND, size, ID), `Erase:` (the block sizes), `Protection:`. The steps of the search are
  no longer printed: the SPI NAND probe of a SPI NOR chip (`ID c2 20 19 is a SPI NOR chip,
  not MXIC MX35LF2G14AC`, `SPI NAND Flash Not Detected!`), the raw ID bytes, the status
  registers, the erase commands, the USB interface and the CS mode of the CH347.
- `-V` (verbose) prints them again, with plain labels.
- The title line is gone; `--version` prints the version.
- No chip: one `Chip:` line says why (no answer on the data line, an ID not in the list and no
  SFDP table, a failed USB read) instead of two "not detected" lines and `Flash not found!!!!`.
- `Erase:` on every chip: the block size of a SPI NAND, `the whole chip only` on the EZP.
- A SPI NOR chip under 1 MB shows its size in KB, not `0 MB` (through the EZP too).
- No programmer: one line, `Programmer: none found on USB (a CH341A, CH347 or EZP).`, or with `-P`
  `Programmer: no CH341A found on USB.`, instead of the driver's `Couldn't open device 1a86:5512.`
  and `Programmer device not found!`. A programmer that is there but cannot be opened says so, and so
  does a run that cannot list the USB devices, instead of calling the programmer missing.
- The progress line is drawn only on a terminal. In a file or a pipe each step of it was kept,
  so a log had `Read 100% [4096] of [4096] bytes` twice on one line; now it has the last line only.

## 1.55.1 — 2026-11-24

- Android app: no system face left on its screens: the check boxes and radio buttons, the labels
  of the SETTINGS fields and the subtitle are in Brass Mono too, and the system dialogs (the
  confirmations, the file list) have a Brass Serif title and buttons and Brass Mono text.

## 1.55.0 — 2026-11-23

- Android app: the fonts of brass 1.5.1 on its screens, as on the web page: Brass Serif for the
  headings and the buttons, Brass Mono for the board, the labels, the hex view and the log (both
  IBM Plex, `android/app/src/main/assets/fonts/OFL.txt`). Android 5.0 and later alike; a font that
  does not load leaves the system's serif or monospace in its place. The APK grows by about 60 KB.

## 1.54.0 — 2026-11-23

- Web page: the fonts of brass 1.5.0, built in and served by microsnander, in the web mode and the
  Android app's remote access alike: Brass Serif for the title and the buttons, Brass Mono for the
  rest (both IBM Plex, `src/fonts/OFL.txt`). The page looks the same on every system instead of
  falling back to whatever Georgia and Courier New it finds. `/fonts/<file>.woff2` needs no
  password and is cached for a year; the page asks for them with the version (`?v=`). The program
  grows by about 45 KB.
- Web page: a long value on the board wraps at its spaces first (the adapter list on a phone).

## 1.53.0 — 2026-11-23

- Android app: camex 6.2.0 in the tunnel. SETTINGS has a new field, Network selector, after
  Network name: needed only for a network whose block on the server sets `selector=` (the server
  then answers CPace for that network alone); empty, nothing changes. It goes with a network name
  and no psk, and a connect link carries it as `e=`. It is kept with the other tunnel settings.

## 1.52.0 — 2026-11-22

- SPI NAND: ESMT F50L1G41LC (ID `8C 2C`, 1 Gbit, 2 KB pages with 64 bytes of spare area, 128 KB
  blocks, internal ECC on), the newer F50L1G41LB with ESMT's own maker code. Its data come from
  ESMT's datasheet (rev. 1.3); its blocks are locked when shipped and are unlocked as other chips'.
  171 SPI NAND chips in all.

## 1.51.1 — 2026-11-22

- Android app: camex 6.0.0 in the tunnel. With a Network name and no server key, the tunnel no
  longer falls back to trusting the server at the first contact: a server that does not answer
  CPace is asked again, and the network's ID is not given to it. Creating a network on an open
  server needs camex's `--create-network`, which the app does not use: it joins the networks a
  server knows (camex's `install.sh` setup). A server under load now answers with a cookie first,
  and the tunnel goes on by itself. With a server key, as before.

## 1.51.0 — 2026-11-22

- CH341A: a slow SPI clock with `-S` for a chip read or written on its board (#108):
  `100K`, `50K`, `20K`, `10K`, `5K`, `2K`, `1K`. The CH341A has no setting for its SPI clock
  (the speed bits of its stream set only the I2C one: a read takes the same time with them at
  20 kHz and at 750 kHz), so these clocks move the pins one by one (SPI mode 0); the clock is
  an upper bound of every half period, and the USB packets make the real one slower: a
  BY25Q64AS (8 MB) reads in about 25 minutes at `100K` (5.4 KB/s), the same dump as at the fixed
  clock. Without `-S` the CH341A runs at its fixed clock as before. The command line only: the
  Android app and the web page keep the fixed clock.
- An unknown `-S` clock is told with the clocks of the programmer in use.

## 1.50.0 — 2026-11-22

- Android app: camex 5.2.1 in the tunnel. SETTINGS has a new field, Network name: with a
  network the server's address and the name are enough, the server key and psk may stay empty
  (they still work as before without one). The library is camex's client profile (no server
  code in the app). The default MTU follows the transport: 1420 over UDP, 1500 over TCP (an
  MTU set in SETTINGS or by the server still wins). The protocol talks to camex 4.x servers
  and clients both ways.

## 1.49.0 — 2026-11-21

- Android app: one VPN without a tug of war (camex 4.4.1). The service's own starts of the
  tunnel (its retry every minute, a boot, the start after an update) no longer take the VPN
  from another app that holds it (vectis, decoder): they wait while that VPN is up, the CAMEX
  row says WAITING (amber, on the page too), and the tunnel comes up by itself when it is
  gone. Only the user's start takes the VPN: SETTINGS saved with the tunnel on, or OK in the
  VPN dialog. Before, two apps with a tunnel took the VPN from each other in turn.
- Android app: the focus frame of check boxes and radio buttons updated to brass 1.4.2 (the
  comment of the master copy only).

## 1.48.3 — 2026-11-19

- Android app: brass check boxes and radio buttons (brass 1.4.0) in place of the system ones:
  their own marks, with no tint, so a checked and an unchecked box read the same under the focus
  of a TV remote (the system box, tinted amber, filled whole under focus); 6dp between the mark
  and the text and after the text, so the focus frame does not touch the last letter.

## 1.48.2 — 2026-11-19

- Android app: the log of Show log is a window of its own, about 12 lines high, that scrolls
  (brass 1.3.1): oldest first, the page does not grow with it; it follows the newest line while
  it is at the end and stays where it was scrolled up to; it takes the focus of a TV remote.
- Android app: after an update of the app (Android stops it to replace it) remote access starts
  again by itself, with its tunnel, when it was serving before (an install from before this
  version: when remote access and Start on boot are on): a box with no screen needs nobody to
  open the app.

## 1.48.1 — 2026-11-19

- Android app: `bundles/camex` on camex 4.2.0 (0c3e7cb). The CAMEX section of SETTINGS takes
  its labels and the hints of empty fields from the tunnel library (Client name, Proto, MTU,
  Keepalive, Server timeout); the pre-shared key is hidden, with Show the key under it; a new
  setting's client name is `microsnander-` and the last 4 characters of the device's ANDROID_ID,
  and an emptied name goes back to it.

## 1.48.0 — 2026-11-19

The interface review of brass 1.3.0, in the app and on the web page.

- Web page: the name with the version number to its right, "SPI NOR and NAND programmer" under
  it; a board of rows with a lamp each (ADAPTER, CHIP, STATE, DUMP, CAMEX) in place of the lamps
  and the display; eight buttons, four a row: Detect, Read, Erase, Write, Registers, Self-test,
  Export… (the dump shown, to the computer) and Import… (a file to the dump folder as
  `import-NAME.bin`, not written to the chip: it becomes the dump shown). Write writes the dump
  shown (with none, a file from the computer), after Detect and a question naming the file.
  The three newest imports are kept, in the app too.
- Web mode: `POST /api/upload` keeps the body in the dump folder (`X-MicroSNANDer-Name` gives
  its name); `POST /api/write` with no body and `X-MicroSNANDer-File: <dump>` writes that dump,
  with no upload.
- Android app: the name with the version number, the subtitle in plain type; the board (ADAPTER,
  CHIP, STATE, WEB with its address and a lock, CAMEX when the tunnel is on) in place of the
  display; nine buttons, three a row: Detect, Read, Erase, Write, Registers, Self-test, Export…
  (Save to a file, Share to an app), Import… and Settings; the Remote access panel is gone.
  Import… takes a file into the app without writing it, Write writes the dump shown.
- Android app: one brass SETTINGS window in place of Settings… and Tunnel…: the app's section
  (Allow remote access, Port, Web page password) and CAMEX (Join a camex server and the fields
  of the tunnel library). A camex link opened with the app fills it; there is no link field.
- Android app: Start on boot (remote access after a reboot; on for an install that had remote
  access on) and Show log (the log of events under the panel), both kept.
- Android app: when another app holds the port of the page (8085), the page takes the next free
  one (up to 15 further), shows it in the WEB row, logs why, and gives the tunnel that port.

## 1.47.6 — 2026-11-18

- Android app: `bundles/camex` on camex 4.1.2: the tunnel takes a new TCP connection only to the
  app's own web page (its port, a socket of the app); any other gets a reset. Before, with another
  app on the device that embeds camex, its tunnel could serve this app's page, or this tunnel
  another app's page on the same port.

## 1.47.5 — 2026-11-18

- Android app: `bundles/camex` on camex 4.0.1: a tunnel over TCP no longer stalls from the server
  to the client (a frame body read in pieces was lost); UDP is unchanged.

## 1.47.4 — 2026-11-17

- Android app: a programmer that stays plugged in is the app's again after a reboot. Android finds
  it before the user's storage is unlocked and then sees only direct-boot-aware components, so it
  did not find the app chosen with **Always** and did not grant it the programmer; the attach
  activity is direct-boot-aware now (checked on a TV box with Android 10: after a reboot the page
  detects the chip through a camex tunnel, nobody at the device). After an update of the app
  Android takes the grant back until a replug or a reboot.

## 1.47.3 — 2026-11-17

- SigmaStar ISP (`-m sigmastar`): a read sends the bridge's read command (0x11) once, not before
  every I2C part; the bridge dropped a byte at each repeat, so every 25th byte of a CH341A read
  was missing and a verify after a write failed at 0x18 (#97, by @igorssv).
- `tests/ispsim.c`: the simulated bridge drops a byte at a repeated 0x11, as the real one does.

## 1.47.2 — 2026-11-17

- Android app: without a password the page takes only addresses and the names under the camex
  server (its nginx), not any Host name, so a site cannot reach it by DNS rebinding. Web mode:
  the machine's own name is never taken when it is `localhost` (`localhost.<a site>`).
- Android app: the chip the user confirmed binds the app's operation only once it holds the slot
  shared with the page; a busy answer no longer truncates the last dump or keeps a file open.
- Web mode: a stop cuts the open connections and waits for the page's operation to end, so
  stopping remote access no longer frees what a request or an operation still uses (and a port
  that cannot be taken no longer costs memory on every try).
- Android app: the buttons come back after the page's operations even when they ended unseen (the
  screen was off), and the app's own operation after one is not shown as remote; the build takes
  the page it generates, not a `src/web_page.h` left by `make`.
- Android app: stopping or restarting remote access waits for a page's operation that runs (a
  write may take minutes) with the wake lock held, and the new server starts only after it; the
  service ends after it too.
- Android app: the password goes to the page as UTF-8, so one with an emoji matches; a tunnel
  setting the dialog rejects without a field of its own is shown.

## 1.47.1 — 2026-11-17

- Android app: `bundles/camex` on camex 4.0.0 (its server listens on UDP and TCP by default; the
  tunnel library is the same).

## 1.47.0 — 2026-11-17

- Web mode: the password is optional everywhere and checked the same way as in vectis and
  decoder. An empty `-K` means no password (it was refused); without `-K` the password comes
  from `MICROSNANDER_WEB_PASSWORD`. The password is compared by the SHA-256 of both sides, in a
  time that does not depend on it; a `401` says `charset="UTF-8"`.
- Android app: remote access runs without a password too (the page is then open, and the screen
  says so; it needed 4 characters or more). The page's port is 8085 by default, as in vectis and
  decoder (it was 8080; a port saved before stays), and the app gives it to camex as the web
  port by itself: the field in **Tunnel…** is gone.
- `tests/android/remote-e2e.sh`: the default port, and the page without a password.

## 1.46.0 — 2026-11-17

- Android app: `bundles/camex` on camex 3.19.0. **Tunnel…** has the camex fields that came with
  it: the web port for nginx on the server (`--web-port`: the server's nginx then opens the page
  by the client's name without a block per device; it needs a camex server 3.19.0 or later, so
  it is empty unless set) and the server timeout. The app keeps every field of the tunnel
  library, so new ones need no change in the app.
- `tests/android/remote-e2e.sh`: the server sees the web port the app declares.

## 1.45.0 — 2026-11-16

- Android app: remote access through a camex server, built in. With remote access on, **Tunnel…**
  makes the device join a [camex](https://github.com/OpenIPC/camex) server (the tunnel library of
  camex, `bundles/camex`, a submodule pinned to a camex release): server, client name, UDP or
  TCP, server public key, psk, or a camex link with them, pasted or opened with the app. The
  operator, another client of that server, opens the page by the device's address in the
  tunnel. The tunnel runs with the page, reconnects by itself, comes back after a reboot and
  shares the page's notification; only the tunnel network and the server's routes go through
  the VPN. The VPN consent is given once: **Allow VPN…**, or `adb shell appops set
  org.openipc.microsnander ACTIVATE_VPN allow` and `adb shell appops write-settings` (or it is
  lost by a reboot soon after) on a device with nobody at it; without it the
  screen, the notification and the page (`"tunnel"` in `/api/state`) say so, and the app tries
  again every minute.
- `tests/android/remote-e2e.sh`: a camex server and an operator in Docker, the app on an
  emulator, the page through the tunnel, before and after a reboot.

## 1.44.0 — 2026-11-16

- Android app: remote access. With **Allow remote access** and a password in **Settings…**, the
  app serves the page of the web mode (`src/web.c`) on every network of the device, port 8080 by
  default, so an operator elsewhere (the local network, a tunnel) drives the programmer from a
  browser and nobody has to be at the device: a foreground service, with the screen off and from
  boot; a programmer once chosen with Always is the app's on every plug-in and after a reboot
  (a new UsbAttachActivity takes the plug-in). The page and the app share the programmer, one
  operation at a time: each side shows what the other runs, and the page links the last dump
  of either side and shows it in hex. Without a password it does not start; any Host is taken
  then, as a tunnel may come by a name.
- Web mode: `web_stop`, device hooks around each operation, the app's own operations in the same
  slot and the state as JSON, for the app; on Linux nothing changes. A Range of a dump is sought
  with `lseek` (32-bit Android before 7.0 has no `fseeko` with a 64-bit offset).

## 1.43.2 — 2026-11-16

- Android: `-PmicrosnanderAbis` must be a non-empty list of known ABIs (arm64-v8a, armeabi-v7a,
  x86_64, x86), otherwise the build stops with that list (#92); an empty entry
  (`arm64-v8a,,x86_64`) is an error too. An empty value used to pack every ABI of the NDK into
  the APK; the default `arm64-v8a,armeabi-v7a` is unchanged.

## 1.43.1 — 2026-11-16

- Web mode, hex view: an answer that comes after a newer request changes nothing (before, it could
  still set the dump size or go back to address 0, and Go then refused a valid address); a state
  with no dump (the service started again) hides the panel instead of keeping the old bytes.

## 1.43.0 — 2026-11-16

- Android app: a hex view of the last dump (#85), under the status registers, as in the web
  mode: address, bytes and ASCII, 16 bytes a row, 512 bytes a page, 00 and FF dim; Prev, Next and
  Go to an address in hex (up to 12 digits, inside the dump). Only that page is read from the
  file, so a dump of any size opens at once; the panel follows the newest dump.

## 1.42.1 — 2026-11-16

- Android app: the APK carries native code for ARM only, arm64-v8a and armeabi-v7a (phones and
  TV boxes), not for x86_64 (#89); it is smaller. An x86_64 emulator build:
  `-PmicrosnanderAbis=arm64-v8a,armeabi-v7a,x86_64`.

## 1.42.0 — 2026-11-16

- Web mode: a hex view of the last dump (#85), under the status registers: address, bytes and
  ASCII, 16 bytes a row, 512 bytes a page, with 00 and FF dim; Prev, Next and Go to an address in
  hex. The page reads only that part of the dump: `/dumps/<file>` takes `Range: bytes=A-B` (or
  `A-`) and answers 206 with `Content-Range`, 416 past the end; several ranges give the whole file.

## 1.41.1 — 2026-11-16

- Web mode: a file to write that stops coming (no data for 30 s, or the connection closed) is a
  failed Write in the state, with how much came: "The file stopped coming after N of M bytes …:
  nothing was written. Press Write again." Before, the connection was dropped without a word and the
  page kept showing the last result. After a timeout the browser gets 408; the page reads the state
  after it, and when its link breaks during the upload it says so and shows the state.

## 1.41.0 — 2026-11-15

- Android app: a tap on a status register lamp flips that bit (#84). The app detects the chip, asks
  with the bit number, the old and the new value of the register, writes it on every die and reads
  the registers again. The lamps of WEL, BUSY (WIP), SUS, the reserved bits and the one-time LB1–LB3
  take no tap; a lock bit (SRP0, SRP1, SRWD) or a pin bit (QE, HOLD, WPS) gets a warning first. If
  another chip is in the programmer by then, nothing is asked: its registers are shown, and the bit
  is tapped again.
- SPI NOR: a write of chosen bits of one status register (1–3) on every die, each die keeping its
  other bits, read back after: WIP and WEL stay the chip's, LB1–LB3 and the pair SRP0 + SRP1 (one-
  time locks) are never set, Macronix takes no write of registers 2 and 3, SST25 (other bits in
  register 1) and SST26 (block locks) none; register 2 lost by a one-byte write of register 1 on an
  older chip is put back. A register that stays says why: SRP1 (until a power cycle), SRP0 with WP#
  low, or a QE fixed at 1 at the factory.

## 1.40.1 — 2026-11-14

- Web page: the footer text is lighter (`#a08a69`, the `--foot` colour), so it keeps a contrast
  of at least 4:1 on the top of the background; the same colour as the other OpenIPC device pages.
- Android app: the dim text (labels, the lamps and buttons that are off) is the dim colour of the
  web page (`#b09873`), lighter than before (`#8a7455`), which was too dark on the panel.

## 1.40.0 — 2026-11-12

- SPI NOR: GigaDevice GD25S512MD, two GD25B256D dies of 32 MB in one package, read, written and
  erased as one 64 MB chip, as its datasheet says. Its dies answer with the ID of the GD25Q256C
  (`C8 40 19`), which was detected before, with only the first die: at that ID the second die is
  looked for now, by the die select (C2h) and the active die ID (F8h), which a single die does
  not know.

## 1.39.0 — 2026-11-09

- Web page: during a read or a write, the speed and the time left under the chip, counted by the
  clock between two states and smoothed; it starts again with the verify.
- Web page: the browser tab has an icon, a round lamp in the colour of the state: amber at work,
  green when done, red on a failure or with no link, grey when idle.
- Web page: with less motion asked for in the system (`prefers-reduced-motion`), the bar does not
  run, it stays lit, and the lamps and buttons do not blink.

## 1.38.0 — 2026-11-08

- Web page: a bar of 20 segments replaces the dial. It fills amber as the operation goes on, turns
  green over the same segments during the verify, runs a light when there is no percentage (Detect,
  Erase, Registers), is all green at the end and red where a failure stopped.
- Web page: the state is in the title of the browser tab; labels and the footer are easier to read;
  the button of the running operation keeps its colour.
- Web mode: Erase, Write and Clear protection now need the chip confirmed, as Self-test did: a request
  that does not name it gets 400, before an upload takes space.
- Clear protection now detects the chip and asks first, on the page and in the Android app, and
  goes only to the chip confirmed. On the page it is off without a chip.
- Web mode: without `-K`, on an address other than 127.x, the service says at the start that anyone
  who reaches the port can erase or write the chip.

## 1.37.0 — 2026-11-08

- SPI NOR: XT25Q32F, XT25Q256F, XT25W512B, ZB25VQ32D, PY25F256LD and PY25F512LD added, checked
  against their datasheets (the XT25Q32F against two chip databases, Linux among them).
  0B6018 is the XT25Q128D, as its datasheet says, and 0B4015 the XT25F16B, as Linux names it;
  they were listed as XT25F128D and XT25F32B.
- The 1.8 V warning now covers the XTX XT25Q series and the Puya PY25F..L series; the XT25W
  series is shown as 1.65-3.6 V.
- SPI NAND: Fudan FM25G04C, FM25LG01B and FM25LG02B added from their datasheets. The two
  FM25LG chips are 1.8 V.
- SPI NAND: on the Fudan FM25G01B and FM25G02B, and on the new FM25LG01B and FM25LG02B, the
  on-die ECC is turned on in the feature register B0h, where their datasheets put it, not in
  90h. It is off after power up, so on the FM25G01B and FM25G02B the on-die ECC was never on.

## 1.36.0 — 2026-11-08

- CH347: the chip select goes inside the SPI data frames on the CH347T with firmware 0341 or
  newer and on the CH347F. A write goes as full-duplex frames, its last frame held until CS
  high and sent with it, so a write enable or a page program is one USB round trip instead of
  a round trip and a separate CS packet. Writes are about 30 % faster: 16 MB of random data on
  a W25Q128BV in 170 s instead of 240 s. The firmware version is read at the start and
  printed; older CH347T firmware, or one that does not answer, keeps the CS packets.

## 1.35.0 — 2026-11-08

- `-r -v` reads the chip a second time and compares it with the first read as it goes. The
  dump is saved only when both reads are the same; when they differ, the first difference is
  printed, nothing is saved and an earlier dump of that name stays. A loose clip or socket,
  long wires or a clock too fast for them show up this way, before the dump is relied on.

## 1.34.0 — 2026-11-08

- SPI NOR: `-e` erases in 4 KB and 32 KB blocks where the chip's SFDP table lists those
  erase commands: a range goes with 64 KB commands where it covers whole sectors and with
  32 KB and 4 KB ones at its ends, so `-a` and `-l` can be multiples of 4 KB. Only where the
  table says 4 KB erase works all over the chip: a chip without such a table (M25P has 64 KB
  sectors only), with mixed sectors (a sector map table) or a Spansion part (S25FL-S has 4 KB
  parameter sectors at one end) erases as before. Detection prints the erase
  blocks found.
- `-e` refuses an address that is not on an erase block, as it did a length: before, the
  whole sector around it was erased, past the start of the range.
- `-e -v` reads the erased range back and checks that every byte is 0xFF, naming the first
  one that is not (SPI NOR and the EZP programmers; on SPI NAND blocks with a factory
  bad-block mark stay as they are, so it refuses there).

## 1.33.0 — 2026-11-08

- `-i` of an SPI NOR chip says what of it is read-only. For a Winbond W25Q of 1 MB and more
  (and the W25M of W25Q dies) it gives the address range from the tables of the datasheet:
  block protect bits, TB, SEC (4 KB steps) and CMP, the 4-bit layout of the chips of 32 MB and
  more; with WPS set, that the individual block locks are on. For the other chips it says
  whether a protect bit is set; for SST26 that its blocks are locked at power-up. A read that
  fails fails `-i`.
- `-i` of a W25Q shows its 64-bit unique ID (4Bh), of each die on a W25M.
- `-O <file>` saves the three 256-byte security registers of a W25Q (48h; 768 bytes, of each
  die on a W25M). A chip over 16 MB is taken out of the 4-byte address mode first, as the
  commands have another format there. Nothing is written to the registers and their lock bits
  are not touched.

## 1.32.0 — 2026-11-08

- SPI NAND: a page with an ECC error the chip cannot correct is read from the array up to
  three times before the read fails. An error that the next read does not have, as from a
  weak cell or noise on the lines, no longer stops a read; the page is printed. With `-k` a
  page is skipped only after the third read; `-I` still reads each page once.

## 1.31.0 — 2026-11-08

- 32 SPI NAND chips more, 167 in all: Macronix MX35UF1GE4AC, MX35UF1G24AD, MX35UF2GE4AC,
  MX35UF2G24AD, MX35UF4G24AD; Winbond W25N512GV, W25N512GW, W25N01JW, W25N02KW;
  Kioxia (Toshiba) TC58CYG0S3H, TC58CYG1S3H, TC58CYG2S0H and their RAIJ parts, TH58CYG3S0HRAIJ;
  Micron MT29F2G01AAAED, MT29F8G01ADAFD, MT29F8G01ADBFD; GigaDevice GD5F1GQ4RExxH, GD5F2GQ4RE,
  GD5F2GQ5RExxH, GD5F4GQ4UA, GD5F4GQ4RC, GD5F4GM8UE, GD5F4GM8RE; XTX XT26G04A, XT26Q01D; Etron
  EM73C044VCC, EM78D044VCF, EM78E044VCA, EM78F044VCA. Each one has the same size, page, spare
  area and block in at least two independent chip databases; how it reports an uncorrectable
  ECC error, its planes and its dies are taken from them as well.
- The supply voltage by the name: 1.8 V for Kioxia TC58CY and TH58CY, Micron MT29F..ADB, Etron
  EM78 and XTX XT26Q.

## 1.30.0 — 2026-11-08

- 143 SPI NOR chips more, 434 in all: each one checked in at least two independent chip
  databases, with the same size, a 64 KB erase with D8, and B7 for the 4-byte mode of the
  chips over 16 MB. Among them Eon EN25P, EN25F, EN25S, Adesto AT25DF and
  AT25SF, Macronix MX25R, MX25V and MX25U, GigaDevice GD25D, GD25LD and GD25LF, Winbond
  W25Q..JV-M and W25P, XMC XM25QH64B and XM25QH128B, Fudan FM25M4AA, Dosilicon DS25M4AB.
- The supply voltage by the name for the new series: 1.8 V for Eon EN25S, ISSI IS25WQ, Adesto
  AT25DL, Microchip SST25WF, Dosilicon DS25M and Fudan FM25M; 1.65-3.6 V for Macronix MX25R and
  AT25DF021A. Fudan FM25M04A, FM25M08A, FM25M16A, FM25M32B and FM25M64A, already in the list,
  were shown as 3.3 V chips; they are 1.8 V parts.

## 1.29.0 — 2026-11-08

- A SPI NOR chip that is not in the table is found by its SFDP table (JESD216), when it has
  one: the size, the sector erase (64 KB, or the largest type below it, with its command) and
  the 4-byte mode (entered with B7, left with E9) come from the chip. It is named `SFDP-` and its
  ID. A chip over 16 MB without both B7 and E9 in its table is used up to 16 MB; a chip that takes
  4-byte addresses only is not used.

## 1.28.0 — 2026-11-08

- `-c <file>` compares the chip with a file and writes nothing: from `-a`, as long as the file
  or `-l`; `Status: OK` or the first difference, as `-v`.
  A file longer than the chip from `-a` is refused unless `-l` says how much of it to compare;
  a file that is no regular file is refused before it is read.
- SPI NOR: pages of all 0xFF are not programmed, as on SPI NAND: they change nothing, and an
  image with empty areas writes faster.
- CH347: two slower SPI clocks, `-S 937.5K` and `-S 468.75K`. The answer to the SPI
  configuration is read into a buffer of its full length: firmware that sends the whole
  configuration back no longer fails the start.
- A difference found by `-v` or `-c` on a CH347 at 30 MHz or more suggests `-S 15M`.
- An ID of `ff ff ff` or `00 00 00` says that no chip answered and what to check. An ID read
  that fails on USB says so instead.

## 1.27.0 — 2026-11-08

- SPI NAND factory bad blocks: a block whose first or second page has a byte other than 0xFF at
  the start of its spare area (read with the ECC off) is bad from the factory. `-e` leaves it as
  it is and prints it, instead of erasing the mark away. A write does not put data into it:
  without `-k` it stops there, with `-k` the whole block is skipped and the data goes on in the
  next one; a `-k` read skips the same blocks. `-b` lists the marked blocks of the chip or of
  `-a`/`-l`.
- A raw image (`-d`) is the physical chip: it is written and read with `-k` as it is, marked
  blocks too, so a raw dump of a chip goes back onto it unchanged.
- `-ee` erases the blocks with a factory bad mark too, for a mark that is wrong; the mark is
  gone for good.
- SPI NAND spare area sizes, checked against the datasheets and other databases: W25N01KV 96
  bytes (was 64), TH58CVG3S0HRAIJ 256 (was 128), GD5F2GQ4UA 64 (was 128), MT29F4G01AA 64 (was
  128). A raw dump (`-d`) of these chips now has the whole spare area of every page.

## 1.26.0 — 2026-11-07

- SPI NOR over 16 MB: a write enable goes before the commands that enter and leave the 4-byte
  address mode. Micron N25Q and MT25Q, W25Q256FV and XM25Q256C/512C take them only after one;
  without it they stayed in 3-byte mode, and an erase or a write above 16 MB went to the start
  of the chip. The write enable latch is cleared after.
- Ctrl+C stops an operation at its next step, out of the 4-byte address mode and with chip
  select high, instead of leaving a chip in that mode (a board then does not boot from it
  until a power cycle). A second Ctrl+C quits at once.
- The chip with the ID `EF 71 19`, listed as W25Q512JV, is the W25M512JV: two W25Q256JV dies
  of 32 MB. Each die is now selected with the die select command (C2h) for its part of a
  read, write or erase, and `-u` and `-uu` go over both; the upper 32 MB used to go to the
  first die. The W25Q512JV, `EF 40 20`, stays as it was.

## 1.25.1 — 2026-11-05

- Android app: the message of the last operation goes away when the next one starts, so an old
  `Read failed` no longer stands under a read that is running. The programmer, the chip and
  the voltage warning stay.

## 1.25.0 — 2026-11-05

- SigmaStar ISP (`-m sigmastar`): the SPI flash of a SigmaStar (MStar) board through the ISP
  bridge of its SoC over I2C, without desoldering, to bring back a board with a broken
  loader. The I2C master is that of the CH341A or the CH347 (CH347T in mode 1, CH347F),
  chosen with `-P` or by itself; the SoC's UART goes to it (TX to SDA, RX to SCL, GND).
  `-S` is the I2C clock in this mode (20K, 100K, 400K, 750K); `-q` lists the I2C addresses
  that answer, alone or before the operation (`-m sigmastar -i -q`). Every operation and
  SPI NOR and SPI NAND work as with a chip in the socket; not in the web mode or the app.
  The CH341A and the CH347 drivers get I2C transactions.

## 1.24.0 — 2026-11-05

- `-r`, `-w` and `-v` go in parts of whole blocks, about 64 KB, instead of keeping the whole
  range in memory, so a board with little memory reads and writes a chip of any size. A file
  that does not fit the memory no longer ends in `Malloc failed`. In one piece as before, with
  the memory that takes: `-k`, `-d`, the EZP programmers and a file that is no regular file.
- `-r` writes to a new file next to the dump and puts it in place at the end: a bad path or a
  read-only dump fails before the read, a read that fails leaves no half dump and an earlier
  dump as it was. An earlier dump stays the same file, with its owner and permissions. While
  it runs, the disk holds both. A symbolic link, a FIFO or a device is written directly, and so
  is a dump in a directory that takes no new file.

## 1.23.0 — 2026-11-05

- Release file `microsnander-linux-mips`: a static binary for big-endian MIPS (MIPS32r2,
  soft-float), for Atheros and Qualcomm routers. `ci/build-musl.sh mips` builds it.

## 1.22.0 — 2026-11-05

- Release file `microsnander-linux-mipsel`: a static binary for little-endian MIPS (MIPS32r2,
  soft-float), for MediaTek routers and Ingenic cameras. `ci/build-musl.sh mipsel` builds it.
- Web mode: the threads are joined, not detached. In the static mipsel build a detached thread
  could fault as it ended, and the service went down, for example after a request without the
  password of `-K`.

## 1.21.2 — 2026-11-04

- Web mode and Android app: a Macronix SPI NOR shows its one status register with its own
  bit names (SRWD, QE, BP3, BP2, BP1, BP0, WEL, WIP). What the reads of status registers 2 and
  3 return on these chips is not shown as those registers any more.
- `-i` prints one status register for Macronix chips, and `-t` reads their protection right:
  BP3 counts, there is no TB and no CMP.
- SPI NOR: `-u`, erases and writes clear CMP and SRP1 with the two-byte WRSR too, for the chips
  that do not know WRSR2. Those chips failed with the register staying as it was.

## 1.21.1 — 2026-11-04

- SPI NOR chips of Macronix with the ID `c2 20 xx` (MX25L4005A up to MX25L51245G) were taken
  for the SPI NAND MX35LF2G14AC since 1.10.0: that entry compares only `c2 20`, and SPI NAND
  is tried first. Erases and writes would have gone out as SPI NAND commands. An ID of the
  NOR table now wins over a 2-byte SPI NAND entry, and a chip whose feature registers all
  read 0xff is not a SPI NAND, whatever its ID. Both come before any write to the chip.
- Macronix SPI NOR: `-u`, erases and writes failed with `status register 3 stays 0x07`. On
  these chips the reads of status registers 2 and 3 return something else, and they are no
  longer taken for CMP, SRP1 and WPS. BP3 (bit 5) is cleared with the other BP bits.

## 1.21.0 — 2026-11-04

- SPI NOR: `-uu` clears the protection as `-u` does, and then QE (quad enable), which `-u`
  keeps: bit 1 of status register 2, also with the two-byte WRSR for the chips that do not
  know WRSR2, bit 6 of status register 1 on Macronix chips. A QE that stays set, as on the
  parts where the factory fixes it, is told, and a chip without the bit has nothing to
  clear. A board that reads the chip in quad mode may not boot without QE. Command line only.

## 1.20.2 — 2026-11-04

- SPI NAND: a USB transfer that fails now fails the operation. The result of a read from the
  cache and of a status read was not looked at: a read ended with `Status: OK` and wrong data,
  a write programmed a page over data it had not read, and page data that never reached the
  chip still ended in a program command and `Status: OK`. The read, write or erase stops with
  a message, and the failed page is not kept. So does the detection, when the ECC setup fails.

## 1.20.1 — 2026-11-04

- Faster SPI NAND reads: the ECC check of a page takes the status its ready poll has already
  read, with no second status read per page. CH347: CS low goes in the same USB transfer as
  the command after it, one round trip less for every SPI transaction. 1 MB from a W25N01G
  through the CH347: 1.93 s before, 1.48 s now. The CH341A is bound by its own SPI clock
  (about 110 KB/s, as with SPI NOR).

## 1.20.0 — 2026-11-04

- Self-test in the web mode and the Android app: a **Self-test** button runs `-t` on the
  first block of the chip — Detect first, then a question naming the chip found, and only
  that chip is tested. The protection and the verdict (`OK`, `PROTECTED`, `FAILED`) are the
  message; a block that does not come back is saved in the dump directory (`-o`, the app's
  dumps). `ms_selftest()` in the operations; the self-test keeps its lines for them.

## 1.19.1 — 2026-11-04

- SPI NAND: the FORESEE F35SQA001G and F35SQA002G are fully unlocked. They power up with the
  block lock register at 0x7c (BP3..BP0 and TB at bits 6..2); the unlock kept BP3 and TB
  (0x44), and the first 8 MB took no erase and no program. After the unlock of every maker,
  BP bits left in the register are cleared as well, and a register that stays locked is
  told instead of erases and programs that fail.

## 1.19.0 — 2026-11-04

- `-t`: a short self-test of the chip, with nothing to prepare. It reads the protection
  (SPI NOR: BP, TB, CMP, SRP; SPI NAND: the block lock register when found), then takes one
  block — the first by default, where a locked loader usually is, or the one at `-a` —
  keeps its data, erases it, writes a pattern, reads it back and puts the data back. One
  line at the end: `OK` (exit 0), `PROTECTED` (2) or `FAILED` with the first wrong address
  (1). With protection bits set it stops before any erase and leaves them as they are
  (`-u` clears them); a block that takes the commands and keeps its data with no bit set is
  `PROTECTED` too. Old data that does not come back is saved to
  `selftest-<chip>-0x<address>.bin`. SPI NAND: block 0 only, its spare area besides the ECC
  is not kept; an SST26 is told that its blocks lock at power-up. Not with `-d`, `-I`, `-k`.
  With the EZP programmers (whole-chip erase only) it reads the block twice.

## 1.18.2 — 2026-11-04

- Unprotect (`-u`, Clear protection in the web mode and the app) also clears SRP0 and TB
  when no BP bit is set: a chip with SRP0 alone (SR 80 00 00) kept it and the message said
  the protection was cleared. Every status register is read back after its write; one that
  stays says why: SRP0 with the WP# pin low, SRP1 (locked until a power cycle), or a chip
  that does not take the write. Bit 6 of SR1 is kept (QE on Macronix-type chips).

## 1.18.1 — 2026-11-03

- Erase and Write ask nothing and open no file picker without a chip (#42). The Android
  app runs Detect first and names the chip found in its question; the web page keeps
  Erase and Write off until a chip is known and runs Detect again before the question.
- `-h` text without missing spaces. The READMEs say what `-W` refuses (the operations,
  `-v`, `-S`, `-d`, `-I`, `-k`) and that `-K` and `-o` go with `-W` only.

## 1.18.0 — 2026-11-03

- No libusb: microsnander talks to the programmers through the Linux usbfs itself
  (`src/usbfs.c`: devices from `/dev/bus/usb`, bulk and control transfers by ioctl, URBs
  for the asynchronous CH341A transfers, the kernel driver let go and given back with
  `USBDEVFS_DISCONNECT`/`CONNECT`, the file descriptor of the Android app). The drivers
  do not change. The static binaries need no libusb build and are smaller (x86_64 220 KB
  instead of 319 KB); the Android app builds without it too. `make LIBUSB=1` builds
  against libusb-1.0 as before, CI builds both.

## 1.17.1 — 2026-11-03

- Write in the web mode and the Android app goes from the file in parts of 64 KB, read
  again for the verify, instead of the whole image in memory: a SPI NAND image of
  hundreds of MB on a TV box with little memory. The web mode keeps the uploaded file,
  without a name, in the `-o` directory until the write ends; no place for it there is
  an error before the write starts.

## 1.17.0 — 2026-11-03

- A warning about 1.8 V chips: the supply voltage is taken from the chip name (56 SPI NOR
  and 20 SPI NAND chips of 1.8 V, 15 SPI NOR chips of 1.65-3.6 V, by their datasheets).
  After a 1.8 V chip is found the console prints a warning, the web page lights the Chip
  lamp red and shows it, the Android app shows it too; `/api/state` and the app get the
  `voltage` and the `warning`. With the CH341A the warning also reminds that the black
  board puts 5 V on the chip lines unless it is modified for 3.3 V.
- Chip names: the Micron N25Q entries are N25Q..A11 (1.8 V) and N25Q..A13 (3 V), as the
  parts are named, instead of one name for both; `W25Q80` (EF 50 14) is `W25Q80BW`.
- The EEPROM support is removed: the I2C (24Cxx) and Microwire (93Cxx) EEPROM code of
  the original SNANDer (`make EEPROM_SUPPORT=y`, options `-E`, `-8`, `-f`) and the
  build option (#14). The release binaries were built without it and do not change.
  The READMEs say that EEPROM chips are not supported.

## 1.16.4 — 2026-11-03

- Release: the signer check also reads the `V2 Signer: certificate SHA-256 digest` line
  of `apksigner` from build-tools 37, the one on the CI runner. Its output in the 1.16.3
  run showed the project's certificate, under that name; 1.16.3 was not published.

## 1.16.3 — 2026-11-03

- Release: the signer check takes the digest from any `Signer ... certificate SHA-256
  digest` line of `apksigner` (newer versions name the signer by its SDK range) and
  prints the whole output when there is none. 1.16.2 was not published either: its
  check found no signer line.

## 1.16.2 — 2026-11-03

- Release: the check of the APK signer tries the build-tools from the newest down until
  `apksigner` runs, and prints its output when none does. On the CI runner the newest
  `apksigner` gave no signer, so 1.16.1 was not published; this is the first release with
  `microsnander-android.apk`.

## 1.16.1 — 2026-11-03

- The Android app is in the release: `microsnander-android.apk`, signed with the
  project's own release key (a CI secret), next to the Linux binaries; the release checks
  its signature and version. The debug APK stays a CI artifact.
- The release key is a secret of the `release` environment, which only `main` may use:
  branch and pull request builds never reach it. The release checks that the APK is
  signed with the project's certificate; a fork without the key still publishes the
  Linux binaries.
- Android TV banner: the name on two lines, "Micro" / "SNANDer", in a larger size
  (OpenIPC brand 0.5.0).
- Checked on hardware: write of a 1 MB file from the file picker with verify, on an
  Android 10 TV box with a CH341A and a 3.3 V W25Q128 (erase 55 s, write and verify 52 s);
  two full reads identical.

## 1.16.0 — 2026-11-03

- Android app (`android/`, minSdk 21): Detect, Read, Erase, Write and Registers as in
  the web mode, with a CH341A, CH347 or EZP programmer on the USB host port of a phone or
  TV box, no root. The dump `flash-YYYYMMDDHHMM-CHIP.bin` goes to Downloads; Save as… and
  Share. The page style of the web mode; launcher icon and TV banner of the OpenIPC apps.
- The same C code in both: the operations moved from `web.c` to `src/ops.c`, and the
  drivers open their USB device through `src/usb.c`, which in the app takes the file
  descriptor of the Android USB manager (`libusb_wrap_sys_device`, no device discovery).
- CI builds the app (lint without warnings) and keeps a debug APK as an artifact.
- `tests/ch347sim.c`: a CH347 opened from a file descriptor.

## 1.15.0 — 2026-11-03

- Web mode: `-W [address:]port` runs microsnander as a service with a page in the
  browser: Detect, Read, Erase, Write and Registers for the programmer that is
  connected. `-K <password>` asks for a password (HTTP basic authentication), `-o <dir>`
  is where Read saves the dumps.
  - Read: the whole chip, or the `-a`/`-l` range given at the start, into
    `flash-YYYYMMDDHHMM-CHIP.bin` (the range adds `-0xADDRESS-0xLENGTH`), which the
    browser downloads too.
  - Erase: the whole chip. Write: a file from the browser, from address 0, then read
    back and compared.
  - Registers: the bits of status registers 1–3 and Clear protection (as `-u`), for SPI
    NOR through the CH341A or the CH347.
  - One operation at a time, in a thread of its own; the page shows its progress on a
    gauge. The programmer is opened for each operation and closed after it.
  - The page has the style of the other OpenIPC tools: lamps, gauge, display, brass
    buttons, and a lamp for every status register bit.
  - A second read in the same minute does not replace the first dump: `-2`, `-3`, ...
  - Access: an operation needs a header that only the page sends (no erase or write from a
    page of another site); a request has to name this machine by its IP address,
    `localhost` or its host name (DNS rebinding); only regular dump files are served, never
    links; an empty `-K` is refused. A thread for each connection, up to 16, so a slow
    client does not hold the others; errors of `accept()` do not stop the service.
  - `-d`, `-I`, `-k` and the EEPROM options are refused with `-W`.
- `-a` and `-l` that are not numbers are refused (they were taken as 0).
- `src/web.c`: a small HTTP/1.0 server, no library needed. The page is
  `src/web_page.html`, built into the program.
- `tests/websim.c` runs `web.c` with a fake flash: the requests, the password, the
  operations, the dump names and downloads.
- Checked on hardware: CH347 (detect, registers, read of 16 MB in 7 s, download, erase,
  write and verify), CH341A (registers, clear protection) and EZP2019+ (detect; the
  registers are reported as not available).

## 1.14.1 — 2026-11-03

- SPI NOR writes are 2–3 times faster on the CH341A and the CH347 (#29). Writing
  was limited by USB round trips, not by the SPI clock:
  - the protection is cleared once before a write, not before every 256-byte page
    (three status register reads a page);
  - short writes while CS is low (an opcode, an address) are held in
    `spi_controller.c` and go out with the data, the read or the CS high that follows,
    in one transfer: a page program or a status read is one transfer instead of up to
    five;
  - CH347: a short command and its answer (a status read) are one full-duplex
    transfer;
  - CH341A: chip select goes out with the next stream instead of as a USB transfer of
    its own.
- Measured on hardware with the same chip (W25Q128, 16 MB) and a full-chip write:
  CH347 455 s → 152 s, CH341A 584 s → 256 s. Read-backs identical.
- `tests/spisim.c` checks the held writes against a recording programmer;
  `tests/norsim.c` checks that a write clears the protection once; `tests/ch347sim.c`
  checks the full-duplex transfer.

## 1.14.0 — 2026-11-03

- EZP2019, EZP2019+ and EZP2023 programmers (USB `1fc8:310b`, `310c` or `310d`; the
  ID does not tell the model, an EZP2019+ reports `310b`), `-P ezp`,
  for SPI NOR chips up to 16 MB. They run the SPI bus in their own firmware and take
  whole operations only. The chip is found in the SPI NOR table by the JEDEC ID that
  the programmer reports. Then:
  - `-r`, `-w` and `-v` work as with the other programmers;
  - `-e` erases only the whole chip; erasing a part is refused;
  - `-w` reads the range first and refuses to write over data that is not erased;
  - the status registers can be neither read nor written, so there is no `-u`;
  - no SPI NAND.
- A read stream of these programmers starts right only at a multiple of 256: the read
  starts there and drops the bytes before the address.
- Checked on hardware: EZP2019+ (`1fc8:310b`) with a W25Q128 (16 MB). Chip erase 40 s, full read
  135 s, full write 137 s (plus about 136 s each for the erased check and `-v`). Reads
  at odd addresses and up to the chip end, and a 4097-byte write at `0x1001`, are
  identical to the expected data.
- `tests/ezpsim.c` runs `ezp.c` against a fake libusb that plays the programmer.
- README: the EZP programmers in the requirements, `-P ezp` and the udev rules.

## 1.13.1 — 2026-11-03

- SPI NOR unprotect keeps the quad enable bit (QE) of status register 2 and clears
  only its protection bits, SRP1 and CMP (#30). QE protects nothing. Clearing it could
  stop a SoC that boots with quad reads, and on parts with QE fixed at 1 (W25Q128JV
  "Q") the unprotect wrote status register 2 again before every page program. Found on
  hardware: a W25Q128JV with QE fixed on a CH341A.
- `tests/norsim.c`: a chip with QE fixed at 1 (status register 2 is never written)
  and a chip protected with CMP (CMP cleared, QE kept).

## 1.13.0 — 2026-11-03

- CH347 programmers: CH347T (`1a86:55db`, mode 1, SPI interface 2) and CH347F
  (`1a86:55de`, interface 4), in the same build as the CH341A. The kernel driver, if
  one has taken the interface, is detached for the run and attached back after it.
- `-P ch341a|ch347|auto` chooses the programmer. By default (`auto`) the one
  connected is used; with several connected microsnander asks for `-P`.
- `-S 60M|30M|15M|7.5M|3.75M|1.875M` sets the SPI clock of the CH347; the default is
  30 MHz, within the 50 MHz of the plain READ command of most chips.
- `-S` with the CH341A, whose clock is fixed, is an error, given before the
  programmer is opened. Two programmers of the same kind connected: refused, as it is
  not known which one would be opened.
- Every CH347 answer is checked: a write must be acknowledged with status 0, a read
  answer must carry the read command and as many bytes as its length says.
- EEPROM chips (`EEPROM_SUPPORT=y` builds) stay CH341A-only.
- Checked on hardware: CH347T with a W25Q128JV (16 MB): chip erase 34 s, full read
  7.2 s at 30 MHz and 5.2 s at 60 MHz (the CH341A reads 8 MB in 68 s), full write
  485 s (writes are limited by USB round trips per page, #29), write with verify, all
  read-backs identical.
- `tests/ch347sim.c` runs `ch347_spi.c` against a fake libusb that plays a CH347:
  configuration, chip select, writes and reads in 510-byte packets, CH347F interface.
- README: the CH347 in the requirements, `-P` and `-S` in the usage, one udev rule
  for both programmers.

## 1.12.2 — 2026-11-03

- SPI NOR: the chip is ready when the write-in-progress bit of the status register is
  clear, whatever the other bits are. Before, a status with only the write enable latch
  set counted as busy, and a busy chip with a protection or quad enable bit set counted
  as ready, so a command could go to a chip still erasing or programming (#27).
- SPI NOR: the busy timeouts are wall-clock time. They were a count of status reads,
  and a status read over USB takes much longer than the delay between them, so a sector
  erase on a chip that never got ready waited many minutes. A timeout now fails the
  erase, and the write reports only the pages that finished.
- SPI NOR unprotect (`-u`, and before an erase or write): a status register 2 or 3 that
  reads `0xFF` is taken as missing and left alone. On chips without them (XM25QH64A) the
  unprotect wrote to a register that does not exist, the chip ignored it, and the write
  enable latch stayed set, so `-u` printed a timeout and the next erase hung. Found on
  hardware: CH341A, XM25QH64A. The latch is also cleared after every unprotect write.
- `tests/norsim.c`: a chip without status registers 2 and 3, a chip with the quad
  enable bit set and busy after every erase and program, a chip that never gets ready;
  every simulated chip checks that only status reads go to it while it is busy.

## 1.12.1 — 2026-11-03

- CH341A: the static release binaries detach the kernel driver again. The detach was
  under `__gnu_linux__`, which the musl toolchain does not define, so on kernels where
  `spi-ch341` binds the programmer the release binaries stopped with
  `LIBUSB_ERROR_BUSY` (#24). Found on hardware: CH341A, kernel 7.0. The kernel driver is
  attached again when microsnander exits.

## 1.12.0 — 2026-11-03

- SST25VF-type SPI NOR chips without a 256-byte page program are written with a byte
  program for an odd first or last byte and AAI word program for the rest; their
  status register protection (BP3, BPL) is cleared like on other chips (#22). This is
  slow on the CH341A: one SPI command per two bytes.
- SST26-type SPI NOR chips: the protection is cleared with the global unlock ULBPR, and
  they are erased in 4 KB sectors, as their blocks at the start are 8 KB and 32 KB.
- Back in the table: PCT25VF020B, PCT25VF040B, PCT25VF080B, PCT25VF016B, PCT25VF032B,
  PCT26VF016, PCT26VF032 (291 SPI NOR chips). PCT25VF010A stays out: it has no JEDEC
  READ ID.
- SPI NOR: the write enable goes after the unprotect step before a page program and a
  chip erase. Clearing the protection writes the status register, which clears the
  write enable latch, so the first page program or a chip erase of a protected chip did
  nothing.
- `tests/norsim.c` simulates an ordinary, an SST25VF-type and an SST26-type chip and
  checks chip erase, sector erase, and a write at an odd address with an odd length.

## 1.11.1 — 2026-11-03

- SPI NAND OOB size: 128 bytes for TOSHIBA TC58CVG0S3H and TC58CVG1S3H (was 64), 256
  bytes for TOSHIBA TC58CVG2S0H and KIOXIA TC58CVG2S0HRAIJ (was 128). It changes raw
  dumps with `-d`, which now take the whole spare area of each page. A raw dump of these
  chips made by an older version has the old page stride and cannot be written back as
  it is: pad each page with `0xFF` to the new OOB size first.
- Raw writes (`-d -w`) take whole pages of data + OOB only, starting on a page; a raw
  image made with another OOB size is refused instead of landing shifted on every page.
- README: a section on chips whose data other sources give differently and that are
  not checked on hardware yet; the title is MicroSNANDer.

## 1.11.0 — 2026-11-03

- 157 more SPI NOR chips, 284 in all: GD25Q20C, GD25Q40C, GD25Q80C, GD25LQ80C,
  GD25WD80C, GD25WQ80E, GD25LQ16C, GD25WQ16E, GD25LQ32E, GD25WQ32E, GD25LQ64E,
  GD25LQ128D, GD25F256F, GD25LB256E, MX25L4005A, MX25L8005M, MX25U1635F, MX25U3235F,
  MX25U6435F, MX25U12835F, MX25U25643G, MX25U51245G, S25FL512S, EN25XQ128A, EN25Q256,
  W25Q32JWIM, W25Q64JVIM, W25Q64JWIM, W25Q256JW, W25Q256JWIM, W25Q512JV, W25Q512JVIM,
  W25Q512NW, W25Q512NWIM, M25P05, M25P10, M25P20, M25P40, M25P80, M25P32, M25P64,
  N25Q016A, N25Q032A, N25Q064A, N25Q128A, MT25QU256AB, MT25QU512AB, XM25QH10B,
  XM25QH20B, XM25QU41B, XM25QH40B, XM25QU80B, XM25QH80B, XM25QU16B, XM25QH16C,
  XM25QW16C, XM25QW32C, XM25LU32C, XM25LU64C, XM25QW64C, XM25LU128C, XM25QW128C,
  XM25QH256C, XM25QU256C, XM25QW256C, XM25QH512C, XM25QU512C, XM25QW512C, ZB25LQ16,
  ZB25LQ32, ZB25LQ64, ZB25LQ128, BY25D05AS, BY25D10AS, BY25D20AS, BY25D40AS,
  BY25Q40BL, BY25Q40BL, BY25Q80BS, BY25Q16BL, BY25Q32AL, BY25Q64AL, BY25Q128EL,
  BY25Q256ES, XT25F04D, XT25F08B, XT25F08D, XT25Q16D, XT25Q64D, XT25F128D, IS25LQ010,
  IS25LQ020, IS25WP040D, IS25LP080D, IS25WP080D, IS25WP016D, IS25WP032D, IS25WP064D,
  IS25WP128F, IS25LP256D, IS25WP256D, IS25LP512M, IS25WP512M, FM25W04, FM25Q04,
  FM25Q08, FM25Q04A, FM25M04A, FM25Q08A, FM25M08A, FM25M16A, FM25M32B, FM25M64A,
  P25D05H, P25D10H, P25D20H, P25D40H, P25D80H, PY25Q64HA, PY25Q32HB, A25L10PU,
  A25L20PU, A25L040, A25LQ080, A25L080, A25LQ16, A25LQ32, A25L032, A25LQ64, ES25P10,
  ES25P20, ES25P40, ES25P80, ES25P16, ES25P32, ES25M40A, ES25M80A, ES25M16A,
  DQ25Q64AS, DQ25Q128AL, MD25D20, MD25D40, LE25U20AMB, LE25U40CMC, ZD25Q16A, ZD25Q32A,
  ZD25Q64A, ZD25Q128A, ZD25Q16B, ZD25Q32B, ZD25Q64B, ZD25Q128B, PCT25VF064C, ZD25Q16C,
  ZD25Q32C, ZD25Q64C, ZD25Q128C.
- Not added: SST25VF-type chips without 256-byte page program (PCT25VF010A to
  PCT25VF032B: they need byte or AAI programming) and SST26-type chips whose blocks
  stay locked without the ULBPR command (PCT26VF016, PCT26VF032).
- `tests/norsim.c` checks that every SPI NOR chip of the table is detected by its own
  JEDEC ID.

## 1.10.1 — 2026-11-03

- SPI NAND erase: a block that fails to erase fails the whole erase. The next block
  overwrote the status, so `-e` ended with `OK` unless the failed block was the last
  one (#18). The erase still goes on with the other blocks, prints each failed block
  and the number of failed blocks at the end.

## 1.10.0 — 2026-11-03

- 54 more SPI NAND chips, 135 in all: GIGADEVICE GD5F2GQ4UA, GD5F1GQ4RE, GD5F2GQ5UE,
  GD5F2GQ5RE, GD5F1GM7UE, GD5F1GM7RE, GD5F2GM7UE, GD5F2GM7RE; ESMT F50D1G41LB(2M);
  WINBOND W25N01KV, W25N01KW, W25N01GW, W25N04KV, W25N04KW; MXIC MX35LF2G14AC,
  MX35UF1G14AC, MX35UF2G14AC, MX35LF1G24AD, MX35LF2G24AD, MX35LF4G24AD,
  MX35LF2G24AD-Z4I8, MX35LF4G24AD-Z4I8, MX35UF1GE4AD, MX35UF2GE4AD, MX35UF4GE4AD;
  KIOXIA TC58CVG0S3HRAIJ, TH58CVG3S0HRAIJ; MICRON MT29F1G01AA, MT29F2G01AA,
  MT29F4G01AA, MT29F2G01ABB, MT29F4G01ABA, MT29F4G01ABB; HEYANG HYF1GQ4UTACAE,
  HYF2GQ4UTACAE; FM FM25S02A; XTX XT26G02C; FORESEE F35UQA512M, F35UQA001G,
  F35UQA002G, F35SQA512M, F35SQA001G, F35SQA002G, FS35ND01GS1Y2, FS35ND02G-S3Y2,
  FS35ND04G-S2Y2; DS DS35Q1GB, DS35M1GA, DS35M2GA, DS35Q2GB, DS35Q2GBS, DS35M2GB,
  DS35M2GBS; XINCUN XCSP1AAWH-NT.
- `tests/nandsim.c` checks that every SPI NAND chip of the table is detected by its own
  ID.
## 1.9.2 — 2026-11-03

- CH341A: a long SPI stream goes to the programmer in parts of at most 16 KB, and
  the USB timeout grows with the transfer size. A whole 64 KB NOR sector in one
  transfer needed more than the flat 1 s timeout, so reading chips with 64 KB
  sectors failed on the first sector. A failed NOR read prints where it stopped
  instead of a wrong byte count.
- SPI NAND: a page whose data is all `0xFF` is not programmed: it would change
  nothing on the chip, and an erased page stays erased (its ECC bytes too).
  Writing images with empty areas is faster. With `-k` such a page is still read
  first, so a BAD page under it is skipped as on a read.
- SPI NAND: waiting for the chip to finish a page read, program or block erase
  stops after 3 s with an error; a chip that stays busy (or is not connected) hung
  the program before. A write that stops reports the bytes actually written (the
  count was always the full length), and a stopped erase does not print 100%.
- Tests: `tests/ch341sim.c` runs `ch341a_spi.c` against a fake libusb that plays a
  CH341A at its real stream speed; nandsim checks the `0xFF` pages and a chip that
  stays busy.

## 1.9.1 — 2026-11-03

- The banner shows the program name and version only.

## 1.9.0 — 2026-11-03

From PR #1 by @atom-bomb, ported from upstream SNANDer (#5):

- SPI NAND chips are matched by a 3-byte ID when the table gives one. New chips:
  Winbond W25N02KV, Macronix MX35LF2GE4AD and XTX XT26G01C; Winbond W25N01G and
  W25M02G are now told apart from W25N02KV by the third ID byte.
- `-k` skips BAD SPI NAND pages: a page that fails ECC on read or fails to program
  is passed over and the data goes on in the next page, so the data after it shifts
  by a page. Not together with `-I`. A page that failed to program is remembered for
  the `-v` of the same run; a later `-k` read does not know it and may read it as
  data, so its dump is shifted from that page on.

Fixed in the port (the same code in upstream SNANDer):

- `-k` never goes past the chip end: a skipped page near the end made the write wrap
  to page 0 and overwrite the start of the chip; now such a write or read fails. Each
  skipped page is printed.
- A `-k` write stays inside `-a`/`-l` (without `-l`, up to the chip end): the shifted
  data went on into the next partition, which was not erased. Give `-l` the partition
  size; a write that needs more room fails.
- Without `-k`, an ECC error in the read that a page write starts with does not fail
  the write, as before.
- After a skipped page the rest of the data starts at the next page boundary: a last
  chunk shorter than a page was written into the same failed page again.
- The fallback READ ID without the dummy byte (Toshiba/Kioxia) checks the third ID
  byte too: an unknown `EF AA xx` chip was detected as W25N01G.
- A page that failed ECC is not kept in the driver page cache, so reading it again
  fails again instead of returning the cached data.
- `tests/nandsim.c`: an SPI NAND chip simulated at the SPI command level runs
  `spi_nand_flash.c` in `tests/run.sh` (detection, write and read, `-k`).

## 1.8.2 — 2026-11-02

- `EEPROM_SUPPORT=y` build: the Microwire EEPROM info line printed a pointer to an
  array of a function that had already returned (`-Wdangling-pointer`); the number is
  formatted in `mw_init()` itself now. CI fails on warnings in this build too (#10).

## 1.8.1 — 2026-11-02

- Verify after write (`-v`) compares the data read back with the file byte by byte
  (the file in 64 KiB chunks, so the memory use stays one image) and prints the address
  of the first difference; before, a mismatch could be reported as `OK` (#2). A read
  shorter than requested fails, in `-r` too.
- `-u` on a chip without unprotect support (SPI NAND, EEPROM) prints a message and
  fails instead of crashing; `-u` with another operation is a conflicting-options
  error; `-u` is available in the `EEPROM_SUPPORT=y` build too (#3).
- The exit code is 0 only on success and 1 on any failure: chip not found, operation
  error, verify mismatch, file or memory error, unknown option, no operation (#4).
- SPI NAND write: the driver counted the written bytes into a pointer instead of the
  counter, so every write ended with `Status: BAD(0)` and `-v` never ran; it also went
  on after a failed page. Now the count is right and a failed page stops the write. A
  write is `OK` only when all the bytes were written (a partial NOR write was `OK`).
- `-w` writes only the bytes of the file: with `-l` longer than the file the rest of
  the buffer was written too; an empty file is an error.
- The banner names the program MicroSNANDer, based on SNANDer by McMCC.
- `tests/run.sh`: tests of `main.c` against a test double of the programmer, run in CI.

## 1.8.0 — 2026-11-02

- Static release binaries for Linux, linked against musl with libusb 1.0.30 built in
  (no udev), so they run whatever the libc of the system: `microsnander-linux-x86_64`
  and `microsnander-linux-arm` (32-bit ARM, ARMv5TE and later, soft-float) for cameras
  and boards (#6).
- `src/Makefile` takes `CC`, `CFLAGS`, `LDFLAGS`, `LIBUSB_CFLAGS` and `LIBUSB_LIBS`
  from the command line, for cross and static builds (#6).
- CI builds every push and pull request; the one release `latest` replaces the 2022
  development build (#6).

## 1.7.4

- Based on SNANDer 1.7.4 by McMCC: SPI NOR/NAND programmer for CH341A, stripped down.
- `-u`: remove the write protection of SPI NOR chips.
- New SPI NOR chips: FM25Q16/32/64/128, GM25Q64A, GM25Q128A, XM25QH64C, XM25QH128C.
