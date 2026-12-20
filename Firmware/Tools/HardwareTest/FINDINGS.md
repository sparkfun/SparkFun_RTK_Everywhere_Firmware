# Findings

These are bugs found by the hardware tests or while writing them. IDs match `KNOWN_ISSUES` in `testlib.py`. Remove an entry from `KNOWN_ISSUES` once it is fixed and verified with `--probe-known`.

Open findings come first: their table, then their details. Findings set aside for now are under Watching. When a finding is fixed, its row moves to the Fixed table and its details move below that table.

The firmware is very short of RAM: proposed fixes must use PSRAM (`rtkMalloc()`). A fix that needs internal RAM (stack, globals or internal heap) needs approval first.

## Open

| ID | Status | Found | Unit | Summary |
|---|---|---|---|---|
| F-073 | Fix committed (2b2ca3c3), PR not merged | 2026-12-18 RC gate | TX2, FPL, FPX-T (CI builds) | `CORRUPT HEAP: Bad tail` (heap report on) right after `Rover configured`: the Apple Accessory NMEA edits write 3 bytes past a 100-byte PSRAM buffer when a sentence has no fix |
| F-048 | Fix committed (027d0e05), verify on HEAD | 2026-12-02 R-LORA-11 | FPL + FPM/FPX-T | Facet FP LoRa base transmits nothing while reporting LORA_TX: radio 3.0.1 stops its data port after a UART error, and the ESP32 configured the radio before the LG290P reset. Radio 3.0.3 published as the OTA update |
| F-075 | Open (pre-existing), fix in progress | 2026-12-18 RC gate R-ESPNOW-01 | Torch | Every WiFi station start (scan, connect, IP) runs in the main loop: menus, CLI and buttons freeze for about 11 s. Turning ESP-NOW on or off also restarts a station that never connected, skipping its retry delay |
| F-076 | Open (pre-existing?), not reproduced | 2026-12-19 base/rover soak | TX2 | `CORRUPT HEAP: Bad head` (head canary overwritten with `54 45 00 ff`, text) 100 ms into STATE_BASE_CONFIG_WAIT, once in about 1,700 cycles |
| F-077 | Open (pre-existing) | 2026-12-19 RC gate Q-TCP-03 | FPX-T, Postcard | LoadProhibited in `bluetoothFlush()` on a menu exit: the BLE serial object's vtable word reads `00 78 56 AD`, a NUL then a heap tail canary, so its internal RAM block was freed and handed out again while still in use |
| F-078 | Documented, not fixed | 2026-12-19 R-LORA-02 | Torch | USB serial input is lost or garbled while the Torch is a LoRa base: the USB port and the LoRa radio share UART0, switched per RTCM message. Commands go over Bluetooth in this mode |
| F-079 | Open, unexplained | 2026-12-19 RC gate R-LORA-02 | FPX-T | After `setState,0` from a LoRa fixed base the unit went silent and its CH342 USB channel then wouldn't open (`Incorrect function`) until a replug |

### NTP suite results (EVK, 2026-12-04, d99.99-Dec 4 2026)

- **Works:** setState 2 and the System menu `N` enter NTP mode, the mode survives a reset, setState 0 returns to rover and the port goes quiet. Unsynchronized, requests are dropped (89 `NTP request ignored` without sky). Synchronized replies: LI 0, version 4, mode 4, stratum 1, poll/precision/root delay/root dispersion/reference ID from the settings, originate echoes the client exactly, receive before transmit, reference timestamp on the time pulse second. Debug NTP prints values matching the packet. A -07:30 time zone doesn't change the time served (+0.17 ms). Each setting changes the reply.
- **Accuracy (N-NTP-04, 100 queries in 3.5 minutes, no lost replies):** -0.16 ms from time.cloudflare.com (this computer +51.8 ms from it, spread 0.22 ms); jitter 0.17 ms SD over the lower-delay half (3.9 ms SD over all, from replies that waited in the main loop, delay up to 77 ms); median round trip 2.9 ms; server processing 0.55 ms median, 1.3 ms max. The ESP32 clock gains about 7.3 ppm and is reset every 59 s: up to about 0.45 ms of error just before each resync. So roughly half a millisecond, not sub-100 us; the TP sync itself is sharp (reference timestamps fall on .000000). A 5-minute log (2 queries a second) showed the same sawtooth every minute: the clock loses 0.46-0.59 ms per 59 s and each resync steps it +0.39 to +0.54 ms. One resync in a second N-NTP-04 run stepped +5.6 ms (the other three +0.4 to +0.56 ms); not explained, and N-NTP-04's 1 ms check reports it if it comes back.
- **Load:** see F-072.
- **After the fixes (2026-12-04, bfc8a948):** 8 of 9 pass, N-NTP-10 skipped (needs the ZED's USB port). N-NTP-04 failed once on one resync step of -7062 us (others +278, +389); run again it passed: 100 of 100 answered, -0.28 ms from time.cloudflare.com, jitter 0.14 ms SD over the lower-delay half, resync steps +264 to +352 us. On 1f61e4e0 (before bfc8a948) all 9 passed. Boot to SYNC is now about 21.5 s (was about 18 s): the first time pulse sync waits for a confirming pulse (F-069).
- **Resync steps of several ms (not fixed, seen before and after the F-069 changes):** a -7.06 ms step means the clock was set about 7 ms late, so `tpISR()` ran about 7 ms after the pulse edge; the earlier +5.6 ms step is the same in reverse. The clock is then off by that much until the next resync (59 s). Interrupt latency is the likely cause (flash writes or another interrupt holding the core). Not investigated further; N-NTP-04's 1 ms check catches it.

### F-073: Apple Accessory NMEA edits write past their buffer (fix in PR)

- **Seen (RC gate, d3.6-Dec 18 2026 CI build, heap report on):** `CORRUPT HEAP: Bad tail at 0x3f8099c0. Expected 0xbaad5678 got 0x00363878` and `HALTED: Corrupt heap!` on the FPL in Q-CLI-04, Q-SET-01, C-GEOID-01 and W-WEB-03; on the TX2 in Q-MODE-02 (0x3f8041f4) and once on the FPX-T. Always just after `Rover configured` (the LG290P rover configuration, also run after a CLI EXIT). Reproduced on the FPL on the first base to rover cycle.
- **The tail bytes:** the canary is stored 78 56 AD BA. Each bad tail keeps the 0x78 and has two hex digits and a null in the other three bytes ("x86", "x2A", "x9C"), so something wrote a two-digit checksum and its null at offsets 101-103 of a 100-byte block.
- **Cause (Tasks.ino, since v3.1):** in accessory builds (`COMPILE_AUTHENTICATION`) the latest GGA, RMC and GST are copied into 100-byte PSRAM buffers and edited for the iPhone. `utcAdjust()` (`accessoryTimeOffset_s` defaults to -1 s) read the time field as six digits without checking them. With no fix the field is empty, so it wrote a time over the next fields, and in a short sentence (`$GNGST,,,,,,,*57`, `$GNRMC,,V,,,,,,,,,,N,V*37`) its restored comma replaced the `*`. The checksum update then searched for the `*` up to `maxLen`, stepped one past it and wrote at `msg[101]`. Local builds without the private libraries leave the code out, so they don't show it.
- **Field impact:** the 3 bytes land in the heap's tail canary, which only the heap report checks (the buffers are never freed), so units in the field don't halt. They do send the iPhone garbled time fields before the first fix.
- **Also found:** `forceRmcCog()` dropped the comma before the RMC date when it inserted the missing COG (`0.0,0.00230394`), so every RMC with an empty COG had a broken date. `removeRmcNavStat()` recomputed `strlen` while shortening the string (runs off the end for a field longer than one character). The comma searches read past the null into older sentences.
- **Fix (2b2ca3c3, no RAM):** `nmeaUpdateChecksum()` replaces the five checksum updates and does nothing when there is no `*` or no room for the checksum and null. `utcAdjust()` only changes `hhmmss[.s]` times and `ddmmyy` dates. The searches stop at the null. `forceRmcCog()` keeps the comma and needs room for the null. `removeRmcNavStat()` uses one `memmove`.
- **Verified (host):** the helpers compiled with g++ on the no-fix and fixed sentences above (no write past 100, date rollover 010125 -> 311224), and 2,000,000 random, truncated and mutated sentences with stale data after the null: no write past the buffer.
- **Verified (FPL, no antenna, heap report on):** local builds with `COMPILE_AUTHENTICATION` and the current private libraries. Without the fix, the first base to rover cycle halted; a dump of the damaged block showed the RMC buffer holding `$GPRMC,235959.500,V,,,,,0.00060180,160618,D` with no `*` and a tail of "x42". With 2b2ca3c3: 15 base to rover cycles (16 rover configurations, `Authentication coprocessor online`), no heap error.
- **Not verified:** the sentences an iPhone receives (no iPhone on the bench). Worth an MFi check before the fix merges: Location Information before and after the first fix, and an RMC with an empty COG.

### F-048: FPL as LoRa base: USB drops and the FPM rover receives nothing (open)

- **Seen (FPL + FPM, R-LORA-11, three runs, two with LoRa antennas on both):** about 1 s after `LoRa radio configured for transmitting` on the FPL, its USB serial port goes away (writes fail with `Access is denied`; the port comes back later). The FPL keeps running as a base: its log shows `LoRa should have transmitted ~3000 RTCM bytes` every 3 s and the battery line changes from Charging to Discharging, so the USB link (and its power) dropped, not the ESP32. The FPM rover's mosaic-X5 COM2 byte count (93aec9b9 diagnostic) stayed at 314 the whole time: nothing arrived over LoRa.
- **The other direction works (R-LORA-10):** FPM base to FPL rover reaches RTK Float straight away and drops it when the base stops. The FPM's USB stays up while its radio transmits.
- **Candidates:** the FPL's 1 W LoRa transmit sagging the supply (USB and the radio), or RF from the FPL's antenna into its USB cable or the hub. On this bench the units sit close together.
- **USB drop explained (2026-12-02):** on a different USB port (with a power meter) the FPL's USB stayed up through the whole base run: the drops were that hub port, not the unit. The FPM still received 0 bytes on COM2 (~256 KB offered).
- **FPM receive side checked:** in rover with LoRa, the mosaic's COM2 is 115200, input RTCMv3, NMEA output to the radio off, and the radio is configured for receiving.
- **FPL GNSS side checked (temporary diagnostic build):** as a LoRa base, the LG290P's UART2 (to the radio) is 115200 with input protocols 4 (RTCM3) and output protocols 7 (includes RTCM). So RTCM reaches the FPL's radio UART; the remaining suspects are the FPL's radio transmitting, or the receiving radio.
- **Torch as LoRa base, FPX-T as rover (2026-12-02 22:01, R-LORA-11 PASS):** the FPX reached RTK Fix straight away (9121 bytes sent by the Torch over the test) and dropped RTK when the base stopped. The Facet FP receive path (radio straight into the GNSS) works on this bench, so the FPL's radio transmit is the remaining suspect.
- **Next:** the FPL as LoRa base with the FPX as rover (R-LORA-11 with `--port <FPX> --peer <FPL>`). If the FPX gets nothing, check the FPL's radio (firmware 3.0.1?, antenna, transmit gain) or swap radios.
- **FPL base / FPX-T rover and the reverse (2026-12-03, both radios 3.0.1, both units 30-37 SIV):** R-LORA-11 (FPL base) and R-LORA-10 (FPX-T base) both failed at 920 MHz and at 910 MHz; the rover stayed at 3D Fix (once DGPS Fix on the FPL). A new LoRa antenna on the FPL changed nothing (R-LORA-11 again, 318 KB sent). The bases hand the radio about 3200 bytes per 3 s (FPL, LG290P) and 2300 (FPX-T, ZED-X20P); the passing Torch base sent 9121 bytes over its whole test. The mosaic (FPM) and UM980 (Torch) bases worked; the LG290P and ZED bases don't. Leading suspect: the LG290P/ZED base RTCM volume exceeds what the radio carries at its default air rate (the firmware doesn't set it; the radio reports bps 38400, bw 250), so the rover gets partial epochs. Next: cut the FPL base's RTCM to a Torch-like set and rerun R-LORA-11.
- **Link vs data (2026-12-03):** the debug menu's dedicated LoRa TX/RX test (Debug Hardware 27 on the FPL, 26 on the FPX-T): 31 of 31 test sentences received intact, and about 42 more in a row afterwards. The radio link works.
- **Not RTCM volume (2026-12-03, corrected):** an earlier note here blamed RTCM volume. Steady-state rates measured with the FPL in base for 75 s each: full default set 958 B/s, without NavIC 958 B/s (no NavIC satellites here), GPS+Galileo+BeiDou only 822 B/s. After the link test, R-LORA-11 passed with every set tried: GPS+Galileo+BeiDou, +GLONASS, +QZSS, +GLONASS+QZSS, +NavIC, and the full default set. Before it, all six runs failed (four FPL base, two FPX-T base), including at 910 and 920 MHz and with a new LoRa antenna.
- **Best explanation:** a radio (most likely the FPL's) was in a bad state since at least 2026-12-02, and the reset the debug TX/RX test gives the STM32 (power on, exit bootloader) cleared it. An ESP32 reboot may not reset the radio. Not proven, as the state is gone.
- **Next if it comes back:** before resetting anything, read the radio's settings in command mode (AT queries) on both units, and check whether a radio-only reset alone fixes it. A lighter LoRa base message set and a byte-rate warning are parked in git stash (`LoRa base: GLONASS/QZSS/NavIC off...`) in case volume does turn out to matter at range.
- **Cause found (2026-12-03 overnight, temporary diagnostic build):** radio firmware 3.0.1 (`UART_ErrorCallback`, drv_uart.c) restarts reception only after a DMA or overrun error, and the STM32 HAL stops DMA reception on any UART error. So a framing or noise error on the data port fed by the GNSS UART2 ends RTCM forwarding until the radio is power cycled. The ESP32 configured the radio as soon as a fixed base started (`LoRa.ino`, LORA_IDLE), before the LG290P saved and reset in `configureBase()` and `fixedBaseStart()`, and that reset glitches UART2. The ESP32 can't see it: `loraState` stays LORA_TX and the RTCM byte count keeps rising. Every reconfigure power cycles the radio, which is why the debug-menu TX/RX test cleared it.
- **Reproduced:** LG290P reset or a 1 s burst at 9600 baud while transmitting: 0 bytes over the air until a radio reconfigure. Base Assist on the FPL, 0 of 5 transmitted. A 3 h fixed base without disturbance: 90 of 90 sniffs received.
- **Fix (027d0e05, no RAM):** on Facet FP the radio is configured only once the GNSS has finished changing mode, the radio baud is set before the radio is configured, and the ZED skips the UART2 baud rewrite when unchanged. Base Assist 8 of 8 with the fix.
- **Radio firmware:** 3.0.3 restarts reception on a framing error. Base Assist 6 of 6 and LG290P reset 2 of 2 with the old ESP32 logic, but a wrong-baud burst still stalls it (0 of 2), so the radio fix is partial: it should restart on any UART error. 3.0.3 is published in the binaries repo (b173579, 91580 bytes, CRC 0xdc421866) as the OTA LoRa update.
- **Mixed versions:** 0.0.5 and 1.0.2 rovers do not receive from a 3.0.1 base (R-LORA-11 fail); 3.0.1 on both passes.
- **Harness:** a Torch can't be the LoRa rover in these tests. Its radio shares the USB serial port: 30 s after the last USB input the rover hands the port to the radio and ignores USB until the cable is unplugged. R-LORA-10/11 skip a Torch rover, and turn LoRa off on a Torch base before it goes back to rover.

### F-018: HTTPS fails with WiFi and BT on

- **Seen:** `$SPEXE,CHECKFIRMWARE` connected WiFi, then `Web server response -1: connection refused` and `$SPGET,newSubsystemFirmware,ERROR,No Server`. The laptop fetched the same csvUrl over the same WiFi without trouble.
- **Heap:** about 62 KB of internal heap free in rover with BT, and about 25 KB once WiFi is up. The low point was 17 KB during the HTTPS attempt. A TLS handshake needs more internal RAM than that, so -1 is most likely a TLS allocation failure.
- The build's core libraries match the repo's patched mbedtls and libbt (checked by hash), so this is not an unpatched core.
- **TX2 (2026-11-30, office WiFi):** the same check succeeded twice with WiFi and BT on (Q-FW-01 pass). The heap low point during the TCP/UDP and NTRIP server tests reached 11 KB (FreeHeap 19 KB), so the margin is very thin on the TX2 too.
- **TX2 (2026-12-01, Q-TCP-01 five times):** four runs passed at about 51 NMEA sentences/s over TCP and UDP. In one run the TCP connect from the PC timed out although the server reported online. In that run FreeHeap fell to 8.6 KB and the low point to 5.9 KB, the lowest of the five runs (the others had 11.5-17.5 KB free at their lowest). Likely the same internal RAM shortage, here hitting a new TCP connection.
- **Where the internal RAM goes (TX2, 2026-12-01, temporary diagnostic build that printed internal heap and every task's stack headroom):**
  - Rover with BT (SPP+BLE): 79 KB internal free. WiFi station with the TCP server streaming: 15-19 KB free, low point 10 KB, largest free block 14 KB. After WiFi stops: 47 KB free (largest block 18 KB), so WiFi keeps about 32 KB once started.
  - TLS is not the consumer: the patched mbedtls already allocates from PSRAM (`RTK_CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC`), and `psramMallocLevel` (40) sends other mallocs to PSRAM. What remains internal is the WiFi driver and lwIP buffers, the Bluetooth stack, and task stacks.
  - Task stacks are all internal. This core build can't put them in PSRAM: `CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY` is off, and `xPortcheckValidStackMem` accepts internal memory only.
  - Unused stack (bytes free of size): BTC_TASK 6820/8192, BTU_TASK 6492/8192, gnssRead 6292/8000, loopTask 3412/8192, spp_tx 3504/4096, handleGNSSData 2512/4000, btRead 2348/3000, BluetoothCommandTask 3080/4000, mdns 2316/4096. Measured without BLE traffic since boot, so the BTC_TASK and BluetoothCommandTask figures need a BLE run too.
- **Fix, in progress (2026-12-01):**
  1. Firmware task stacks: gnssRead 8000 to 5120 (lowest unused 3328 bytes over a quick suite with task reports printing) and spp_tx 4096 to 3072. btRead stays at 3000: at 2048 only 344 bytes were left while it prints a task report.
  2. libbt rebuilt (SparkFun_RTK_Arduino_Lib_Builder, `CONFIG_BT_BTC_TASK_STACK_SIZE=4096`, `CONFIG_BT_BTU_TASK_STACK_SIZE=4096`, from 8192). The rebuild reproduces the shipped libraries: the four mbedtls libraries come out byte-identical and libbt has the same symbols. Lowest unused after the BLE CLI and stream tests: BTC 1856, BTU 1500 bytes. Both stay above the IDF defaults (3072, 4096).
  3. Not done, as it would gain nothing: without `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` the WiFi adapter's `wifi_malloc()` and lwIP's `mem_clib_malloc` call `malloc()`, which `psramMallocLevel` (40) already sends to PSRAM. The WiFi DMA buffers use `*_internal` allocators either way. `CONFIG_BT_ALLOCATION_FROM_SPIRAM_FIRST` is the same: `osi_malloc()` calls `malloc()` without it.
- **Result (TX2, steps 1 and 2):** rover with BT 75 KB internal free (was 63 KB). Quick suite with WiFi and RTCM: 19 of 19 pass, including Q-HEAP-01; internal free during WiFi streaming 30.7 KB at its lowest, and 22.4 KB lowest ever (was 15-19 KB and 10 KB). Postcard quick suite 13 of 13. SPP with RTCM 3 of 3 (RTK fixed each time); lowest unused BTC 2492, BTU 2388, spp_tx 2152 bytes.
- **Committed:** f8ab8de2 (stacks), 6d8bf1bc (libbt.a). The lib builder repo needs the same two `defconfig.esp32` lines, or its next build restores the 8 KB stacks.
- **FPM (mosaic-X5, 2026-12-01):** gnssRead lowest unused 3232 of 5120 bytes over the quick and modes suites, so 5120 holds on the mosaic too. `sys_evt` (the IDF system event task, 2048 bytes) got down to 612 bytes unused. With ESP-NOW on (one peer) the WiFi driver is always running: rover 35 KB internal free, and the low point reached 10 KB with an SPP client connected and WiFi tests running.
- **gnssRead checked (2026-12-03, quick suite with a task watermark build):** lowest unused of 5120 bytes: FPX-T (ZED-X20P, tilt on) 3332, Torch (UM980, tilt on) 2944. With the LG290P (3328) and mosaic-X5 (3232) results, 5120 holds on every GNSS. Internal heap low point: FPX-T 16.8 KB, Torch 21.6 KB.
- **Released firmware vs RC (FPL, 2026-12-03, Bluetooth dual mode, WiFi station, each check from a fresh boot):** v3.4 release 5 of 5 checks succeeded (15-20 s); RC at HEAD 5 of 5 (Q-FW-01, about 19 s). The Nov 28 failure on this FPL came before the stack and libbt changes, so those are taken as the fix. Watch Q-FW-01 and Q-HEAP-01 on later runs.

### F-075: ESP-NOW on or off freezes the CLI for a WiFi scan (open)

- **Seen (Torch, RC gate radio suite):** R-ESPNOW-01 to 04 errored with `No response to SPEXE,SAVE`. The Torch's only saved network was out of range. With sparkfun-iot saved as well, the same four tests passed; on the FPX-T they passed in the gate.
- **Cause:** enabling or disabling ESP-NOW restarts WiFi, and the station start runs `wifi.stationScanForAPs` (WiFi.ino, "Scanning for WiFi") in the main loop. With a saved network that isn't there, the scan takes about 11 s, and the CLI, menus and buttons wait for it. It happens on the way on and again on the way off. The harness waits 10 s for a reply.
- **Field impact:** a user with a home network saved who turns ESP-NOW on or off away from home sees the unit freeze for about 11 s each time.
- **Fix (not done):** an asynchronous scan, or skipping the scan when the station isn't needed for ESP-NOW. Larger than a release-candidate change.

### F-076: TX2 bad heap head during a base/rover soak (not reproduced)

- **Seen (TX2, CI RC 5ed34b2a, cycle 19 of a base/rover soak):** `CORRUPT HEAP: Bad head at 0x3f823898. Expected 0xabba1234 got 0xff004554`, then an assert in `multi_heap_free`. The bytes `54 45 00 ff` are text (`TE`, a NUL): a string written past the end of the block before it. The unit stayed silent until reset.
- **Not reproduced:** about 1,700 more cycles on the TX2 (local build and two CI images) and 860 on other units. Different from F-073, which only reaches tail canaries.

### F-077: BLE serial object freed while in use (open)

- **Seen:** FPX-T, RC gate Q-TCP-03 (CI c005378c), 0.36 s after `SPSET,enableTcpClient,0` and EXIT: `LoadProhibited`, EXCVADDR 0xad56782c, A8 0xad567800. The Postcard showed the same panic once on d99.99-Dec 7 (about 2 of 47 Q-TCP-03 runs over both units).
- **Decoded** (CI image byte-matched to a local build's ELF): PC in `bluetoothFlush()`, the virtual `bluetoothSerialBle->flush()`, from `menuMain()` `clearBuffer()` -> `systemFlush()` on the menu exit. A8 is the object's vtable word, EXCVADDR the flush slot.
- **What the vtable word says:** `0xad567800` is the bytes `00 78 56 ad`: a NUL, then the start of the heap tail canary (0xBAAD5678 is stored `78 56 ad ba`). The heap writes that canary right after a block it hands out, so the object's memory (internal RAM, A2 0x3ffc9298) was freed and reallocated, probably to a string, while `bluetoothSerialBle` still pointed at it. Bluetooth isn't stopped in Q-TCP-03, so the object was never deleted on purpose: something freed it through a stale pointer.
- **Not F-073:** that overflow is in PSRAM; this block is internal RAM.
- **Hunt:** a debug build wraps `free`/`realloc` and prints a backtrace for any free inside the Bluetooth serial objects, and checks their vtable words every loop.

### F-078: Torch USB serial input lost while a LoRa base (documented)

- **Seen:** R-LORA-02 on the Torch failed 4 of 20 runs: after `setState,0` from a transmitting LoRa base, USB commands went unanswered for 20-46 s, then arrived garbled (`$SP,,,ERROR,Bad command structure`). A build timing each loop step showed no step over 1 s: the loop ran, the input didn't arrive.
- **Cause:** the Torch's USB (CH340) and LoRa STM32 share UART0 through a switch. In LoRa base, `loraProcessRTCM()` switches the UART to the radio for every RTCM message, so bytes from USB are dropped while it is switched.
- **Handling:** documented: send commands over Bluetooth while the Torch is a LoRa base. R-LORA-02 on the Torch resends the change back to rover until it is taken.

### F-079: FPX-T silent after leaving a LoRa base (open)

- **Seen:** RC gate radio suite on the FPX-T (CI c005378c): R-ESPNOW-01 to 04 and R-LORA-01 passed, then after `setState,0` + EXIT in R-LORA-02 the serial output stopped and the harness waited 5.5 hours (no limit on the USB write; fixed in the harness). The CH342 channel then failed to open with `Incorrect function` until a replug. Unknown whether the unit hung or only its USB link. The Facet FP has its own LoRa UART, so F-078 doesn't apply.

## Watching

Set aside for now. Not being fixed, but the harness reports it if it happens again: after any panic, `recover()` in testlib.py notes `possible F-003` when the unit doesn't answer within a few seconds.

| ID | Found | Unit | Summary |
|---|---|---|---|
| F-070 | 2026-12-04 | EVK | After a reset in NTP mode, `GNSS ZED failed to begin. Trying again.` in 2 of 10 boots, and once the retry failed too (`GNSS ZED offline`): NTP mode then sits in NTPSERVER_NOT_STARTED with no message |
| F-064 | 2026-12-03 | EVK | Internal heap with Ethernet, Bluetooth and ESP-NOW (broadcast, no peers): 23 KB free in rover, low point 13 KB during the deep suite. No failure seen |
| F-003 | 2026-11-25 | EVK | After a panic the unit hangs instead of rebooting. The TX2 rebooted cleanly after the F-020 panic (2026-11-30); the EVK rebooted in 0.6 s on D-PANIC-01 (2026-12-03) |
| F-047 | 2026-12-02 | FPM | The display and CLI show No Fix (and sometimes SIV 0) while the mosaic-X5's own NMEA has a position. Diagnostic 93aec9b9 and `mosaic_watch.py` capture both sides next time |
| F-027 | 2026-12-01 | TX2 | Straight after a BLE session from the same PC, the SPP port can't connect (`The network location cannot be reached`) for up to 30 s. Same on firmware before the F-018 changes. Likely Windows keeping the BLE link open while the unit takes one client at a time |

### F-070: ZED fails to begin after a reset (watching)

- **Seen (EVK, 2026-12-04, ntp suite):** after an RTS reset (logged as POWERON_RESET) at 16:34:21 the I2C scan found the ZED at 0x42, then `GNSS ZED failed to begin. Trying again.` and `GNSS ZED offline`. The unit stayed in STATE_NTPSERVER_NOT_STARTED (`online.gnss` false: the state returns at once), so NTP never started, with no message on the console. `gnssModuleInfo` read `ZED-F9P Firmware:  ID: `. A `$SPEXE,REBOOT` brought it back (first attempt failed again, the retry worked).
- **Not every boot:** 8 other resets the same afternoon began first time. The ZED isn't reset with the ESP32, so it may be mid-transmission on I2C or busy when `begin()` polls it.
- **Next if it comes back:** log why `begin()` fails (the library's debug output), and try a third attempt or an I2C bus recovery (clock out 9 pulses) before giving up. NTP mode could also say `GNSS offline` instead of waiting silently.

### F-064: EVK internal heap with ESP-NOW on (watching)

- **Seen (EVK d99.99-Dec 3 2026, Ethernet, Bluetooth, `enableEspNow` 1 with 0 peers):** rover 22.9-23.0 KB internal free (low point 21.8 KB); with `enableEspNow` 0, 46.0 KB (low point 45.1 KB). So ESP-NOW costs about 23 KB, the WiFi driver it keeps running. Low points over the suites: quick 21.5 KB (Q-HEAP-01 passes, limit 20 KB), modes 15.4 KB, deep 13.2 KB. D-SOAK-01: rover free heap flat over 9 cycles (no leak).
- **Not a bug:** with no peers ESP-NOW runs in broadcast mode on purpose (ESPNOW.ino), so a base can feed any rover. No failure seen in any suite. Watch it with F-018: if a TLS or TCP failure shows up on an EVK, check this first.

### F-047: mosaic-X5 fix or satellite count not updating (watching)

- **Seen (field, FPM):** the display showed SIV 0 and the blinking no-fix crosshair while NMEA over Bluetooth had a 3D fix and full satellite data.
- **Seen (bench, FPM, radio suite):** after a fixed base run and reboots, `Rover Accuracy` showed SIV 53-55 and No Fix for about 8 minutes, across two ESP32 reboots, then fixed 30 s after another reboot. Two later base, rover and reboot cycles did not repeat it.
- **How the values arrive:** SIV is counted from SBF ChannelStatus (COM1, every 2 s), the fix from SBF PVTGeodetic (every 500 ms), the accuracy from NMEA GST (empty fields read as 0.000). On COM1 the NMEA is itself inside SBF EncapsulatedOutput blocks, so NMEA reaching Bluetooth means the SBF parser was working. COM1 runs at 460800 baud with plenty of margin.
- **Candidates:** the receiver lost its SBF output streams (it is soft reset on microSD insert or remove, and when the ESP32 can't reach it at the expected baud), or the ESP32 rejected the blocks (the ID and length checks in Tasks.ino), or the receiver itself had no PVT.
- **Diagnostic (93aec9b9, 16 bytes of heap in the mosaic object):** warns when PVTGeodetic is over 5 s old or ChannelStatus over 10 s old; with Print GNSS Debugging (System > Debug Hardware, 9) prints every 10 s the PVT mode and error, the block ages, the COM2 byte count and the SBF blocks rejected.
- **Capture:** `python mosaic_watch.py --port COM48 --mosaic-usb COM54` reads the ESP32 port only. After 30 s of No Fix or SIV 0 it reads the receiver's SBF and NMEA streams, COM1 setup, PVT mode and its own GGA over USB, and says which side has the position.

### F-003: a panic leaves the unit hung (watching)

- **Reproduce:** trigger F-001 on the old firmware. Fixed firmware has no known crash to trigger, so a test needs a deliberate panic.
- **Seen:** the backtrace and `ELF file SHA256` print, and then nothing for over 10 minutes. The unit needs a reset or power cycle.
- **Expected:** the ESP32 reboots, and the next boot reports `ESP_RST_PANIC` (Begin.ino handles this, and `haltOnPanic` exists for when halting is wanted).
- **Build settings** (esp32 core 3.0.7 sdkconfig): `CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT=y` with no delay, so the panic handler should reboot. But `CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH=y` (ELF format) runs a core dump to flash first, right after the `ELF file SHA256` line where the unit stops. The FPL's partition table has no coredump partition (every boot logs `No core dump partition found!`), although RTKEverywhere.csv now has one at 0xF80000. Units updated in the field keep their old partition table.
- **Likely cause (to be confirmed):** the core dump step hangs when it has no partition (or with PSRAM task stacks), so the reboot never happens.
- **Tested (2026-12-03, `$SPEXE,PANIC`, 6fba3b9d, D-PANIC-01):** all three units rebooted on their own and the next boot reported `ESP_RST_PANIC`. The FPX-T and Torch have the old partition table (app 0x640000, no coredump partition): the core dump failed straight away (`Core dump flash config is corrupted`, `Core dump write failed`), then `Rebooting...`. The Postcard has the coredump partition and rebooted too. So the core dump step is not the cause, and the RTC watchdog backstop was not added. The EVK hang (old firmware, F-001 crash) stays unexplained; D-PANIC-01 in the deep suite will catch it if a hang comes back.
- **EVK (2026-12-03, d99.99-Dec 3 2026, a different EVK from the 2026-11-25 one):** D-PANIC-01 passed: rebooted on its own 0.6 s after the panic, next boot `ESP_RST_PANIC`. The five F-060 mDNS panics on the same unit also rebooted on their own (after `Re-entered core dump!`). No hang on any of them.
- **Proposed fix (no RAM):**
  1. Add a deliberate crash for testing, `$SPEXE,PANIC`, built only with `ENABLE_DEVELOPER`. Code only, no RAM.
  2. Confirm the hang on the FPL (no coredump partition), and compare with a unit flashed with the current partition table.
  3. If the core dump is the cause, add a hardware backstop: arm the RTC watchdog at boot (about 10 s) and feed it from `loop()`. It is a peripheral register, so it uses no RAM, and it resets the chip even when the panic handler hangs. The other fix, disabling the core dump, needs a custom sdkconfig, which the Arduino core build doesn't offer.
  4. Add a deep test: trigger the panic and check for a reboot with `ESP_RST_PANIC` within 30 s.

## Fixed

| ID | Fix | Verified | Summary |
|---|---|---|---|
| F-074 | f200b437 | Postcard on the RC build with the fix (d3.6-Dec 19 2026): Q-TCP-01, Q-TCP-02, Q-TCP-03 pass; 30 stall and drop cycles with no panic (the race itself could not be forced on demand) | TCP server client deleted while the GNSS data task was still writing to it |
| F-069 | fc75035f, 9cb4398f, bfc8a948 | EVK: N-NTP-02 10 of 10 reboots agree with the next resync (-0.342 to +0.053 ms); before, 5 of 8 boots were 1 s or 8 s off, and 2 of 9 with fc75035f alone | NTP time a whole second (once 8 s) behind for up to a minute after a time pulse sync: the sync used a TIM-TP that reached the main loop after its pulse |
| F-065 | 2d2ca953, bfc8a948 | EVK: the main menu held open for 200 s (no time pulse syncs while it is open): on leaving it the server went to NO_SYNC, answered nothing for 2.5 s, then went back to SYNC with a confirmed sync at the same offset (46.05 ms against 45.97 ms before). GNSS loss itself (N-NTP-10) not run: needs the ZED's USB port | NTP kept answering stratum 1 forever after GNSS time was lost |
| F-071 | ef985338 | EVK ntp suite: no rate change in NTP mode (every `setting 250 ms` line is in rover); measurementRateMs stays 250 | NTP mode forced 1Hz, then the full reconfiguration set the user's rate again |
| F-072 | fe5f9d3d | EVK N-NTP-05: 1 ms spacing 35 of 50 answered (was 28), 8 clients p95 round trip 13 ms (was 26 ms); back-to-back bursts still 6-7 of 50 (lwIP UDP receive queue) | The NTP server handled one request per main loop pass |
| F-067 | 2fa7790c | EVK N-NTP-07: only client requests answered | NTP answered packets of every mode as client requests |
| F-066 | 4e1cf5e3 | EVK N-NTP-06 | SPSET accepted NTP values the NTP menu refuses, and port 0 |
| F-068 | 95a30a5b | EVK N-NTP-03: a version 3 request gets a version 3 reply | NTP replies were always version 4 |
| F-060 | 5fb110b4 | EVK: W-WEB-02/03 10 of 10 sessions (3 of 6 panicked before); mDNS answers in rover, Web Config and after | EVK with ESP-NOW on: entering Web Config panicked in mDNS (LoadProhibited) on the next mDNS packet over Ethernet |
| F-061 | harness bee5551e | EVK: Q-NTRIPS-01, Q-TCP-01/02/03, Q-WEB-01 pass over Ethernet | The network tests waited 90 s for a WiFi station that a unit on Ethernet never starts |
| F-062 | bd42fab0 | not yet on hardware | GSV was rescaled to 1 Hz whenever the ZED measurement rate was written, overwriting the user's GSV rate. Now the user's setting is kept and GSV is limited to 1 Hz when sent (ZED, LG290P, UM980) |
| F-063 | harness 56f4cd1b | EVK: webconfig suite, no settings changed | W-WEB-05 left coordinateInputType at 7 (DD MM SS) |
| F-049 | none: expected | FPX-T: converged HAS shows RTK Float | ZED-X20P HAS PPP reported as RTK Float with no RTK corrections. By design |
| F-018 | f8ab8de2, 6d8bf1bc | FPL, WiFi + BT dual: RC 5 of 5 firmware checks (Q-FW-01, about 19 s each); v3.4 release 5 of 5 | The firmware check's HTTPS fetch failed (`connection refused`) with WiFi and BT on, from low internal heap |
| F-059 | 5b462029 | Postcard: DATA port 115200 read back 460800 after a reboot before, 115200 after | A DATA port baud rate set by the user (Postcard, Torch X2) was reset to 460800 at every boot |
| F-058 | Unicore library f8e648e (library PR #34, not yet released) | Torch: 3 of 5 boots failed before; 10 of 10 read the identity first try (0.06-0.14 s) after | At many boots the Torch read `Unicore Model Unknown 0` or `firmware: Error` |
| F-057 | 74e614e9 | FPX-T: U-FW-03 0 NMEA over TCP before, 602 in 8 s after | After a firmware update that failed or installed nothing (no reboot), the GNSS tasks stayed stopped: no NMEA or RTCM anywhere until a mode change or reboot |
| F-056 | 7bf1e041 | Torch: LoRa 2.0.1, 2.0.2 installed and passed, 3.0.1 restored | Updating the Torch's LoRa radio over WiFi crashed the unit (null UART) |
| F-055 | ff6c3c24 | FPX-T: LoRa 0.0.5 and 1.0.2 installed and passed, 3.0.1 restored | LoRa radio update over WiFi failed partway on a Facet FP with tilt, leaving the radio without firmware |
| F-054 | 79ecb4ad | Torch (UM980 17548): profile change, then fixed base and rover config complete in 7-18 s | After a profile change the Torch hung in ROVER/BASE_CONFIG_WAIT forever: the RTCM 1033 request never cleared |
| F-053 | f1fd4a79 | FPX-T d99.99-Dec 2 2026: pppMode 0 -> 3D Fix within 60 s, 2 -> PPP Converging | `SPSET pppMode` (and the other ppp* settings) never reached the receiver: HAS stayed on with pppMode 0 |
| F-050 | cd1c980a | FPX-T d99.99-Dec 2 2026: Q-TCP-01/02 eight runs | A TCP server client disconnecting crashed the unit: the client was freed from two tasks |
| F-051 | 0a474198 | Torch d99.99-Dec 2 2026: M-SURV-02 | UM980: `setState 1` during a survey-in hung in STATE_BASE_TEMP_SETTLE (BASE TIME mode, 0.00 m accuracy) |
| F-052 | 34573e34, 67dc122f | Postcard Q-PWR-01, Torch Q-BOOT-01 | MAX17048 battery level over 100%; blank line in the boot banner without an ADC ID |
| F-001 | 81d55a3a, 695f6535 | FPL d99.99-Nov 28 2026: Q-CLI-03 with `--probe-known`, BLE | `$SPGET,csvUrl` crashed (stack smashing) |
| F-002 | e2ad99a2 | FPL: Q-CLI-01, BLE | Unknown `$SPEXE` got no reply over USB |
| F-004 | 27e079f9 | FPL: BLE | LIST did not escape quotes in string values |
| F-005 | 5a75fa78 | FPL: BLE (a value too long is refused) | A char setting set to its full length was not null terminated |
| F-006 | f0080f15 | FPL: CHECKFIRMWARE answers OK, leaves command mode and reports the result (the check itself failed on F-018) | `$SPGET,espNewFirmwareVersion` had a side effect. The GET is kept as deprecated |
| F-007 | 59b4a173 | FPL: BLE | `$SPGET,profileNumber` said Unknown setting |
| F-008 | 3963285d, 695f6535 | FPL: BLE (117 character csvUrl) | A string reply over 99 characters overflowed `escapedValueBuffer[100]` |
| F-009 | 988ed648 | FPL: D-CLI-01 | A command line of 199 characters or more got no reply |
| F-010 | d646ced0 | FPL: Q-SET-02, BLE | SPSET didn't validate numbers or bools |
| F-011 | d646ced0 (CLI only) | FPL: D-SET-01 | Fixed base coordinates and accuracy settings accepted `nan` |
| F-012 | 7f745d3e | FPL: BLE | An escaped backslash before the closing quote was parsed as an escaped quote. Send `\\` for a backslash |
| F-013 | 430f67bd, 54c91175 | FPL: D-SET-02 | Suffixed settings indexed their arrays with an unchecked number from the name (`wifiNetwork_99SSID`) |
| F-014 | LoRa firmware update to 3.0.1 (no code change) | FPL: `LoRa firmware: 3.0.1` at every boot | `LoRa Error: Unable to enter command mode` on every boot |
| F-015 | Closed: recovered by reprogramming the STM32 | FPL: the second update attempt succeeded | The STM32 (LoRa) update failed once at 73% on a flash write |
| F-016 | 695f6535 | FPL: ble_test.py, 1104 bytes free | A LIST over BLE left only 420 of the Bluetooth command task's 4000 byte stack |
| F-019 | 474db36f | TX2 d99.99-Nov 30 2026: Q-CLI-02 (0 of 3 lost) and 0 resends in a full quick run | The CLI threw away a command that arrived just after a long reply (LIST), so the client got no answer |
| F-020 | 7f745d3e | FPL: ble_test.py "too many arguments refused" | A command with more than 10 fields overflowed `tokens[10]` in `processCommand()` and panicked |
| F-017 | 28b5881f | TX2 d99.99-Nov 30 2026: station online 12 s after a CLI SET, twice; Q-FW-01, Q-NTRIPC-01 pass | A WiFi network added over the CLI wasn't used until a reboot |
| F-021 | 8e9c4e1f | TX2 d99.99-Nov 30 2026: USB command mode kept through 4 of 4 BLE disconnects | A Bluetooth client disconnecting forced the USB menu and command mode to exit too |
| F-022 | 2ce6c568 (with F-023) | TX2: 4 of 4 LISTs over BLE complete from the Windows desktop | LIST over BLE lost part of the `$SPCTY` JSON and 13 rows, from one Windows desktop only |
| F-023 | 2ce6c568 | TX2 d99.99-Nov 30 2026: ble_test.py 15/15 twice, no status lines in BLE replies | Status output from the main loop (the battery line) went out on the BLE command channel, sometimes in the middle of a reply |
| F-024 | e86f0edd | TX2 d99.99-Dec 1 2026: hidden settings answer Unknown setting; wifiConfigOverAP on the CLI | `$SPSET` of a setting not exposed to the CLI answered OK but changed nothing |
| F-025 | 8b57edb5 | TX2: 6 WiFi starts, real address each time | The WiFi station was reported online with IP 0.0.0.0 |
| F-026 | 37c30817 | TX2 and Postcard: an image that boot-looped boots with the fix | A build that left 200-odd bytes of IRAM free panicked in `heap_caps_init()` on every boot |
| F-028 | 94ca31b0 | FPM: boot 1 clears it, boot 2 detects no sensor, boot 3 clean and named FPM | A Facet FP that once detected a tilt sensor tried it at every boot (`Tilt sensor failed to configure`) and kept the -T name |
| F-029 | 4a8e697a | FPM: Q-CLI-03 GET equals LIST; SET by name and index | `$SPGET,streamIntervalNMEA_0` returned an index (6) where LIST showed 500ms |
| F-030 | 7db8d090 | FPM: system status shows the L-Band and Bluetooth lines apart | The L-Band status line had its line break in the middle, so the Bluetooth status ran on from it |
| F-032 | 42fcf592 | FPM: M-BASE-01 and M-SURV-01 to 06 pass; survey took 102 s with observationSeconds 60 | The mosaic-X5 survey-in finished within a second and ignored observationSeconds and observationPositionAccuracy |
| F-033 | fc63d3e3 | FPM: M-CAST-02 source table check | The NTRIP caster's source table had no ENDSOURCETABLE line |
| F-034 | 1337f19b | FPM: Q-TCP-02 (failed before the fix), M-CAST-02 and M-TRANS-01 | A TCP server or NTRIP caster client disconnecting forced the USB menu and command mode to exit |
| F-031 | Closed: not a bug | FPM: loop timing build, 3 SPP connects and disconnects, no step over 300 ms | Suspected main loop pause after an SPP disconnect |
| F-035 | 5fcd694d | FPM: Q-CLI-04 (failed before the fix); Q-CLI, Q-SET and Q-MODE tests | After `$SPEXE,EXIT` over USB the unit stayed in the main menu, main loop stopped, until another key or a 2 minute timeout |
| F-036 | 0a241468 | FPM (failed on the pre-fix build, passes after): C-COORD-01 to 04; `webconfig_coordinates_test.js` 181/181 (74/180 before) | Web Config numbered the coordinate formats one off from the firmware and mis-formatted most of them, which blocked saving any setting with a geodetic fixed base; both formatters lost the sign between -1 and 0 degrees |
| F-037 | cea27584 | FPM (failed on the pre-fix build, passes after): C-RANGE-01, C-GNSS-01/02 | `$SPSET` accepted values the menus refuse: minElev 255, minCN0 -1, observationSeconds 59, a negative survey-in accuracy, autoFirmwareCheckMinutes 0, a LoRa frequency or gain out of range, espnowPeerCount above 5 |
| F-038 | 8d23d2c7 | FPM (failed on the pre-fix build, passes after): R-ESPNOW-01, R-ESPNOW-02 | Pairing a fifth ESP-NOW radio wrapped the peer count to 0; ESP-NOW added the empty slots as a 00:00:00:00:00:00 peer |
| F-039 | 10bc3f77 | FPM (failed on the pre-fix build, passes after): R-ESPNOW-02 | `$SPGET,espnowPeer_N` returned MACs without zero padding (2:11:22:33:44:1) |
| F-040 | ce12f40f | FPM (failed on the pre-fix build, passes after): R-ESPNOW-03, pairing ran its 30 s through rover state changes | ESP-NOW pairing was cancelled by any state change, so a rover fix change ended `$SPEXE,PAIR` at once |
| F-041 | d7c721b2 | FPM (failed on the pre-fix build, passes after): R-LORA-01 (mosaic COM2 NMEA streams read over USB) | `$SPSET,enableLora` did not reconfigure the GNSS: with enableNmeaOnRadio, NMEA kept going out COM2 to the LoRa radio |
| F-042 | 28ca48d9 | FPM (failed on the pre-fix build, passes after): U-FW-01 | Firmware check errors: No Internet was reported only to a Bluetooth CLI, and No Server came back as an SPGET error for newSubsystemFirmware |
| F-044 | 05dda5cf | Code reading (not reproducible on a unit until a LoRa release reaches x.10 or x.x.10) | LoRa firmware versions were packed as major*100 + minor*10 + patch, so 3.10.0 compared equal to 4.0.0 and a patch of 10 or more spilled into the minor number |
| F-045 | 0d0be2b8 | Code reading | Firmware menu key `T` (file length and CRC32 for a URL) worked without developer options, though it is only listed with them |
| F-046 | 614fb5b5 | Code reading | `microSDScanForFirmware()` read before the start of the name for microSD file names of one or two characters |
| F-043 | c4ed7faa | FPM (failed on the pre-fix build, passes after): U-FW-03 (second attempt failed before the fix), U-FW-04 | After a failed ESP32 OTA update (timeout, CRC mismatch) every later attempt failed with "failed to enter bootloader mode" until a reboot |

### F-074: TCP server client deleted during a write

- **Seen (Postcard, RC gate Q-TCP-01, d3.6-Dec 18 2026):** 0.37 s after `TCP Server client 0 disconnected from 10.10.10.44`, `[E][NetworkClient.cpp:429] write(): fail on fd -1, errno: 128` and then `Guru Meditation Error: Core 1 panic'ed (InstrFetchProhibited)` with PC 0x00c000e0 (a call through a freed object).
- **Cause:** the rest of F-050. Fix 2 there made `tcpServerStopClient` take `ringBufferSemaphore` around `stop()` and `delete`, but with a 300 ms timeout after which it deleted the client anyway. A write to a broken connection can block for seconds (NetworkClient retries), so the main loop deleted the client while `handleGnssDataTask` was inside `write()`. The TCP client got the stronger version in 3a8091c0; the TCP server didn't.
- **Fix (f200b437, no RAM):** when the semaphore isn't free, leave the client for the next pass (`tcpServerClientUpdate` calls the stop again; the GNSS task doesn't start a new write once the sending bit is clear). `tcpServerStop` retries for up to 12 s.
- **Verified (Postcard):** see the table. A first round on 2026-12-18 ran the old build by mistake (the update suite had left the unit booting app1, see README); it was repeated on the CI build of 5ed34b2a. Not reproduced on demand: clean closes, resets and a stalled receiver all made the unit's write fail fast (`errno 104`) before the stop took the lock, on the RC build as well (200 cycles).
- **Same pattern left:** `udpServerStop` still deletes the UDP server after a 300 ms lock timeout. UDP sends don't block for long, so it hasn't been seen failing.

### F-069: NTP time a whole second behind after a time pulse sync (fixed)

- **Seen (EVK, ntp suite, 2026-12-04):** N-NTP-03 measured the unit -1000.2 ms from time.cloudflare.com. N-NTP-04 saw the next resync step the clock by +1000524 us. Over 6 reboots N-NTP-02 measured -1000.4, -0.4, -8000.4, -1000.1, -0.28 and -0.25 ms; with two more from the state lines, 5 of 8 boots served time 1 s or 8 s behind until the next resync (59 s). The 8 s case followed an NTP mode re-entry with a full GNSS reconfiguration.
- **What the u-blox library does (v3.1.14, `u-blox_GNSS.cpp`):** `processUBXpacket()` writes every TIM-TP it parses into `packetUBXTIMTP->data`, but copies it to `callbackData` only when `callbackCopyValid` is false, then sets it. `checkCallbacks()` calls the callback and clears `callbackCopyValid`. So the callback copy is the first TIM-TP parsed since the last `checkCallbacks()`, held until consumed; later ones only update `data`. The firmware calls `checkCallbacks()` only from `GNSS_ZED::update()` in the main loop, while `checkUblox()` also runs inside every command wait (`waitForResponse()` during VALSETs). `storeTIMTPdata()` stamped `timTpArrivalMillis = millis()` when the callback ran, so an old copy looked fresh to `tpISR()`.
- **Not the whole cause:** with the held copy rejected (fc75035f: use the copy only when it matches `packetUBXTIMTP->data`), 2 of 9 boots were still -1000.1 and -1018.0 ms off. A TIM-TP parsed just before its pulse (inside a VALSET wait during the boot configuration) and delivered just after it is both the latest and stamped fresh; if the next TIM-TP is not delivered before the next pulse, that pulse sets the clock to the previous second. The receiver's own I2C buffer can delay a TIM-TP the same way, so no arrival stamp can be trusted.
- **Fix (no RAM):**
  1. fc75035f: `storeTIMTPdata()` ignores a callback copy that isn't the latest TIM-TP the library parsed (`GNSS_ZED::timTpIsLatest()`).
  2. 9cb4398f: `tpISR()` trusts a time pulse sync only when a later pulse agrees with it. The first sync sets the clock but `rtcSyncd` stays false (no time served) until the clock, read at a later sync within 2.5 s, is on the TIM-TP's second. A 59 s resync that disagrees with the clock by a whole second doesn't step it: it clears `rtcSyncd` (NO_SYNC) and syncs again the same way.
  3. bfc8a948: while a sync is unconfirmed, `tpISR()` syncs at every pulse (`syncRTCInterval` 1000). Without it, a server that left SYNC after F-065's 3 minutes kept the 59 s interval, never got its confirming pulse within 2.5 s, and stayed in NO_SYNC (seen once on the EVK).
- **RAM:** the pending state uses the existing `rtcSyncd`, `lastRTCSync`, `gnssSyncTv` and `syncRTCInterval`; no new globals or statics. The 12-byte proposal (ISR statics) was not used.
- **Verified (EVK, 2026-12-04):** RAM unchanged (85872 bytes). N-NTP-02, 10 reboots in a row on 9cb4398f (bfc8a948 changes only the path after a lost sync): first sync minus the next resync -0.342 to +0.053 ms (0.053, -0.049, -0.326, -0.342, -0.275, -0.167, -0.025, -0.263, -0.119, -0.194), and the unit's clock in every SYNC state line within 0.07 s of this computer's. The full ntp suite passed on 1f61e4e0 (N-NTP-04 resync steps +195 to +414 us). Boot to SYNC is about 3.5 s longer (confirming pulse).
- **Left:** `rtcUpdate()`'s PVT path has the same staleness (the system time is set 3-4 s behind at boot), but NTP doesn't serve until the confirmed time pulse sync.

### F-065: NTP keeps claiming stratum 1 after GNSS time is lost (fixed)

- **Code:** STATE_NTPSERVER_SYNC dropped to NO_SYNC only when `rtcSyncd` was false, and `rtcSyncd` was cleared only by a time zone change. Without GNSS time the server kept answering stratum 1, LI 0 from a free-running ESP32 clock (about +7 ppm: 27 ms an hour, 0.65 s a day).
- **Fix (2d2ca953, bfc8a948, no RAM):** STATE_NTPSERVER_SYNC clears `rtcSyncd` when the last time pulse sync is over 3 minutes old (three resyncs), so the server stops answering. `tpISR()` syncs again at the next good pulse (with the F-069 confirmation).
- **Verified (EVK):** the main menu held open for 200 s (no time pulse syncs while it is open): on leaving it the server went to NO_SYNC, answered nothing for 2.5 s, then went back to SYNC with a confirmed sync at the same offset (46.05 ms against 45.97 ms before). RAM unchanged (85872 bytes).
- **Not run:** N-NTP-10 (GNSS stopped over the ZED's USB port) needs the EVK's ZED USB port, which isn't available on this bench (COM64 is another unit). Manual check: unplug the EVK's antenna for 5 minutes in NTP mode; the server should stop answering about 3 minutes after the last sync.

### F-071: NTP mode doesn't stay at 1Hz (fixed)

- **Seen (EVK):** entering NTP mode logged `ZED-F9P configured` and then `GNSS measurement rate was 1000 ms (nav rate 1), setting 250 ms (nav rate 1)`.
- **Cause:** STATE_NTPSERVER_NOT_STARTED calls `ntpConfigureUbloxModule()` (1Hz) and then `gnssConfigureDefaults()`, so `gnssUpdate()` applied `settings.measurementRateMs` next.
- **Fix (ef985338, no RAM):** `GNSS_ZED::setRate()` treats NTP mode like base mode: it uses 1Hz and leaves `settings.measurementRateMs` alone (the proposed change in `gnssUpdate()` would have let `setRate()` save 1000 ms as the user's rate). The GSV rate limit in the message configuration uses 1Hz in NTP mode too.
- **Verified (EVK ntp suite):** no measurement rate change while in NTP mode across 8 NTP mode starts (2 of them after a reboot); the `setting 250 ms` lines all follow a return to rover. measurementRateMs read back 250 after the run. RAM unchanged (85872 bytes).

### F-072: NTP handles one request per loop pass (fixed, partly)

- **Seen (EVK, N-NTP-05):** 50 requests back to back: 6 answered. Paced 1 ms apart: 28 of 50. 8 clients x 25 queries: 198 of 200, 95th percentile round trip 26 ms.
- **Cause:** `ntpServerUpdate()` read one datagram per call, and allocated and freed the 768-byte diagnostics buffer on every pass.
- **Fix (fe5f9d3d, no RAM):** NTP_STATE_SERVER_RUNNING serves up to 8 queued requests per pass, and allocates `ntpDiag` (PSRAM) only when a request is waiting. The loop checks `available()` rather than `parsePacket()`'s return: `NetworkUDP::parsePacket()` returns 0 while a datagram is still buffered.
- **Verified (EVK N-NTP-05):** 1 ms spacing 35 of 50 (was 28), 8 clients 198 of 200 with a 95th percentile round trip of 13 ms (was 26 ms). RAM unchanged (85872 bytes).
- **Left:** back-to-back bursts are still 6-7 of 50. The limit is lwIP's UDP receive mailbox (`CONFIG_LWIP_UDP_RECVMBOX_SIZE=6` in the core's sdkconfig): the 7th datagram of a burst is dropped before the main loop sees it. Raising it needs a core library rebuild and internal RAM, so it is left. Requests that wait in the queue still get a late receive timestamp (no hardware timestamp on the W5500 path).

### F-067: NTP answers non-client packets (fixed)

- **Seen (EVK, N-NTP-07):** 48-byte packets of mode 0, 2, 4, 5, 6 and 7, random bytes and 48 bytes of 0xFF were all answered with a mode 4 reply.
- **Fix (2fa7790c, no RAM):** `ntpProcessOneRequest()` answers mode 3 only; other modes are dropped with `NTP request ignored: mode N` in the diagnostics.
- **Verified (EVK N-NTP-07):** only client requests answered, no crash. RAM unchanged (85872 bytes).

### F-066: SPSET accepts out-of-range NTP settings (fixed)

- **Seen (EVK, N-NTP-06):** SPSET accepted ntpPollExponent 2 and 18, ntpPrecision 1 and -31, ntpRootDelay and ntpRootDispersion 1000001, and ethernetNtpPort 0.
- **Fix (4e1cf5e3, no RAM: const table in flash):** `commandSettingRanges[]` has ethernetNtpPort 1-65535, ntpPollExponent 3-17, ntpPrecision -30-0, ntpRootDelay and ntpRootDispersion 0-1000000, the NTP menu's limits. The NTP menu now refuses port 0 too.
- **Verified (EVK N-NTP-06).** RAM unchanged (85872 bytes).
- **Also seen, not changed:** `$SPGET,lastState` returns the state number (23 in NTP mode), while `$SPSET,lastState` takes 0-3 (lastState is deprecated for setState). A new ethernetNtpPort takes effect when NTP mode restarts; neither the menu nor the CLI says so.

### F-068: NTP replies are always version 4 (fixed)

- **Seen (EVK, N-NTP-03/07):** requests of version 1, 2 and 3 were answered with version 4.
- **Fix (95a30a5b, no RAM):** the reply copies the request's version when it is 1-4 (RFC 4330), otherwise 4.
- **Verified (EVK N-NTP-03):** a version 3 request gets a version 3 reply. RAM unchanged (85872 bytes).

### F-060: Web Config on the EVK panics in mDNS (fixed)

- **Seen (EVK, Ethernet, ESP-NOW on with no peers, webconfig suite):** W-WEB-02 and W-WEB-03 panicked a few seconds after the page loaded: `Guru Meditation Error: Core 0 panic'ed (LoadProhibited)`, EXCVADDR 0xabba1234 or garbage. Backtrace: `esp_netif_get_netif_impl` <- `_udp_recv` (mdns_networking_lwip.c:190) <- `udp_input` <- `ip4_input` <- `ethernet_input` <- `tcpip_thread`. A second panic during the core dump, then a reboot.
- **Reproduced:** 3 of 6 Web Config sessions (W-WEB-02/03 three times) panicked with the same backtrace. With `enableEspNow` 0: 0 of 6. A quiet unit with only mDNS queries from this computer (120 in 30 s) did not panic: the freed memory has to be reused first, and the page load does that.
- **Cause:** entering Web Config turns ESP-NOW off and on again. With ESP-NOW the only WiFi user, that is `WiFi.mode(WIFI_OFF)`, and arduino-esp32 3.0.7 `wifiLowLevelDeinit()` destroys the default WiFi station and soft AP `esp_netif`s. mDNS (espressif mdns 1.4.0, predefined STA/AP/ETH interfaces) caches the station `esp_netif` and clears it only on a station disconnect, which an ESP-NOW only station never has. mDNS keeps running on Ethernet, and `_udp_recv` looks up every interface for each packet, so the next mDNS packet over Ethernet reads the freed station interface. Not from d5346284 (mDNS left running on mask changes): an ESP-NOW cycle doesn't change the mDNS request mask, so earlier firmware didn't restart mDNS here either.
- **Fix (5fb110b4, no RAM: globals 85872 before and after):** `RTK_WIFI::setWiFiMode()`, the only `WiFi.mode()` call, stops mDNS before turning WiFi fully off (while the interfaces are still valid; `mdns_free()` drops the cached pointers) and starts it again on the remaining interfaces afterwards. Only when WiFi goes fully off with mDNS running, so the AP to AP+STA change that d5346284 protects is untouched.
- **Verified (EVK, fix build):** W-WEB-02/03 five times, 10 of 10 pass, each with the WIFI_OFF and ESP-NOW restart. mDNS answers `rtk.local` over Ethernet 5 of 5 in rover, in Web Config after the WiFi cycle, and in rover after leaving.
- **Soak (EVK, fix build, 2026-12-03 18:02-20:47):** quick (with rtcm), webconfig, modes, deep and update four times each: 212 passed, 0 failed, 0 errors (16 more Web Config sessions, no panic).
- **Other products:** the same stale pointer needs mDNS to have received a packet before WiFi goes off and to keep running afterwards, on Ethernet in practice. Units without Ethernet stop mDNS with their last network, so the EVK is the product that hits it.

### F-061: network tests assumed a WiFi station (harness)

- **Seen (EVK, quick suite with `--have wifi --have ethernet`):** Q-NTRIPS-01, Q-TCP-01/02/03 and Q-WEB-01 failed `WiFi station online within 90 s`. Q-FW-01 and Q-NTRIPC-01 passed over Ethernet.
- **Cause:** `tcpOverWiFiStation` only picks station over soft AP. On the EVK Ethernet is the default interface, the services run over it, and the WiFi station isn't started. `wait_station_ip()` waited only for a WiFi station line.
- **Fix (bee5551e):** with `--have ethernet` on a unit with Ethernet online, `wait_station_ip()` takes the Ethernet address from the System status screen.
- **Verified (EVK):** Q-NTRIPS-01, Q-TCP-01/02/03 and Q-WEB-01 pass over Ethernet; the update and webconfig suites use the same path.

### F-062: ZED GSV rate rescaled with the measurement rate (by design)

- **Seen (EVK, measurementRateMs 250, GSV 1):** after the quick and modes suites `ubxMessageRate_NMEA_GSV` read 4.
- **Cause:** `GNSS_ZED::setRate()` sets GSV to the solution rate (GSV once a second) whenever it writes a new rate to the receiver. Q-SET-01 changes the rate, and every base to rover change writes it again (base runs at 1Hz). The user's GSV 1 at 4Hz (GSV four times a second) is overwritten each time. The early return in `setRate()` (receiver already at the rate) is how a unit keeps GSV 1 at 4Hz in the first place.
- **Not changed:** long-standing behaviour, not from this RC, so no firmware change was made. A user who wants GSV faster than 1Hz loses it after a base session; keeping a user's GSV rate would need a decision.
- **Harness (8c3c2942):** Q-SET-01 puts the rate back, waits for the configuration to finish, and restores GSV last. The modes suite still reports the change, as a warning.

### F-063: W-WEB-05 left coordinateInputType changed (harness)

- **Seen (EVK):** after the webconfig suite `coordinateInputType` was 7 (DD MM SS), was 0.
- **Cause:** the unit records the format typed into Web Config. W-WEB-05 didn't restore it.
- **Fix (56f4cd1b):** W-WEB-05 restores `coordinateInputType` too.

### F-049: ZED-X20P reports HAS PPP as RTK Float (expected)

- **Seen (FPX-T, two-unit radio run):** with no base running and no corrections source enabled, `Rover Accuracy (m): ~0.4 ... GNSS State: RTK Float`, and the state machine went to STATE_ROVER_RTK_FLOAT. R-ESPNOW-12's "rover starts without RTK" check never passed for that reason (the RTCM over ESP-NOW did arrive: 35 packets).
- **Cause:** on the ZED-X20P the converged Galileo HAS solution is carrier solution 1. `GNSS_ZED::isRTKFloat()` is `_carrierSolution == 1`, and every caller (rover accuracy line, state machine, display) checks it before `isPppConverged()` (`pppMode == HAS && _carrierSolution == 1`). So HAS is shown as RTK Float.
- **Proposed fix:** report RTK Float/Fix only while RTCM corrections are actually arriving (the corrections source is active), otherwise report PPP converged; or use the receiver's own correction type if UBX gives it. Needs a decision on what the display should show for HAS.
- **Decision (2026-12-03):** expected behaviour. A converged HAS solution is shown as RTK Float. No firmware change.
- **Harness:** the two-unit radio tests now turn pppMode off on the rover for the test.

### F-059: DATA port baud rate reset at every boot

- **Seen (Postcard):** `$SPSET,dataPortBaud,115200` + SAVE read back 460800 after a reboot.
- **Cause:** 0e65195cd (LoRa OTA rework, this RC) made `forceGnssCommunicationRate()` copy the ESP32-to-GNSS rate into `settings.dataPortBaud`. On Postcard and Torch X2 that setting is the LG290P DATA port (to the USB hub). On the other products the copy was a no-op.
- **Fix (5b462029, no RAM):** removed the copy. Callers already get the rate through the reference argument.
- **Verified (Postcard):** 115200 survives a reboot; restored to 460800.

### F-058: UM980 identity read fails at boot

- **Seen (Torch):** `Unicore Model Unknown 0 firmware: 17548` (model read failed) or `firmware: Error`. Reproduced in 3 of 5 reboots. About half of the boots that looked good were saved by the existing 2 s retry.
- **Cause (SparkFun Unicore library 2.0.2):** the command and query wait loops parse one byte per millisecond; the UM980 sends about 11 bytes per ms at 115200, so the 2 KB receive buffer overflows and the OK or the binary VERSION reply is dropped. Also, the init functions cleared their received marker after `sendCommand()`, discarding a reply that arrived early (also behind `Failed to get response from RecTime start`).
- **Fix (library f8e648e, no RAM):** parse every waiting byte before pausing, time out by the clock, clear the markers before sending. Needs a library release and the firmware built against it.
- **Verified (Torch):** 10 of 10 boots read the identity first try in 0.06-0.14 s; no library timeouts in the boot log.

### F-057: GNSS data stops after a firmware update that doesn't reboot

- **Seen (FPX-T, U-FW-03 with a new check):** after an ESP32 update refused for a bad CRC (`Firmware update failed, not rebooting`), the TCP server accepted a connection but sent no NMEA in 8 s.
- **Cause:** `otaStateFirmwareUpdate()` calls `tasksStopGnssUart()` before installing. A successful update reboots, but a failed one, or one with nothing to install, only calls `otaUpdateStop()`, and nothing starts the GNSS tasks again until a mode change. Every product.
- **Fix (74e614e9, no RAM):** both not-rebooting exits call `tasksStartGnssUart()` (it only starts tasks that aren't running).
- **Verified (FPX-T):** U-FW-03 now passes: two refused updates, no reboot, then 602 NMEA sentences in 8 s over TCP.

### F-056: Torch LoRa radio update over WiFi crashes (fixed)

- **Seen (compat.py, Torch):** `$SPEXE,UPDATEFIRMWARE` with a LoRa image: `LoRa (STM32WL) updating from v3.0.1 to v0.0.5`, then `Guru Meditation Error ... LoadProhibited` (EXCVADDR 0x28) and a reboot. The radio was untouched (still 3.0.1).
- **Cause:** backtrace `HardwareSerial::updateBaudRate` <- `loraEsp32UartConfigure8E1` <- `stm32StreamFirmware` <- `otaFirmwareUpdate`. On the Torch `loraEsp32UartSelect()` returns a UART only when `serialGNSS` is null; with the GNSS running it returns nullptr, and the update dereferences it.
- **Fix so far (9240e428, no RAM):** the update stops with `can't be updated here: its UART is in use by the GNSS` and reports a failed update. Verified on the Torch: no crash, the radio still reports 3.0.1.
- **Fixed (7bf1e041, no RAM):** on the Torch the update uses the GNSS UART object (UART1, muxed to the radio's bootloader UART). The firmware update already stops the GNSS tasks first (otaStateFirmwareUpdate). `loraSerialCapture()` empties the receive buffer after switching to the radio, as on the FP (F-055): between blocks the mux is back on the UM980 and its output lands on UART1. `loraEsp32UartRestore()` restarts UART1 at the rate the GNSS UART was started with (`forceGnssCommunicationRate()`: 115200 on the Torch), not `dataPortBaud`. The version read after the update is skipped on the Torch (its radio answers AT commands on the other UART); the next boot reads it.
- **Verified (Torch, UM980, LoRa 3.0.1):** 3.0.1 reinstalled; 2.0.1 and 2.0.2 (the Torch radio builds) installed and passed Q-LORA-01, R-LORA-01 and R-LORA-02; 3.0.1 restored, twice. GNSS fix after each reboot. Not tried: 0.0.5 and 1.0.2, which may not be built for the Torch radio.
- **Harness:** compat.py counted the crash reboot as a finished install; it now fails an install that crashed (f438d82f).

### F-055: LoRa update fails on a Facet FP with tilt and leaves the radio without firmware

- **Seen (compat.py, FPX-T):** installing LoRa 0.0.5 over 3.0.1: bootloader synced, flash erased, then `Write memory command failed, addr: 0x08001300` three times and `firmware update failed!`. The restore of 3.0.1 failed the same way (at 0x08000A00) and the radio reported `Unknown`.
- **Cause:** on the FP the radio's bootloader UART and the IM19 share ESP32 UART2 through switch 3. `loraSerialRelease()` switches back to the IMU after every 256-byte block, and the IM19's binary output (115200 8N1) fills the receive buffer until the next block switches to the radio. The ACK wait then reads a stale byte as the bootloader's ACK (0x79) or NACK (0x1F); once out of step every retry fails. Units without an IM19 (the FPL) don't see it.
- **Fix (ff6c3c24, no RAM):** `loraSerialCapture()` on the FP waits one byte time after switching to the radio and empties the receive buffer.
- **Recovered and verified (FPX-T):** `compat.py --recover 3.0.1` reinstalled the radio; then 0.0.5 and 1.0.2 installed, Q-LORA-01, R-LORA-01 and R-LORA-02 passed on each, and 3.0.1 was restored.
- **Field impact:** an FP with tilt that takes a LoRa update in the field can be left with a radio that has no firmware; another update attempt on firmware with this fix recovers it.

### F-054: Torch stuck in config wait after a profile change (RTCM 1033 request never clears)

- **Seen (Torch, first deep run):** D-SET-01 sets `profileNumber`. After it, D-MODE-01 ended with `gnssConfigPending` stuck at 1 and the unit sat in STATE_ROVER_CONFIG_WAIT; D-SOAK-01 then hung in STATE_BASE_CONFIG_WAIT. Every later mode change waited forever.
- **Cause:** `changeProfileNumber()` (and factory reset, the System menu full reconfigure, NTP start) call `gnssConfigureDefaults()`, which sets every request bit including `GNSS_CONFIG_RTCM_1033`. On the Torch's UM980 (firmware 17548) `CONFIG BASEANTENNAMODEL ...` gets no reply (library: "Command timeout"), so `configureRtcm1033()` returned false on every pass. The mode-change states wait for all request bits to clear. The request word is saved to NVM, so the hang survived a reboot.
- **Fix:** `GNSS_UM980::configureRtcm1033()` tries the command twice; if the receiver doesn't answer it prints a message and clears the request. No new RAM (stack only).
- **Verified (Torch):** after flashing, the saved request cleared at boot with the message; `SPSET profileNumber 0` completed configuration in 18 s; fixed base then rover each completed.
- **Open:** the Torch can't send an antenna description in RTCM 1033 on this UM980 firmware. Whether newer UM980 firmware accepts the command is untested. Design note: any GNSS request bit that can't complete blocks mode changes on every platform; a retry limit in `gnssUpdate()` would cover the general case but needs RAM for counters (not done).

### F-053: PPP settings set over the CLI or Web Config were not applied to the receiver

- **Seen (FPX-T + Torch radio run):** the radio tests set `pppMode 0` on the FPX rover to keep HAS out of the RTK check (F-049), but the FPX stayed in RTK Float, through a reboot, with no corrections source on. R-ESPNOW-12 "rover starts without RTK" failed for that reason.
- **Cause:** `pppMode`, `pppDatum`, `pppTimeout` and the two convergence settings had no update callback in the settings table, so `$SPSET` changed the value but nothing requested `GNSS_CONFIG_PPP`. Only the serial menu did. The ZED kept Galileo HAS on from its saved configuration.
- **Fix:** the five ppp* entries use `gnssCmdUpdateSetting`, which now requests `GNSS_CONFIG_PPP` for them. No new RAM.
- **Verified (FPX-T):** `SPSET pppMode 0` dropped the unit to 3D Fix within 60 s; `pppMode 2` brought back PPP Converging (then RTK Float: F-049).

### F-050: TCP server client freed from two tasks

- **Seen (FPX-T, release gate Q-TCP-01):** when the PC's TCP client closed, `TCP Server client 0 disconnected from 10.10.10.44` printed twice, then `CORRUPT HEAP: Bad tail ... assert failed: multi_heap_free` and a reboot. Backtrace: `handleGnssDataTask` > `tcpServerSendData` > `tcpServerClientSendData` > `tcpServerStopClient` > `delete tcpServerClient[index]`.
- **Cause:** a failed write in `tcpServerClientSendData` (GNSS data task) called `tcpServerStopClient`, which deletes the `NetworkClient`. The main loop's `tcpServerClientUpdate` also stops a client it finds disconnected. Both deleted the same client. `tcpServerClientWriteError` was declared and read for this, but never set. The bug is on main as well.
- **Fix 1:** the GNSS task only sets the client's write error bit and stops sending to it; `tcpServerClientUpdate` treats the bit as a broken link and stops the client (the TCP client already works this way with `tcpClientWriteError`). With only this fix, 1 of 4 Q-TCP-01 runs still crashed at the disconnect (`LoadProhibited` in lwIP `udp_sendto`, heap damaged): the main loop could still free the client while the GNSS task was in the middle of a write to it.
- **Fix 2:** `tcpServerStopClient` holds `ringBufferSemaphore` (which `handleGnssDataTask` holds for its whole send pass) around `stop()` and `delete`. No new RAM.
- **Verified:** Q-TCP-01 and Q-TCP-02 eight times in a row on the FPX-T, no crash.
- **Same pattern, not seen failing:** `udpServerStop` and `tcpClientStop` deleted their objects from the main loop while the GNSS task could be sending through them. c08647a2 takes the same ringBufferSemaphore lock around both deletes (TcpClient already stopped on the write-error flag). No new RAM. Q-TCP-01/02 passed 6/6 on the FPX-T; Q-TCP-03 (b4e02415) now drives the unit as a TCP client of this computer: on the FPX-T it reconnected within 0.2 s after each of 4 closes from this computer, and survived 4 client shutdowns mid-stream.

### F-051: UM980 survey-in restart hangs in STATE_BASE_TEMP_SETTLE

- **Seen (Torch, release gate M-SURV-02):** a second `setState 1` 20 s into a survey-in went to STATE_BASE_TEMP_SETTLE and stayed there 8 minutes: `Waiting for Horz Accuracy < 2.00 (m): 0.00, SIV: 30`. The FPX (ZED) passes the same test.
- **Cause:** `GNSS_UM980::configureBase()` returned early when the receiver was already in survey-in mode, so `setModel` never took it out of BASE TIME mode. In that mode the UM980 reports zero deviations, so the settle step never sees an accuracy to accept. The comment in `configureBase()` describes this for power-up; restarting a survey hits it too.
- **Fix:** only the fixed-base early return is kept. A survey-in always goes through `setModel`, and `surveyInStart()` then starts a fresh average.

### F-052: battery level over 100%, banner blank line

- **Postcard (MAX17048):** `Batt (103%)` at 4.22 V. Web Config already capped the value at 100; serial, display and logs did not. `checkBatteryLevels()` now caps the MAX17048 reading at 100.
- **Torch:** `identifyBoard()` added `\r\n` to the product name when there is no ADC ID, so the banner box had an empty line and `=` rows two characters too wide. The harness's banner pattern also expected `(ADC ID`, so Q-BOOT-01 failed on the Torch.

### Fixes (2026-11-28)

The commits on `hardware_test` change the CLI as follows. Flash a build with them and rerun with `--probe-known` to verify, then remove the entries from `KNOWN_ISSUES`.

- F-001, F-008: string responses are escaped into a buffer sized for the value, and every response uses `snprintf`. The SPGET value buffer is `COMMAND_VALUE_LENGTH` (250), checked against `csvUrl` at compile time. Since 695f6535 the response, SPGET value and LIST value buffers come from `rtkMalloc()`, which is PSRAM on units with PSRAM (F-016).
- RAM impact of the fixes. Internal heap: none on units with PSRAM. Units without PSRAM fall back to `malloc()` for each response while it is built. Globals: one `bool` (`commandCheckFirmwareByExecute`, F-006). Stack: less than before on the GET, SET-reply and LIST paths. `commandValidateValue()` keeps its name buffers and its error text in PSRAM, so SPSET adds only a few locals (approved 2026-11-28, along with the `bool`).
- F-002: unknown or failed SPEXE commands reply on every interface.
- F-004: LIST escapes quotes (and backslashes, F-012) like GET and SET.
- F-005: string settings are copied with `commandCopyString()`, which truncates and terminates. SPSET now refuses an overlong value instead (F-010).
- F-006: `$SPEXE,CHECKFIRMWARE` starts the check. `$SPGET,espNewFirmwareVersion` still works for existing apps but is deprecated, so Q-CLI-03 still skips it.
- F-007: `$SPGET,profileNumber` returns the active profile. SPSET answers `Setting is read only`.
- F-009: `$SP,,,ERROR,Command too long`, after the rest of the line is dropped.
- F-010, F-011: SPSET checks the value against the setting type (`commandValidateValue()`): bools take true/false/1/0, floats must be finite, integers must be whole and in range (true/false also accepted), strings must fit. Web Config and the settings files are not checked. D-SET-01 should now see errors instead of notes.
- F-012: a backslash escapes exactly the next character. Responses escape `\` as `\\`. A lone backslash before the next character is now dropped (`"back\slash"` stores `backslash`), not an error. More than 10 arguments is refused (`Too many arguments`) rather than written past the token array.


### F-001: `$SPGET` of a long string setting smashes the stack

- **Reproduce:** enter command mode on USB and send `$SPGET,csvUrl*XX` (any unit, since `csvUrl` is on every platform).
- **Seen:** the reply is garbled (`...RTK-EverywSPGET,csvUrl,"csv"*49`), then `Stack smashing protect failure!` and a backtrace. Then the unit hangs (F-003).
- **Cause:** `processCommand()` passes `char valueBuffer[100]` to `getSettingValue()`. The `tCharArry` case calls `writeToString(settingValueStr, ptr)`, which copies with no length limit ([menuCommands.ino:3184](../../RTK_Everywhere/menuCommands.ino#L3184)). `csvUrl` is `char[192]` (`OTA_FIRMWARE_CSV_URL_LENGTH`), and its default is 117 characters. A phone app that reads all settings with GET hits this.
- **Fix idea:**
  - Size `valueBuffer` for the largest setting, or pass the buffer size down and use `snprintf`.
  - The responses' `innerBuffer[200]` also needs checking: a 192-character value plus the command name doesn't fit.


### F-002: unknown `$SPEXE` has no reply on USB

- **Reproduce:** `$SPEXE,NOSUCHCOMMAND*XX` on USB. Nothing comes back, so a client waits for its timeout.
- **Cause:** `commandSendExecuteErrorResponse()` returns early unless `bluetoothCommandIsConnected()` ([menuCommands.ino:876](../../RTK_Everywhere/menuCommands.ino#L876)). The other error responses don't have this check.
- **Fix idea:** remove the check, like the other `commandSend*` functions.


### F-004: LIST doesn't escape quotes

- `commandSendExecuteListResponse()` builds `escapedSettingValue`, but then prints `settingValue` ([menuCommands.ino:977](../../RTK_Everywhere/menuCommands.ino#L977)). A string setting that contains `"` comes out unescaped in LIST, and an app parsing it splits the fields wrongly.
- `escapedSettingValue[100]` can also overflow when a long value contains many quotes, since each quote takes two bytes.
- **Seen:** after `$SPSET,ntripClientMountPoint,"he said \"hi\""`, LIST sends `$SPLST,ntripClientMountPoint,char[50],"he said "hi""*25`. GET and SET reply correctly with `\"hi\"`.
- **Test:** D-CLI-02 checks the raw LIST line.


### F-005: full-length char settings aren't terminated

- `updateSettingWithValue()` stores `tCharArry` values with `strncpy(ptr, value, qualifier)` ([menuCommands.ino:1388](../../RTK_Everywhere/menuCommands.ino#L1388)). A value of `qualifier` or more characters leaves no terminating NUL, so later reads run into the next setting.
- **Seen:**
  - After a 150-character `profileName` (char[50]), GET returns 50 `A`s followed by ` `, which are bytes from the next setting.
  - D-SET-01 found the same on `ntripServerMountPoint_3` (58 in char[50]), `pointPerfectDeviceProfileToken` (55 in char[40]) and `tcpClientHost` (52 in char[50]).
  - Other settings look fine only because their neighbour starts with a zero byte.
- **Effect:** the bad string is saved to flash and sent to the GNSS, to NTRIP and to apps.
- **Fix idea:** use `strlcpy(ptr, value, qualifier)`, or reject values that are too long with an error.
- **Test:** D-SET-01 sets each char setting to N and N+1 characters, then checks the stored length.


### F-006 (behavior): GET of `espNewFirmwareVersion` acts instead of reading

- `getSettingValue()` answers `OK`, sets `otaRequestFirmwareVersionCheck` and `forceMenuExit` ([menuCommands.ino:3389](../../RTK_Everywhere/menuCommands.ino#L3389)). Meanwhile LIST shows `NotYetRetrieved`.
- A client that reads every setting with GET (as a phone app or this harness might) starts a network check and is dropped out of command mode part way through. Commands sent after that go to the main menu instead.
- **Harness:** Q-CLI-03 skips it, and the driver now notices `Command mode forced exit`.
- **Question for the firmware:** should this be an `$SPEXE` command instead?


### F-007: `profileNumber` can't be read with GET

- It appears in the `$SPGET,changedSettings` header and in LIST, but `$SPGET,profileNumber` returns `Unknown setting`.
- **Reproduce:** `$SPGET,profileNumber*XX`.


### F-008: string replies overflow a 100-byte stack buffer

- `commandSendStringOkResponse()` and `commandSendStringResponse()` copy the value into `char escapedValueBuffer[100]` with no bounds check ([menuCommands.ino:896](../../RTK_Everywhere/menuCommands.ino#L896), [menuCommands.ino:920](../../RTK_Everywhere/menuCommands.ino#L920)). A quote takes two bytes, so 50 quotes are enough to overflow it.
- **Seen:** SET with a 150-character value replies `$SPSET,profileName,"AAAA…AAAASPSET,profileName,"AAAA…",OK*4B`. The buffer overran into `innerBuffer`. It didn't crash this time, but it overwrites the stack, the same kind of bug as F-001.
- F-001's `csvUrl` (117 characters) goes through this path too, so a fix for F-001 must cover both buffers.
- **Fix idea:** size by the escaped length and use `snprintf` everywhere in the `commandSend*` functions, or escape straight into `innerBuffer` with a bound.


### F-009: overlong command lines are dropped silently

- `menuCommands()` passes a 200-byte buffer to `getUserInputString()`. A line that reaches the limit returns `INPUT_RESPONSE_OVERFLOW`, and the loop `continue`s without a reply. The rest of the line is then cleared at the next prompt.
- **Seen:** lines of 199, 200, 201, 260 and 400 characters got no reply. The CLI kept working.
- **Effect:** the client waits for its timeout. An error reply such as `$SP,,,ERROR,Command too long` would let it fail fast.


### F-010: SPSET doesn't validate input

- Numbers are parsed atoi/atof style. `abc` is stored as 0, and bools take any number (2 and -1 become true, `x` becomes false). In D-SET-01, 216 settings accepted at least one such value.
- A typo in an app or script sets 0 without any error. Examples:
  - `dynamicModel=abc` becomes 0.
  - Constellations become 0.
  - `correctionsPriority_*` become 0.
- This is one design issue, so D-SET-01 reports it as a note and doesn't fail on it.


### F-011: `nan` accepted for coordinates

- `fixedEcefX/Y/Z`, `fixedLat`, `fixedLong`, `fixedAltitude`, `antennaPhaseCenter`, `observationPositionAccuracy` and `surveyInStartingAccuracy` all accept `nan`.
- **Not yet tested:** starting a fixed base with NaN coordinates. Planned for the deep suite; check what the GNSS and RTCM 1005 do.


### F-012: escaped backslash before a closing quote

- `$SPSET,ntripClientMountPoint,"back\slash"` is answered with `$SP,,,ERROR,Unclosed quote`.
- In `processCommand()`, a backslash with `inEscape` already set doesn't clear it, so the closing quote is treated as escaped.
- **Effect:** a value can't contain a backslash next to a quote, or a trailing backslash. Rare, but Wi-Fi passwords can contain backslashes.

### F-013: unchecked array index in suffixed settings

- `updateSettingWithValue()` and `getSettingValue()` read the index from the setting name with `sscanf(suffix, "%d", ...)` (23 places in menuCommands.ino) and use it directly: `settings.wifiNetworks[network]`, `ntripServer_*[server]`, `regionalCorrectionTopics[region]`, `espnowPeers[suffixNum]`, `mosaicStreamIntervalsNMEA[stream]`. A negative number is also accepted.
- `$SPSET,wifiNetwork_99SSID,"x"` would write past the array. Not tried on hardware.
- Every suffixed entry already holds its array count in `qualifier` (`MAX_WIFI_NETWORKS`, `NTRIP_SERVER_MAX`, `ESPNOW_MAX_PEERS`, `numRegionalAreas`, ...).
- **Proposed fix (no RAM):** one helper, `bool commandSuffixIndex(const char *suffix, const char *format, int count, int *index)`. It parses the index and returns false unless `0 <= index < count`. Replace each `sscanf(suffix, ...)` with it, passing `rtkSettingsEntries[i].qualifier`. An index out of range is then answered with `Unknown setting`, like any other bad name. Stack use is unchanged (one `int`), with no globals and no heap. Add a D-SET case: `wifiNetwork_99SSID`, `wifiNetwork_-1SSID` and `ntripServerCasterHost_9` must be refused, and no other setting may change.

- **Fixed:** 430f67bd reads the index with `commandSuffixIndex()` at all 36 sites (menuCommands, NVM, GNSS_Mosaic). 54c91175 stops the last catch in `updateSettingWithValue()` from answering OK for such a name. D-SET-02 passes: SET and GET are refused, and no setting changes.

### F-014: LoRa doesn't answer at boot (FPL)

- Every boot of the FPL logs `LoRa Error: Unable to enter command mode`, about 12 s after reset: `AT+V?` gets no answer, nor after `+++` ([LoRa.ino:1797](../../RTK_Everywhere/LoRa.ino#L1797)).
- Q-BOOT-01 doesn't catch it: it only scans the boot log up to the first steady state.
- The STM32_Update sketch (from-array update, option `a`) couldn't read a version either. The radio's bootloader still worked.
- 2026-11-28: updated the FPL radio to 3.0.1 with STM32_Update. The first attempt failed at 73% (`Write memory command failed, addr: 0x0800e900` three times). The second attempt completed in 10.6 s, and the radio then reported 3.0.1. Write failures in the updater look intermittent: an update in the field should retry the whole update, not just the block.
- **Next:** confirm the radio answers at boot with the main firmware, then Q-LORA-01 (planned).


### F-015: STM32 (LoRa) update write failure

- The STM32_Update sketch's from-array update (option `a`) on the FPL stopped at 73%. `Write memory command failed, addr: 0x0800e900, len: 0x0100` repeated three times (the per-block retries), then `ERROR: Failed during write`. The radio was left without firmware.
- The next attempt, run straight after, completed in 10.6 s.
- **Closed:** the STM32 bootloader is in ROM, so a failed update is always recovered by programming the STM32 again. Seen once; the cause of the write error is not known.
- **Possible improvement, not a bug:** when a block still fails after its retries, restart the whole update automatically, or have the app tell the user to run the update again. Without that, LoRa stays unusable until the user retries.

### F-016: Bluetooth command task stack margin

- The Bluetooth command task (Bluetooth.ino) has a 4000 byte stack, and it runs `processCommand()`.
- With the F-008 buffers on the stack, a LIST over BLE left 420 bytes at the deepest point (ble_test.py). The old firmware wasn't measured; from the code it was about 600.
- 695f6535 moved the response, SPGET value and LIST value buffers to `rtkMalloc()` (PSRAM): 1104 bytes are now free at the deepest point.
- ble_test.py checks that more than 512 bytes are left.

### F-019: the CLI drops a command sent straight after a long reply

- **Reproduce (TX2, USB):** enter command mode, send `$SPEXE,LIST`, and send `$SPGET,setState` as soon as `$SPEXE,LIST,OK` arrives. Over 4 fresh sessions, the GET was lost 4 times out of 4. With a 100 ms pause before the GET, it was still lost 1 time out of 4. Later LISTs in the same session didn't lose the next command.
- **Seen:** the GET gets no reply at all, and the unit stays in command mode. A client that waits for the reply times out. hwtest.py stopped in discovery and at the end of a run, and a later run then found the unit still in command mode.
- **Cause:** `menuCommands()` reads each line with `getUserInputString()` ([support.ino](../../RTK_Everywhere/support.ino)), which starts with `clearBuffer()`: `systemFlush()` waits for the reply to drain, then a 20 ms delay, then everything already received is thrown away. A command that arrives in that window is lost. The current code is the same, so newer builds are likely affected. The FPL didn't show it, probably because its timing is different.
- **Effect:** any CLI client that sends its next command as soon as it sees the reply can lose a command at random. Over SPP too when it carries the menu. The BLE command channel has its own task and isn't affected.
- **Proposed fix (no RAM):** don't flush input before each command line in command mode. Add a flag to `getUserInputString()` (or a variant that skips `clearBuffer()`) and use it in `menuCommands()`. A `\n` after a `\r` already comes back as an empty line, and the loop ignores it. Interactive menus keep the flush.
- **Harness:** `rtk_device.command()` sends a command once more if it gets no reply, and records it in `events.dropped`. Q-CLI-02 checks that the command sent straight after a fresh session's LIST is answered the first time, and summary.md lists every resend.

### F-017: a WiFi network added over the CLI needs a reboot

- **Seen:** after `$SPSET,wifiNetwork_0SSID` and `Password` with SAVE, `$SPEXE,CHECKFIRMWARE` started the network. The station showed `WiFi Station Starting` but never scanned (with `debugWifiState` on, there were no WiFi lines at all), and the check timed out after 30 s. After a reboot, the same command scanned, connected and got an IP in a few seconds.
- A later check, after WiFi had stopped again (no consumers), logged `ERROR: Failed to get WiFi station IP address!` and timed out.
- **Effect:** an app that sets the WiFi credentials and then asks for a firmware check, or starts NTRIP, fails until the unit is rebooted.
- **Cause:** `wifiStationSsidSet` (WiFi.ino) is only recomputed by `wifiUpdateSettings()`, which runs at boot, from the WiFi menu and from Web Config. The `wifiNetwork_` entry in `rtkSettingsEntries` had no `afterSetCmd`, so a CLI SET left it false. `wifiStationEnabled()` then returned "SSID not available" and the station never started, with no message.
- **Fix (28b5881f, no RAM; globals unchanged):** `wifiNetwork_` now has `wifiAfterCommand` (which calls `wifiUpdateSettings()`) as its `afterSetCmd`. Developer.ino gets a matching stub for builds without WiFi.
- **Verified in part (TX2, 2026-11-30):** reproduced on the unfixed build (boot with no SSID, SET slot 0, SAVE, CHECKFIRMWARE): no WiFi activity at all, then `Firmware update failed to connect to the network within 30000 mS`. With the fix, the station scans straight away (`Scanning for WiFi...`, retries at 15 s and 30 s), the same as with the SSID known at boot. The scan found no APs at this bench on either path, so the connection itself and the second symptom (`Failed to get WiFi station IP address!` on a later restart) still need a run within range of the test AP.
- **Verified (TX2, office WiFi):** boot with no SSID, SET slot 0, SAVE, CHECKFIRMWARE: `WiFi: Station online` 12 s later and the check completed, twice in a row (the second start, after WiFi had stopped, got its IP too). Q-FW-01 and Q-NTRIPC-01 pass. The no-IP symptom didn't come back; it may have been the AP on 11-28.
- **Also seen:** when the network doesn't come up, `$SPEXE,CHECKFIRMWARE` reports `No Internet` only to a BLE client (OTA.ino). A USB CLI client gets the printed line only.
- **Not covered:** changing the credentials over the CLI while the station is already connected doesn't restart it: `wifiUpdateSettings()` only compares against the copy the WiFi menu takes. The new credentials apply on the next restart.

### F-020: too many fields in a command panics the unit

- **Seen (TX2 d99.99-Nov 20 2026, BLE):** `$SPSET,a,a,a,a,a,a,a,a,a,a,a,a` (13 fields) gave `Guru Meditation Error: Core 1 panic'ed (LoadProhibited)` and a reboot. Any client (USB, BLE, SPP) can send it.
- **Cause:** `processCommand()` split the line into `tokens[MAX_TOKENS]` (10) without checking the count.
- **Fix:** 7f745d3e (the F-012 commit) checks the count and answers `$SP,,,ERROR,Too many arguments`. It wasn't logged as a finding at the time. Builds before it, including the releases, are likely affected.
- **Note for F-003:** the TX2 rebooted cleanly after this panic (`rst:0xc (SW_CPU_RESET)`, 0.4 s), unlike the EVK hang.

### F-021: a Bluetooth disconnect kicks the USB user out of the menus

- **Seen:** ble_test.py closed its BLE connection, then entered USB command mode to read the stack watermark. The unit printed `BT client disconnected`, the USB command mode exited, and the next USB command (`SPEXE,SAVE`) got no reply.
- **Cause:** Bluetooth.ino sets `forceMenuExit = true` on any BT disconnect. That's meant for menus run over Bluetooth, but it ends USB menus and command mode too.
- **Effect:** someone in the USB menus, or a USB CLI client, is thrown out whenever a phone drops its BT link.
- **Fix (8e9c4e1f, no RAM; globals unchanged):** `bluetoothUpdate()` (Bluetooth.ino) sets `forceMenuExit` only when the menu is running over Bluetooth, which is when `btPrintEcho` is true (set when the SPP client sends the escape characters; `printEndpoint` is ALL and `readEndpoint` is BLUETOOTH then). It tests `btPrintEcho` before clearing it. The BLE command channel doesn't use the menus, so it needs no exit.
- **Verified (TX2):** with USB in command mode, a BLE connect, `$SPCMD` over BLE and a disconnect, 4 of 4 times. The unit printed `BT client disconnected` and the next USB `$SPCMD` was answered without a resend. ble_test.py 15/15, quick suite 12/12.
- **Harness:** ble_test.py still waits for `BT client disconnected` before it uses the USB menu, so it works on older firmware too.

### F-022: LIST over BLE loses data

- **Seen (TX2, Windows laptop, BLE command channel):** every LIST got 194 of the 214 announced rows, with good checksums. Comparing with the same LIST mirrored on USB: 13 rows in a row are missing (`correctionsPriority_IP (PointPerfect/MQTT)` to `enableEspNow`, about 590 bytes), and a block is missing from the middle of the `$SPCTY` JSON. The firmware printed all 214 rows on USB. The FPL passed this check on 2026-11-28; why it differs there isn't known yet.
- **Likely cause:** ESP32_BleSerial's `BleBufferedSerial::flush()` hands each packet to a 10-entry send queue with no wait, and drops the packet when the queue is full (`log_e("BLE queue full, dropping packet")`, compiled out with `DebugLevel=none`). The flush task sends one packet every 20 ms (`notifyDelay`). `commandSendResponseUnbuffered()` writes the whole ~7 KB `$SPCTY` JSON in one call, with only one `cliBlePrintDelay_ms` (50 ms) before it, which overruns the queue. `write()` also gives up silently if its mutex isn't free within 100 ms. The callers ignore the return value.
- **Effect:** an app reading the setting list over BLE gets an incomplete list and a corrupt command-type JSON, with no error.
- **Resolved:** after the F-023 fix (2ce6c568), every LIST over BLE from the same desktop got all 214 rows and the whole JSON (4 of 4). The main loop's prints had been writing into the same BLE channel at the same time, which likely made `write()` time out on its 100 ms mutex and drop whole rows.
- **Context:** phones and other laptops never showed this, and this desktop's BLE is known to be spotty. If it comes back on the desktop only, treat it as the host.
- **Earlier next steps (only if it returns):** confirm which drop it is (count the drops in `flush()`, or build once with `DebugLevel=error`). Fixes to consider: send long replies in MTU-sized pieces with a pause, or wait on the queue (`xQueueSend` with a timeout) in the library. Neither needs internal RAM.

### F-023: status output leaks into the BLE command channel

- **Seen:** during a LIST over BLE, `Batt (100%): Voltage: 8.33V ...` lines arrived on the BLE command channel, once in the middle of a reply (`$SPCTY,Batt (100%): ...`).
- **Cause:** `printEndpoint` is one global for all tasks. `commandSendAllInterfaces()` (Bluetooth command task) sets it to `PRINT_ENDPOINT_ALL` around each response write. Anything the main loop prints in that window (System.ino battery report) goes to every interface, including the BLE command channel, and USB output can go the wrong way the same way.
- **Effect:** an app parsing command replies can get unrelated text in the middle of a reply.
- **Fix (2ce6c568, no RAM; globals 8 bytes smaller):** `commandSendAllInterfaces()` writes to `commandResponseEndpoint` through the new `systemWriteToEndpoint()` and no longer touches `printEndpoint`. The LIST row count no longer switches `printEndpoint` to `PRINT_ENDPOINT_COUNT_COMMANDS` (removed), which also swallowed main-loop output during the count: `systemWriteCounts` is -1 when not counting, and responses aren't sent while counting.
- **Verified (TX2):** 2 LISTs over BLE carried no status lines. ble_test.py 15/15 twice (1108 bytes of BT stack free). Quick suite 12/12, with LIST's announced count matching.

### F-024: SET of a setting not exposed to the CLI answers OK and does nothing

- **Seen:** `$SPSET,wifiConfigOverAP,0` answered `$SPSET,wifiConfigOverAP,0,OK`, and `$SPGET,wifiConfigOverAP` still read `true`; Web Config then started its soft AP. The same happens for `debugWifiState`, `debugWebServer`, `debugNtripServerState` and the other entries with `inCommands` 0.
- **Cause:** `updateSettingWithValue()` (menuCommands.ino, the "Last catch" block) treats a name found in `rtkSettingsEntries` with `inCommands` false as known, so Web Config can send every field. It doesn't store the value on that path, and the CLI caller (`inCommands` true) gets SETTING_KNOWN and replies OK.
- **Also:** the block after it reads `rtkSettingsEntries[i]` when the lookup failed and `i` is negative (out of bounds).
- **Effect:** an app (or the test harness) believes the change was made. GET and SET disagree: GET of these settings works.
- **Fix (e86f0edd, no RAM; globals unchanged):** in the "Last catch" block, only treat the name as known when `inCommands` is false (the Web Config path). The CLI then answers `Unknown setting`, matching what LIST shows. Guard the platform check with `i >= 0`. `wifiConfigOverAP` is now on the CLI as well as Web Config (`inCommands` 1). Web Config is unaffected: it calls `updateSettingWithValue(false, ...)`, whose lookup already finds every entry, so it never reached this block for a hidden setting. The block still accepts platform-unavailable fields from Web Config.
- **Verified (TX2):** `$SPSET,debugWifiState,1` now answers `ERROR,Unknown setting`. `wifiConfigOverAP` reads, sets (`false`/`true`) and is in LIST. Quick suite with WiFi: all CLI, settings and network tests pass (Q-WEB-01 included). The fix exposed one harness SET of a hidden setting (`enablePrintRoverAccuracy` in Q-RTCM-01), now removed.
- **Harness:** Q-WEB-01 brings the WiFi station up before entering Web Config, so the page is reachable over the station without changing `wifiConfigOverAP`. Debug flags are set through the menus (`set_debug_software()`).

### F-025: WiFi station reported online with IP 0.0.0.0

- **Seen:** Postcard, Q-NTRIPS-01, office WiFi: `WiFi: Station online (<SSID>: 0.0.0.0)`. A later start printed the real address (10.10.10.176) 19 s afterwards. `wait_station_ip()` took the 0.0.0.0 line, and `socket.connect()` failed with WinError 10049, so the test reported an ERROR. On a rerun the first line had the real IP and the test passed. Logs: results/20261130_165241_Postcard_C0CDD60F78C205_d99.99-Nov_30_2026.
- **Cause:** in `RTK_WIFI::stopStart()` (WiFi.ino, "Connect to the remote AP", about line 3076), the loop waits until `WiFi.STA.localIP()` is non-zero, but never stores that address. `_staIpAddress` is set only by the `ARDUINO_EVENT_WIFI_STA_GOT_IP` handler (about line 2250), which runs on the Arduino event task and may not have run yet. Then `_staIpType` is computed from 0.0.0.0, the "Station online" line prints 0.0.0.0, and `stationIpAddress()` returns 0.0.0.0 until the event arrives.
- **Effect:** the console (and anything that reads `stationIpAddress()` straight after the station comes online, such as the display or network status) can show 0.0.0.0 briefly. The race is timing dependent.
- **Fix (8b57edb5, no RAM):** after the wait loop, store the address the loop already holds (`_staIpAddress = ipAddress;` before `_staHasIp = true;`), so `_staIpType` and the online line use the real address. The GOT_IP handler still updates it later.
- **Verified (TX2):** 6 WiFi starts in a row all printed the real address. The race was rare before the fix, so this shows no regression rather than proving the race gone; the fix is direct.
- **Harness:** `wait_station_ip()` skips a `Station online` line with 0.0.0.0 and keeps waiting, for firmware before the fix.

### F-026: a small IRAM tail stops the unit booting

- **Seen:** a test build that added about 230 bytes of IRAM (a diagnostic using `xTaskGetHandle()`, which FreeRTOS keeps in IRAM) panicked about 1 s after every reset, on the TX2 and the Postcard: `LoadProhibited` in `printf` from `tlsf_add_pool` / `multi_heap_register` / `heap_caps_init`, before the firmware runs. The same code without the extra IRAM booted.
- **Cause:** at boot the IDF turns the IRAM left after the code (`_iram_end` to 0x400A0000) into a heap. HEAD leaves 444 bytes, the failing build 212. A region larger than a `heap_t` but too small for the TLSF control structure makes `tlsf_add_pool()` print an error before the console exists, which faults. So any change that adds roughly 230-440 bytes of IRAM bricks every unit on boot, with no build error.
- **Fix (37c30817, no DRAM):** `IramTail.c` reserves `_iram_end` to the end of the IRAM-only region with `SOC_RESERVE_MEMORY_REGION`, so the tail never becomes a heap. Cost: at most the tail itself (444 bytes today), in memory that only allows 32-bit accesses.
- **Verified:** the image that boot-looped boots on both units with the fix, and passes the quick suite.

### F-028: a stale tilt detection on the Facet FP

- **Seen (FPM, no tilt module):** `Tilt sensor failed to configure after multiple attempts.` at every boot (Q-BOOT-01), `tiltState` 1 (disabled), Q-TILT-01 failed, and the unit called itself FPM-T. `settings.detectedTilt` had been saved as true, and `tiltDetect()` skips the test whenever it is set.
- **Fix (94ca31b0, no RAM):** when a sensor found by autodetection fails to start, clear `detectedTilt` and `testedTilt` so the next boot runs the autodetection again. A unit with a working sensor detects it again; one without stays quiet.
- **Verified (FPM):** boot 1 prints the failure and `Tilt autodetection will run again at the next boot`, boot 2 `Tilt sensor not detected` and the name FPM-9EDE06, boot 3 no tilt lines and `tiltState` 0.

### F-029: GET and LIST disagree on mosaic NMEA stream intervals

- **Seen (FPM, Q-CLI-03):** `streamIntervalNMEA_0` LIST `500ms`, GET `6`; `_1` LIST `1s`, GET `7`.
- **Fix (4a8e697a, no RAM):** GET returns the interval name as LIST does (the LIST code converted GET's index with `atoi()`). SET accepts the name or the index.

### F-030: the L-Band status line breaks in the middle

- **Seen (FPM, system status):** `mosaic-X5 L-Band: Offline - ` then `No Keys / Corrections Received FailedBluetooth SPP and Low Energy ...`.
- **Fix (7db8d090):** the line break moved to the end of the line.

### F-032: the mosaic-X5 survey-in completes at once

- **Seen (FPM, M-BASE-01, M-SURV-05):** `Observation Time: 1` then `Base survey complete!` straight after the survey started, whatever observationSeconds was.
- **Cause:** survey-in used the receiver's auto static mode (`spm,Static,,auto`). The PVTGeodetic mode went to 3 (fixed position) within one 500 ms report and Mode bit 6 (determining) was never seen, so the base position came from a single epoch (0.4-1 m with SBAS here), and observationSeconds and observationPositionAccuracy were ignored.
- **Fix (42fcf592, 32 bytes in the GNSS object, which is in PSRAM):** keep the receiver in rover mode (static dynamics) during the survey, average the PVTGeodetic positions in ECEF, and once the observation time and accuracy are reached set the mean with `sspc,Cartesian1` and `spm,Static,,Cartesian1`. Leaving the survey (rover, fixed base) stops the averaging.
- **Verified (FPM):** M-BASE-01 survey 102 s with observationSeconds 60; M-SURV-01 to 06 pass (abort to rover, restart, switch to fixed, a GNSS change in the middle, a reboot in the middle). Changing observationSeconds during the survey now takes effect (completed at 119 s after a change to 120 s).
- **Behavior change:** a mosaic survey-in now takes observationSeconds instead of about a second.

### F-033: the NTRIP caster's source table has no ENDSOURCETABLE

- **Seen (code, checked by M-CAST-02):** the source table body was a single STR line without the NTRIP 1.0 `ENDSOURCETABLE` terminator, which some clients wait for. The Content-Length was a hand-counted constant.
- **Fix (fc63d3e3, 128 bytes of stack while answering):** add the terminator and compute the Content-Length.
- **Verified (FPM, M-CAST-02):** the source table ends with ENDSOURCETABLE, the Content-Length matches, and the mount point sends RTCM.

### F-034: a TCP client disconnect closes the USB menu

- **Seen (FPM, M-CAST-02, then Q-TCP-02):** the harness was thrown out of command mode (`Menu: Main` printed again) whenever an NTRIP client of the unit's caster, or a plain TCP server client, disconnected. The settings restore after M-CAST-02 then timed out.
- **Cause:** `tcpServerStopClient()` set `forceMenuExit` and reset the print and read endpoints for every client. The TCP server runs while the menus wait for input (`waitingForMenuInput()`), so any disconnect ended the USB session. The same problem as F-021 for Bluetooth.
- **Fix (1337f19b, no RAM):** do that only when the client leaving is the one in TCP serial echo mode (`tcpServerRemoteClientIndex`).
- **Verified (FPM):** Q-TCP-02 (three TCP connects and disconnects while USB command mode is open) failed before the fix and passes after it; M-CAST-02 and M-TRANS-01 pass.

### F-031 (closed): suspected main loop pause after an SPP disconnect

- **Seen (FPM, M-TRANS-01):** the heap report stopped for 3-4 s after `BT client disconnected`, and the harness's `+` once went unanswered for about 9 s.
- **Not a bug:** a build that timed every `loop()` step (`DMW_l`, `DMW_w`, `DMW_n` markers, report over 300 ms) showed no slow step around 3 SPP connects and disconnects. The heap report prints only from `loop()`, so it stops while the harness has the menu open. The unanswered `+` was the main menu discarding input that arrives as it finishes printing (`clearBuffer()`), and the other command mode timeouts were F-034. `enter_cli()` now waits 150 ms after the menu and resends `+`.
- **Seen in passing:** at boot `updateLora` takes 2.4 s (the LoRa version check) and the first `stateUpdate` 1.2 s.

### F-035: `$SPEXE,EXIT` over USB leaves the unit in the main menu

- **Seen (FPM, M-FIXED-01 on the clean build):** after `$SPSET,setState,0` and `$SPEXE,EXIT` the unit stayed a base for 2 minutes. Command mode had returned to the main menu, the harness's `x` arrived while the menu was printing and was discarded (the menu calls `clearBuffer()` after printing), and the main loop, which makes the mode change and applies GNSS changes, didn't run until the menu timed out (`Unknown choice`).
- **Documentation:** says EXIT "exits the command interface" and that over USB changes are applied "when the command interface is exited". A program that sends `$SPEXE,EXIT` and stops left the unit in the menu.
- **Fix (5fcd694d, no RAM):** `$SPEXE,EXIT` received over USB also leaves the serial menu (`forceMenuExit`), and the main menu stops at once after command mode when that is set. Typing `exit` or `x` still returns to the main menu. The CLI documentation says so.
- **Verified (FPM):** Q-CLI-04 (setState then only `$SPEXE,EXIT`) failed before the fix and passes after it; Q-CLI-01 to 04, Q-SET-01/02 and Q-MODE-01/02 pass.
- **Harness:** `exit_cli()` waits for the menu to finish printing, checks the echo of its `x` and resends it, and handles both behaviors.

### F-036: fixed base coordinate formats (Web Config and base menu)

- **Seen:** `node webconfig_coordinates_test.js` (formats each coordinate in each display format and reads it back) failed 106 of 180 on the old `main.js`. Examples: 40.0901 in DDMM became `405.4060000` (minutes not padded), which Web Config then rejects as above 90 degrees; 40.00027 in DD-MM became `40--0.0162000` (minutes below 1 made negative); -0.1276 in DD MM became `0 7.6560000` (sign lost: a London longitude saved this way moves the base about 18 km).
- **Enum:** Web Config's `CoordinateTypes` had no DDDMM, so every type from 2 on was one off from `settings.h`. The firmware sends `coordinateInputType` as a number: a unit set to DD MM showed DD-MM in Web Config, and DD-MM-SS (12) showed blank boxes.
- **Effect:** with a geodetic fixed base, Save Configuration checks the coordinate boxes. When the page's own formatting failed that check, no setting could be saved.
- **Firmware:** `coordinateConvertInput()` (base menu display) also took the sign from the degrees (lost between -1 and 0), could print 60.000000 seconds, and left the menu's buffer unwritten for an unknown type. `$SPSET,coordinateInputType` accepted any number.
- **Fix (0a241468, no RAM):** both formatters round to the printed resolution before splitting, keep the sign separately and zero pad; both parsers accept the degree, minute and second symbols of the symbol formats (UTF-8 or Latin-1 degree sign); an unknown type prints as DD; SPSET limits coordinateInputType to the list. `form.h` regenerated, which also brings in the `main.js` changes of 89e192c8 that were missing from it.
- **Verified (FPM):** C-COORD-01 (every format over the CLI, four places including London and Quito), C-COORD-02 (invalid entries refused), C-COORD-03 (base menu display in all 13 formats, and typed entry including the symbol formats), C-COORD-04 (fixed base from a DD MM SS entry: the RTCM 1005 position is within 0.5 mm of the entry).

### F-037: SPSET range limits

- **Seen (FPM):** C-GNSS-01/02 found minElev 91/255 and minCN0 61/100/-1 accepted; a probe of every `getNewSetting()` limit found the rest. The receiver code clamps elevation and C/N0, so the setting and the receiver then disagree. A negative surveyInStartingAccuracy can never be met; espnowPeerCount above 5 makes the menus read past `espnowPeers`.
- **Fix (cea27584, no RAM: the table is const, in flash):** `commandSettingRanges[]` lists the menu limits and `commandValidateValue()` checks it before the type checks.
- **Verified (FPM):** C-RANGE-01 checks both limits and one step outside each.

### F-038 to F-040: ESP-NOW

- **F-038 (8d23d2c7, no RAM):** `espnowPeerCount %= ESPNOW_MAX_PEERS` after a pairing: the fifth radio set the count to 0, dropping every paired radio. `espNowStart()` looped over all five slots, adding the empty ones as a 00:00:00:00:00:00 peer (each RTCM packet then also went to an address that never acknowledges) and any radio left past the count. Now a full list refuses the pairing with a message, and only the first espnowPeerCount slots are added. R-ESPNOW-01: only the paired radio is added at boot. R-ESPNOW-02: with five paired, a sixth is refused and the five are kept.
- **F-039 (10bc3f77):** SPGET printed peers with `%X`; now `%02X` like LIST and Web Config.
- **F-040 (ce12f40f, no RAM):** `changeState()` cancels pairing on any state change except the pairing states, meant for the user moving to another mode. Rover fix changes are state changes, so in R-ESPNOW-03 the unit's ROVER_CONFIG_WAIT -> NO_FIX -> FIX right after `$SPEXE,PAIR` cancelled it with nothing printed. Now only a change to another mode (rover, base, Web Config, NTP or any other state) cancels. R-ESPNOW-03: pairing runs, broadcasts 27 times and times out at 30.2 s through the same state changes.

### F-041: `$SPSET,enableLora` and the GNSS configuration

- The Radio menu reconfigures NMEA, other messages and the corrections input when LoRa is toggled; the setting had no afterSetCmd, so the CLI did not. `gnssCmdUpdateLora()` now does the same (d7c721b2, no RAM).
- **Verified (FPM):** R-LORA-01 reads the mosaic's COM2 NMEA streams over its USB port: Stream3/4 carry NMEA with LoRa off and enableNmeaOnRadio on, and are `none` after `$SPSET,enableLora,1`. R-LORA-02: the radio is configured to transmit in fixed base and to receive back in rover.

### F-042: firmware check replies

- See the table. Fix 28ca48d9 (no RAM). U-FW-01 points csvUrl at a local server that answers 404: the reply is now `$SPEXE,CHECKFIRMWARE,ERROR,No Server`.

### F-044 to F-046: found reading the code

- **F-044:** `LORA_VERSION(major, minor, patch)` now packs two decimal digits each for minor and patch (3.0.1 is 30001), and `loraGetVersion()` unpacks the same way. The 3.0.0 and 3.0.1 feature checks use the macro. No RAM.
- **F-045:** the key needs developer options, as the menu shows. No RAM.
- **F-046:** the `bin` extension check is skipped for names shorter than the extension. Reading `fname[-1]` or `fname[-2]` stays inside the stack frame, so it never crashed, but a two-character name ending in the byte before the buffer could in principle match. No RAM.

### F-043: a failed ESP32 OTA update blocks the next one

- **Seen (FPM, update suite against a local server):** one update stalled at 6% (`ERROR: Timed out waiting for data`, 15 s without data). The next `$SPEXE,UPDATEFIRMWARE` printed `SOC (ESP32) failed to enter bootloader mode.` at once.
- **Cause:** `otaEsp32StreamFirmware()` never called `Update.abort()` on a failure after `Update.begin()`, and `Update.begin()` refuses while an update is running.
- **Fix (c4ed7faa, no RAM):** abort the update when the stream fails.
- **Verified (FPM):** U-FW-03 offers an image with a wrong CRC and asks for the update twice in one boot: both attempts start, find the CRC mismatch at the end of the image and are refused, with no reboot. U-FW-04 then installs the image (3.4 MB over WiFi in about 90 s) and the unit restarts on it with its settings.
- **Not explained:** the stall at 6% happened once in five downloads. Watch for it.
- **Behavior to know:** after `$SPEXE,CHECKFIRMWARE`, `UPDATEFIRMWARE` uses the image the check found and does not read the firmware list again.
