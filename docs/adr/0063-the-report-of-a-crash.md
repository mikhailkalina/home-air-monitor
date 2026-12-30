# 63. The report of a crash, from the flash to the card

Date: 2026-12-30

## Status

Accepted, phase 6, its eighth step (`docs/phase-6-ui.md`). Verified on the host, and on the board that day: crashes and hangs,
all provoked, with the card in and out, on USB and on a battery, each left a file that decodes to its task and its line
(`docs/hardware/board_log.md`, "The report of a crash"). Not seen there: a board without the partition. It fills the partition that
ADR 0062 made room for, and takes back what ADR 0045 says of the panic's words.

## Context

Requirements 16, "Phase 5", asks for crash diagnostics. After a panic the card's log had the reason of the reset and, after
a hang, which part stood still (ADR 0045). What the panic handler prints, the address and the calls that led there, reached
only a terminal that happened to be attached. A device that crashes once a week on a shelf said nothing of where.

## Decision

**ESP-IDF's core dump, into the partition `coredump`, as an ELF with a CRC-32.** Its panic handler writes the stack and the
registers of every task before it restarts, after the watchdog's panic as after any other. No code of this project runs in
that handler.

**The next boot with a card copies the dump to a file, says so in the log, and only then clears it.** Without a card it stays,
through restarts and deep sleeps, until a card comes or a later crash writes over it.

    crash/2026-12-30_elf306ea1093.bin      the local day of the copy, and the build that crashed
    crash/2026-12-30_elf306ea1093_2.bin    its next one that day
    crash/undated-0001_elf306ea1093.bin    copied without a wall clock

The file is the dump byte for byte. The log has in words what can be had without decoding it: the task, the build, the panic's
reason or else the exception and its address, and the calls, which `addr2line` turns into lines of the source.

**Two tasks have a part in it, and neither has the other's.**

- *The card's task copies*, at each mount, for only it may wait for the card (ADR 0024). It maps the partition into the
  address space and does not read it through the driver: a read stops both cores, and the boot's first refresh of the panel
  runs just then. ESP-IDF's summary maps the same partition for itself, and complains if it is mapped already, so the two take
  turns.
- *The event loop's task clears*, in the composition's work between two redraws. An erasure stops both cores for some tens of
  milliseconds, and flash written while the panel is driven spoils the picture; only the task that draws knows that it does not.
  The card's task wakes it for that.

**Clearing erases one sector, not the megabyte.** The first holds the dump's length, without which there is no dump. ESP-IDF
erases what it needs when it writes the next. `esp_core_dump_image_erase()` would erase 256 sectors, and stop the device for
seconds.

**The latest crash is the one kept.** ESP-IDF can be told to keep the first instead, but looks at the whole partition
to say that it is free, which one cleared sector does not make it. Without a card there is one report, the last.

**An update on the card comes first** (ADR 0037). It may be what cures the crash, and is not to wait for anything the crash left.
The report outlives the update's restart, and the new firmware copies it. So the name has the build that crashed, which is in the
dump, and not the one that copies it.

**Five reports of one build in one day** (`CRASH_REPORT_A_DAY`, a CHOICE). A firmware that crashes at every boot would fill the
card. The sixth is told of in the log and stays in the flash.

**A dump that is not whole is no report.** A loss of power in the middle of the panic leaves one, and so does whatever lay in the
flash before the partition was. Its length and its CRC say so; it is logged, cleared and not copied. Half a file is
removed from the card again, and the dump stays.

**A board without the partition runs as before.** An update from the card brings no table (ADR 0062). The log says once a boot
that there are no crash reports and what brings them.

**What is decided is in `crash_report.c`, without ESP-IDF**, and tested on the host. `crash_dump.c` beside it maps the partition,
reads ESP-IDF's summary and erases the sector. There is no port: nothing on a PC writes such a dump.

### A dump is secret

**It holds the stacks of all tasks, and with them whatever lay there: the Wi-Fi's password and the broker's can be in one.** The
seven made on the first day had neither, which says nothing of the next. So neither a dump, nor a file from `crash/`, nor what was
decoded from either is committed, attached to an issue or a pull request, or sent to anybody. `.gitignore` has `*.bin`, `*.elf` and `out/`; that is a help and no guard. The same holds for the ELF of a build
with credentials, which has them in plain text (none has since ADR 0065; the dump may, as before). What may be shown is the few lines of a decoded call stack, once somebody has
read them.

### Decoding one

Only the ELF of the very build that crashed decodes a dump. Its SHA-256 begins with the nine digits in the file's name and in
the crash's line in the log; ESP-IDF prints the running image's on the console at each boot (`ELF file SHA256`):

    sha256sum apps/firmware_esp32/build*/home_air_monitor.elf | grep 306ea1093
    . $HOME/esp/esp-idf/export.sh
    esp-coredump --chip esp32s3 info_corefile -t raw -c <the file> <that ELF>

**A rebuild writes over the ELF**, and the same source builds another one: the version and the date are in it, and until ADR 0065 the credentials. So
whoever flashes a build that is to run for longer than a session keeps its ELF, in the gitignored
`out/elf/<first nine digits>.elf`. Without it the log's addresses mean nothing either.

### Not taken

- **The whole DRAM in the dump** (`CONFIG_ESP_COREDUMP_CAPTURE_DRAM`): the heap and every static besides the stacks. It would
  tell more, and hold every secret for certain.
- **The dump over the console** (`..._TO_UART`): there is a console only with a PC on it, where the panic's text is as well.
- **A message to Home Assistant or a sign on the screen.** The device goes on; who wants to know looks at the log.
- **ESP-IDF's check at each boot** (`CONFIG_ESP_COREDUMP_CHECK_BOOT`): it reads the dump through once a boot, and on a battery each
  wake is one, while a report without a card waits.
- **The dump's own lines in the panic's text** (`CONFIG_ESP_COREDUMP_LOGS`): some 5 KB of internal RAM, which is the scarce one.

## Consequences

- **4 KB of internal RAM less**, the scarce one: 4,164 bytes of it static, among them the 1.8 KB of stack that the dump is written
  on and the interrupts' two stacks, which ESP-IDF makes larger for it. With a session at the broker 27.5 KB are free where
  31.3 were, and 23.3 at the least where it was 27.8. The image is 12 KB larger.
- From a crash to the bootloader it takes 0.36 s, where a plain restart takes 0.12: the panic's text and a dump of 30 KB. The
  switched rail and the panel stay as the crash left them for that time.
- At the next boot the copy takes 0.1 s of the card's task and the clearing 18 to 35 ms of everybody.
- A brownout, a power cut and the button RST leave no dump, for no panic handler runs. Nor does a panic within the dump itself.
- After the watchdog's restart the dump's "crashed task" is the one that the watchdog's interrupt happened to stop, as a rule an idle
  one. Which part stood still is what `hang_watch` logs, and where it stood is in that task's own stack: the event loop's is
  `hac_pump`.
- On a battery the restart after a crash is a whole boot, not a lean wake, so it mounts the card and copies. The board stays
  awake between the copy and the clearing. A report left for want of a card waits for the next whole boot with one: wakes by the
  timer do not look.
- The console has `crash`, beside `hang`, to try it all.
- The slideshow, the photo frame and the bench images share `sdkconfig.defaults` and so leave a dump as well. The bench
  images copy it as the firmware does; of the others nothing does, and the firmware flashed after them finds it.
- **An existing `sdkconfig` does not take the new defaults** (`CLAUDE.md`): `crash_dump.c` refuses to build with one, and the
  file is made anew.
- **Tests**: `test_crash_report` over a flash and a card in memory, the card full or gone at any byte; `test_card_writer` for when
  the card's task looks, `test_event_loop` for the clearing's wake. `crash_dump.c` is tried on the board alone.
