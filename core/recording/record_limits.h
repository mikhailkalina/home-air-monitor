// SPDX-License-Identifier: Apache-2.0
//
// The recordings' and the debug log's numbers, together
// (docs/adr/0024-sd-card-recordings-and-debug-log.md). All choices; what they
// cost was measured on the board (docs/hardware/board_log.md, "The microSD
// card on the board").

#ifndef HAC_CORE_RECORDING_RECORD_LIMITS_H
#define HAC_CORE_RECORDING_RECORD_LIMITS_H

// The directories on the medium, and the files' extensions.
#define RECORD_DATA_DIR "data"
#define RECORD_LOG_DIR "log"
#define RECORD_DATA_EXT ".csv"
#define RECORD_LOG_EXT ".log"

// CHOICE: how long rows wait in RAM before they are put on the medium with
// a flush (fsync) -- what a power cut can cost at most. Shorter costs more
// card writes (each flush rewrites a data sector, a FAT sector and a directory
// sector), longer loses more. Ten seconds is two SCD41 rows, and one of
// BSEC's now and then. A flush took 0.4 s at the longest in two months, on the card's
// own task; a write costs 3 mC with the card warm, 11 from cold. The wear is
// not measured.
#define RECORD_FLUSH_INTERVAL_MS 10000u

// The same for the debug log, which has the same trade.
#define RECORD_LOG_FLUSH_INTERVAL_MS 10000u

// CHOICE: the most the recordings may hold on the medium before the oldest
// day is removed. A day is 0.9 MB, nearly all of it the SCD41's rows at 5 s,
// so 1 GiB is about three years; without BSEC, whose rows are 300 s apart, the
// BME68x's at 5 s about double it.
#define RECORD_DATA_DIR_CAP_BYTES (1024ull * 1024ull * 1024ull)

// CHOICE: the same for the debug log: 0.4 to 1.3 MB a day, 0.7 on average, so
// about two years. Together with the recordings, 1.5 GiB: room on a 2 GB card,
// a small share of a common 16 or 32 GB one.
#define RECORD_LOG_DIR_CAP_BYTES (512ull * 1024ull * 1024ull)

// CHOICE: how long a recorder that met a full or failing medium waits before
// it opens a file again. Opening creates a file, so retrying on every row
// would litter the card with empty ones; a minute bounds that to a few an
// hour while the condition lasts, and a medium that recovers is used again
// within a minute.
#define RECORD_RETRY_MS 60000u

#endif  // HAC_CORE_RECORDING_RECORD_LIMITS_H
