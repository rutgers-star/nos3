# busOBC to PayOBC bench tools

For the payload link on the bench: the busOBC (NanoCom SDR MK3) on J14, RS-422 to the PayOBC (Raspberry Pi with the Zihatec RS422 HAT, running PiDaemon). The full guide, with wiring and troubleshooting, is the team vault note "Bench guide - busOBC to payOBC link".

| Directory | Runs on | What |
| --- | --- | --- |
| `pi/` | the machine with the SDR's FTDI cable on J1 | `sdr` (shared console), `sdr-deploy` (copy a package over the console), `uart-stats` and `uart-watch` (Pi link UART), `console-relay` |
| `sdr/` | the SDR | `bench.sh`: `status`, `cfs_start`, `cfs_stop`, `mon`, `hk`, `mgr_hk`, `pingpi`, `picmd`, `events` |
| `laptop/` | the laptop running OpenC3 | `sdr-link` (tunnel from OpenC3 to cFS over J1, plus a link monitor), `sdr-link-check` (bench rehearsal), `link-fault` (bad frames from the Pi), `sdr-link-via-pi` (cable on the Pi instead) |
| `openc3/` | the laptop | `install.sh` loads the `openc3-cosmos-star-bench` plugin: targets BUSOBC, PAYOBC, GROUND and four screens |

## Demo from OpenC3

With the FTDI cable on the laptop, the SDR booted and `daemond` running on the Pi:

```sh
make fsw-mk3 MK3_PROFILE=link
make fsw-mk3-package MK3_PROFILE=link
scripts/mk3/bench/pi/sdr-deploy dist/mk3/spicesat-mk3-link-localq-<commit>-<time>.tar.gz
scripts/mk3/bench/pi/sdr-deploy scripts/mk3/bench/sdr/bench.sh
scripts/mk3/bench/openc3/install.sh
scripts/mk3/bench/laptop/sdr-link         # leave it running
scripts/mk3/bench/laptop/sdr-link-check   # in a second terminal, alone: want "Failed checks: 0"
```

Then OpenC3 at http://localhost:2900, Telemetry Viewer, screen PAYOBC LINK.

The `link` profile starts MGR. Use **Refresh MGR housekeeping** on BUSOBC HEALTH or send `BUSOBC MGR_REQ_HK` in Command Sender. Each request writes `cpu1/cf/mgr.bin` in the extracted release. The rehearsal requests MGR housekeeping and sends a NOOP. The operator sends `BUSOBC MGR_EXIT_SAFE` manually when the mode test calls for it.

In the Rev E candidate, MGR keeps J14 closed in Safe and Idle. `sdr-link-check` requires an already-authorized Experiment, which is called `SCIENCE` on the wire, and exits without sending payload commands otherwise. The flight mapping is incomplete, so the MK3 candidate rejects Experiment. Use the NOS3 integration test to exercise the unchanged payload packet protocol in the modeled Experiment. For the OBC Safe-latch demo and reset plan, see [Rev E bench verification](../../../docs/MK3_REV_E_FSW_BENCH.md).

The plugin, `bench.sh`, `sbtool`, and `sdr-link` use the ICD RevB packet layouts with the D7 counters: each command to the Pi carries a command counter that the Pi echoes in its reply, the Pi numbers its attitude requests, and bulk acknowledgements carry the chunks received. The Pi needs PiDaemon with the same layouts (rutgers-star/PiDaemon PR #1 or later). An older `daemond` reads the counter as part of the argument, so `sdr-link-check` reports experiment ID 0, and its replies carry no counter.

Limits worth stating in a review: there is no radio in this path (J1 stands in for the ground link); the link monitor (`LINK_STATE`, `UNANSWERED`) runs on the laptop, because the flight software has no payload link watchdog yet; the Pi's payload application is a stand-in, so its temperature, storage, attitude requests and bulk data are placeholders or test patterns.

## Check onboard MGR housekeeping storage

After starting cFS from a writable `link` release under `/data`, run this from
that release's `cpu1` directory:

```sh
../bin/sbtool cmd 0x18F9 0
sleep 1
wc -c cf/hk-*.ds
../bin/sbtool cmd 0x18F9 0
sleep 1
wc -c cf/hk-*.ds
```

On a fresh release, the first request creates a DS file and the second grows
it by one MGR housekeeping packet. DS starts with cFS and receives the
published packets without SCH or a TO_LAB telemetry connection. EPS
housekeeping is outside this profile.
