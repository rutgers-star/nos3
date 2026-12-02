# MK3 hardware watchdog discovery and cFS progress probe

FSW-8 and FSW-9 remain open. Confirm the reset path, timeout and maintenance disarm before approving the supervised candidate. The same hardware run verifies reset and automatic Safe startup. [Rev E RVM](https://docs.google.com/spreadsheets/d/1paqaMUJ77agVSauEICsr32fSxNOsj9gEF4DwlThXcM0/edit?gid=1294587388&range=A129:H130) · [C&DH-FSW verification plan](https://docs.google.com/spreadsheets/d/1rCFQ4XCJsU5cspdpFYkFFPPmXmgvwLAuUGnhMFK4wvk/edit?gid=966785229) · [SDD](https://drive.google.com/file/d/15Y9JTZqXK5Ew4W_8GkqTfcf3-QKKEr0l/view)

## Local GomSpace BSP findings

| Evidence under `/home/swcaskey/nanocom-sdr-sdk` | Finding |
| --- | --- |
| `build/tmp/deploy/images/nanomind-z7030-nv3/devicetree/nanomind-z7000-nv3.dtb` | `watchdog0` points to `/amba/watchdog@f8005000`, compatible with `cdns,wdt-r1p2`, with `timeout-sec = <10>` and an interrupt. This DTB lacks `reset-on-timeout`. |
| `meta-gomspace/meta-nanomind-bsp/recipes-bsp/device-tree/device-tree.bbappend` and `files/nanomind-z7000-nv3.dts` | The machine-specific recipe selects the NV3 DTS. It inherits `watchdog0` from the kernel's `zynq-7000.dtsi`. The [NV3-only candidate patch](../scripts/mk3/watchdog/bsp/0001-nv3-dtb-request-watchdog-reset.patch) applies in a dry run against the local SDK. Approval, build, and board boot of the candidate DTB are pending. |
| `build/tmp/work-shared/nanomind-z7030-nv3/kernel-source/drivers/watchdog/cadence_wdt.c` | The driver enables `RSTEN` when `reset-on-timeout` is present. With the local DTB it enables `IRQEN`; the interrupt handler logs `Watchdog timed out. Internal reset not enabled`. The Linux interface advertises timeout setting, keepalives and magic close. The hardware reload value is quantized from the clock/prescaler. The driver supplies no time-left or reset-cause callback. |
| `build/tmp/work-shared/nanomind-z7030-nv3/kernel-build-artifacts/.config` | Cadence watchdog and watchdog core are built in, including kernel handling of a boot-enabled watchdog. Watchdog sysfs attributes and kernel-default `nowayout` are disabled in this config. Use the live outputs to assess what the running board exposes and who owns it. |
| `meta-gomspace/meta-nanomind-bsp/recipes-bsp/device-tree/files/nanomind-z7000-nv2.dtsi` and the BSP `fm33256b` driver | The NV2 description declares a Cypress FM33256B. The built Linux MFD driver provides RTC and FRAM children. Check the live NV3 RTC and its driver via sysfs. The BSP sources reviewed do not establish an external watchdog interface or external reset routing. |
| Local payload root filesystem `/etc/systemd/system.conf` and `meta-gomspace/meta-nanomind-distro/recipes-application/libgsutil/libgsutil.inc` | The image's config template leaves `RuntimeWatchdogSec` commented out. The vendor library can compile systemd service-watchdog support. Inspect live settings, services and open file descriptors for actual Linux ownership. |

The stock [pc-linux cFS PSP watchdog hooks](../fsw/psp/fsw/pc-linux/src/cfe_psp_watchdog.c) do not control hardware. The bench Pi link watchdog supervises communications across J14. The Cadence 10-second DT setting and the SDD 10-second design value are inputs to confirm on the live board. Measure elapsed intervals with a monotonic clock and record the result for Rev E. Investigate RTC wall time separately.

The P60 PDU-200 has separate ground, bus and CSP ping watchdogs. The CSP ping watchdog can cycle a configured output after missed replies. To evaluate that external option, confirm the installed PDU firmware and watchdog configuration, the as-built busOBC output and ownership of the ping responder. A responder that continues answering while cFS is hung cannot provide FSW-8 evidence. [GomSpace NanoPower P60 PDU-200 manual, §§4.6–4.8](https://gomspace.com/wp-content/uploads/2025/09/Manual-NanoPower-P60-PDU-200.pdf)

## Observations from the physical MK3

The read-only J2 session showed kernel `4.14.0-adi` on ARMv7, two Linux device nodes (`/dev/watchdog` and `/dev/watchdog0`), and `watchdog0` bound to `cdns-wdt`. The live node also lacked `reset-on-timeout`. The kernel reported a 10-second driver timeout at initialization. No watchdog sysfs attributes or userspace watchdog descriptors appeared in the supplied snapshot. systemd reported `RuntimeWatchdogUSec=0` and `RebootWatchdogUSec=1min`. No cFS startup unit appeared in the filtered unit list, and the generated `data.mount` was active. The RTC node was absent and the kernel reported `hctosys: unable to open rtc device (rtc0)`. The evidence establishes driver binding and the boot timeout setting. Effective expiry, ownership at arming time, RTC provisioning, and a physical reset route remain open.

The December 1 follow-up matched the complete live watchdog node to `/boot/devicetree/nanomind-z7000-nv3.dtb`, verified the extracted `71919f65` package checksums, and observed the saved 37-byte `SAFE` snapshot under a new Linux boot ID. The boot cause remains unknown. The current boot had neither a running cFS instance nor an installed cFS unit. The local downstream driver confirms that the missing DT property selects an IRQ with internal reset disabled.

The subsequent OBC handoff reports two failed non-arming preflights, one with missing approval and one with the approval fixture and stock DTB. It also reports canonical `SAFE` startup from saved `IDLE` during an unarmed cFS restart on the same Linux boot. This provides first-mode software evidence. Hardware reset, automatic startup, and actual Safe output evidence are still required for FSW-8 and FSW-9.

The review DTB was compiled from the NV3 leaf DTS and kernel includes with the recorded Yocto device-tree compiler arguments. Before applying the review patch in scratch, the rebuilt stock output matched the deployed SDK DTB byte for byte. Removing `reset-on-timeout` from a copy of the candidate made its sorted decoded DTS identical to the stock DTS. The candidate retains the 10-second setting. The stock SHA-256 is `f898f323ecd7eac50e3d1cef52c18685e34196de60036684df7234ef65f7f91c`. The review candidate SHA-256 is `6d283827f0921fc679fbce93f06953b64ee8739a991429e30f3c7119585f204f`. Confirm the candidate's supported boot and rollback path over J1 before any hardware activation.

The deployed kernel exposes no trusted current boot cause. Its reset-code option is disabled and would export a software value for a future reboot. Zynq `REBOOT_STATUS` reason bits can persist across non-power-on resets. A raw watchdog bit needs a trusted capture/clear policy or independent corroboration before it can attribute this boot. [AMD reset reason](https://docs.amd.com/r/en-US/ug585-zynq-7000-SoC-TRM/Reset-Reason?contentId=jhZEcnAsB6gmWDSq~fjWkw)

## Read-only board discovery

On the OBC shell reached by J2 SSH, run the block below and capture the complete output. The commands inspect device-node metadata, kernel properties and descriptor links with no watchdog or RTC character-device access.

```sh
uname -a
cat /proc/1/comm /proc/sys/kernel/random/boot_id
ls -l /dev/watchdog* /dev/rtc* 2>/dev/null
for d in /sys/class/watchdog/watchdog* /sys/class/rtc/rtc*; do
  [ -e "$d" ] || continue
  echo "--- $d"; readlink -f "$d/device/driver"
  for n in identity state status bootstatus timeout min_timeout max_timeout nowayout name hctosys; do
    [ -r "$d/$n" ] && { printf '%s=' "$n"; cat "$d/$n"; }
  done
done
a=/proc/device-tree/aliases/watchdog0
if [ -r "$a" ]; then
  d=/proc/device-tree$(tr -d '\000' < "$a")
  echo "--- $d"
  [ ! -r "$d/compatible" ] || tr '\000' '\n' < "$d/compatible"
  [ ! -r "$d/timeout-sec" ] || { printf 'timeout-sec (big-endian bytes) '; od -An -tu1 "$d/timeout-sec"; }
  if [ -e "$d/reset-on-timeout" ]; then echo reset-on-timeout=present; else echo reset-on-timeout=absent; fi
fi
echo '--- open watchdog descriptors'
for f in /proc/[0-9]*/fd/*; do
  case "$(readlink "$f" 2>/dev/null)" in
    *watchdog*) p=${f%/fd/*}; printf '%s ' "$f"; cat "$p/comm" 2>/dev/null ;;
  esac
done
echo '--- watchdog and cFS services'
if command -v systemctl >/dev/null 2>&1; then
  systemctl show -p RuntimeWatchdogUSec -p RebootWatchdogUSec -p ShutdownWatchdogUSec
  systemctl list-unit-files --no-pager | grep -Ei 'watchdog|cfs|spice|rc-local' || true
fi
echo '--- kernel and prior boot reset/RTC logs'
dmesg | grep -Ei 'watchdog|wdt|rtc|reset.cause|reboot' || true
if command -v journalctl >/dev/null 2>&1; then
  journalctl -k -b -1 --no-pager 2>&1 | grep -Ei 'watchdog|wdt|rtc|reset.cause|reboot|journal|boot' || true
fi
```

If the live configuration also lacks `reset-on-timeout`, get GomSpace's supported reset-capable watchdog/boot configuration for this board revision and the corresponding reset-route evidence. If it is present, confirm which system reset it drives, what remains powered, and which owner will arm and service it. Record constraints on program exit, timeout changes, shutdown and disarming. Obtain an as-run J1 serial log and a changed kernel boot ID with no manual restart for the FSW-8 hardware proof. Record reset cause when exposed by the vendor bootloader, kernel or platform telemetry.

## Optional cFS progress probe for Linux development

The `link` package includes `mk3_progress.so` and leaves the app unloaded by default. The new probe requires advancing ES housekeeping and a matching MGR challenge processed after successful mode-control work. The MGR challenge performs no persistent housekeeping writes. The probe reports the ES, Software Bus and MGR paths. Physical subsystem readbacks and any independently critical payload path require separate proof before mission use.

On a disposable Linux or QEMU development release, verify `SHA256SUMS`, then add this line before the first `!` in the copy's `cpu1/cf/cfe_es_startup.scr`:

```text
CFE_APP, mk3_progress, MK3_ProgressMain, MK3_PROGRESS, 88, 32768, 0x0, 0;
```

From that copy's `cpu1` directory, run a receiver and launch cFS with the same private socket path. The image needs Python 3 with its `socket` module for this receiver example.

```sh
export MK3_PROGRESS_SOCKET=$(mktemp -d /tmp/mk3-progress.XXXXXX)/report.sock
python3 -u - <<'PY' &
import os
import socket

with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as listener:
    listener.bind(os.environ['MK3_PROGRESS_SOCKET'])
    while True:
        print(listener.recv(128).decode('ascii').rstrip())
PY
./core-cpu1
```

The fields are `mk3-progress-v1`, monotonic milliseconds, cFE ES HK sequence and MGR acknowledgment sequence. On a disposable virtual run only, suspending the cFS process with `SIGSTOP` stops new reports. Continuing it resumes them after both apps respond. The host progress regression is `bash scripts/mk3/test_progress.sh`.

## Supervised watchdog profile

The `watchdog` profile starts the probe and selects canonical `SAFE` on every MGR startup, independent of reset cause or a saved non-Safe mode. The package includes `bin/mk3-flight-supervisor` and `boot/spicesat-cfs-watchdog.service`. The separate `link` profile supports the existing bench workflow. The watchdog candidate's mode telemetry reports software policy and dispatch fields. Actual Safe output states still need independent readback.

After bench-owner review of reset scope and J1 recovery, the service uses a root-owned approval file with no group/other permissions at `/etc/spicesat/mk3-watchdog.approved`. Its two lines identify `mk3-cadence-reset-v1` and `timeout_sec=<approved DT value>`. It is provisioned separately. The supervisor's `--check` path does metadata-only validation of the running reset-enabled Cadence instance, the timeout settings and the device pairing. The observed stock DTB fails this check.

The supervisor gives cFS up to 20 seconds before arming. This accommodates MGR's startup synchronization and requires fresh, authenticated ES/MGR progress from the direct child. If startup times out or the child exits, the unit fails before the watchdog is opened. A hardware reset during pre-arm startup would require a separate, approved startup policy. The service's active state precedes hardware arming. For the hardware test, record the explicit `armed` log and the first runtime keepalives.

After arming, each keepalive consumes a new, advancing report. The pre-arm report and queued pre-arm reports cannot count. At the approved 10-second setting, the runtime progress deadline remains 9 seconds. On child failure or lost progress the supervisor withholds feeds and retains the descriptor. The maintenance signal requests an explicit driver disarm before stopping cFS. The service uses no automatic process restart. The supervisor regression is `bash scripts/mk3/watchdog/test_supervisor.sh`.
