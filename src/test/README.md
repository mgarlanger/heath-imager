# Tests

Hardware-free tests for the imager libraries. No FC5025, libusb, GTK or disk
is needed. The tests link `h17disk.a` and only the decode objects of
`fc5025lib.a`.

```sh
make -C src/test check                                    # unit tests (~1 s)
make -C src/test check SAMPLES=/path/to/disks             # + 12 sample images (~4 s)
make -C src/test check SAMPLES=/path/to/disks SAMPLE_LIMIT=0   # every image (~2 min for 599)
make -C src/test check TESTS=sector_                      # only tests whose name contains "sector_"
output/h17_tests --list                                   # list tests
output/h17_tests -v samples_replay                        # verbose: per-image progress and known differences
```

On Linux, build with `make OS=Linux`, the same as the libraries.

## What is tested

| File | Covers |
|---|---|
| `test_disk_util.cpp` | checksum, bit reversal, `shiftByte` |
| `test_decode.cpp` | FM decoding: round trip, every byte value, mid-cell (odd phase) start, no-signal input |
| `test_sector_decode.cpp` | the full sector pipeline (`decodeHeathHardSector`: FM decode, sync alignment, header and data checks) on synthetic sectors at every bit offset, plus each error code |
| `test_h17disk_format.cpp` | writes an image with the same call sequence as `heathimager.cpp`, including retries and a read error, then checks load, raw replay, double-sided raw placement, H8D export, save/reload and no-overwrite |
| `test_samples.cpp` | regression tests against real captured images (see below) |

## Sample-image tests

Every h17disk image keeps the raw FC5025 data for each read attempt of each
sector, plus the processed sector stored from the last attempt. So a captured
disk can be replayed through the current decode code without the hardware.

`H17_SAMPLES` (or `SAMPLES=` on `make`) names a directory that is searched
recursively for `*.h17disk`. For each image the tests:

- **`samples_replay_matches_capture`** re-decode the last raw read of every
  sector and compare the bytes and error code with what the imager stored.
  This is the main guard for the decode path (`decode.cpp`, `disk_util.cpp`,
  `heath_hs_decode.cpp`).
- **`samples_h8d_matches_stored`** export H8D and compare it with the sibling
  `.h8d`.
- **`samples_h17raw_matches_stored`** export h17raw and compare it with the
  sibling `.h17raw`.
- **`samples_extract_matches_stored`** run the `h17d_extract_files` steps
  (HDOS and/or CP/M) and compare the result with the sibling extracted
  directory.
- **`samples_resave_is_identical`** load and save the image, and check that the
  result is byte-identical.

Sample files are never opened in place. Each image and its siblings are copied
into a fresh temp directory, and every read and write uses the copy. The temp
directory is removed afterwards; set `H17_KEEP_TEMP=1` to keep it. Each image
is checked in a forked child process, so if the library crashes on a damaged
image, that image is reported as a failure and the run continues. A check that
runs longer than `H17_SAMPLE_TIMEOUT` seconds (`SAMPLE_TIMEOUT=` on `make`,
default 30, `0` = no limit) is killed and always fails, even for an image
listed in the known differences, since it is almost certainly a hang.

By default 12 images, evenly spaced through the sorted list, are used
(`H17_SAMPLE_LIMIT`, `0` = all).

### Known differences

The stored `.h8d`, `.h17raw` and extracted files were produced by the code as
it was at capture time, and some have since changed for good reasons.
`sample_known_differences.txt` lists each such image per test, with a maximum
mismatch count and the reason. An image fails if it is not listed and has any
mismatch, or if it has more mismatches than its listed count. Run with `-v` to
see allowed differences, and to see listed images that now match and can be
removed from the list.

When a change legitimately alters output for the whole collection, run the
full set, check the new differences, and update the file. Don't just raise
the counts.

## Writing tests

```cpp
#include "test_framework.h"
#include "test_util.h"

TEST(my_new_test)
{
    test::SyntheticSector s;           // build a sector, then encodeRawSector(s)
    CHECK(cond);                       // record a failure and continue
    CHECK_EQ(actual, expected);        // shows both values
    REQUIRE(ptr != nullptr);           // record a failure and stop this test
    SKIP("reason");                    // mark the test as skipped
}
```

Add new files to `SRCS` in the Makefile. Use `test::TempDir` for any file
output, and `test::copyToTemp()` before opening a sample.
