# Rev E FSW-1, FSW-2, FSW-8 and FSW-9 bench plan

The verification-plan records still need the reviewed as-run evidence. The live RVM lists FSW-2 as Compliant. See the [pre-FlatSat verification record](MK3_PRESAT_VERIFICATION.md) for status and remaining evidence. Use J2 USB Ethernet for SSH and transfer, J1 for an independent serial log and recovery console, and J14 for the Pi RS-422 link. Preserve the known-good vendor image and DTB.

## FSW-1 full FlatSat DitL

The September OBC state-transition procedure uses an older four-mode definition. Rev E keeps Idle, Experiment and Safe as spacecraft modes. Detumble is an ADCS state. A fresh bench release reports `SAFE_REBOOT`, and the watchdog profile boots in `SAFE`. Start the Idle steps after the operator sends `EXIT_SAFE`. Record that command and the initial telemetry rather than expecting a reboot to clear the latch. [OBC state-transition procedure](https://docs.google.com/document/d/1VKWj02Hm9AdKwSV38pVui1sely1-zP6RWFyFUFNgQ2Q/edit?tab=t.0#heading=h.8k31x1gndp7s) · [MDD §§3.4–3.8](https://drive.google.com/file/d/12v19bOyLw0DtmBu6zTUR3sWlGHmZSIkj/view)

### Rehearse transitions in NOS3

Use the NOS3 OpenC3 `MGR_DEBUG` or `MGR_RADIO` command target. `MGR_SET_MODE_CC` takes `SPACECRAFT_MODE`, and `MGR_NOS3_TEST_TRANSITION_CC` takes `EVENT`. Read `MGR_HK_TLM`, `MODE_CFG` and the cFS events.

1. Start the simulator and release Safe with `MGR_EXIT_SAFE_CC`. Confirm Idle holds and check the star tracker rail in generic EPS housekeeping. NOS3 uses `0xAA` to turn that modeled rail on.
2. Try setting `SCIENCE` before checkout and confirm it is blocked. Send `CHECKOUT_READY` and then set `SCIENCE` within five seconds. That test stimulus stands in for the approved checkout. Try an ordinary request for `IDLE` during the run and confirm it holds Experiment. Send `EXPERIMENT_COMPLETE`, then verify automatic Idle and the experiment downlink eligibility bit in mode telemetry. Re-enter Experiment with a fresh checkout to exercise `MGR_ABORT_EXPERIMENT_CC` and the 500-second software limit.
3. From Idle, send `DETUMBLE_BEGIN`. Confirm MGR remains in Idle, reports `RATE_DAMPING`, and requests tracker, payload and experiment downlink inhibition. Request ADCS GN&C telemetry and check `MODE=1` for the Bdot controller. Hold the simulated condition, then send `DETUMBLE_COMPLETE` and confirm recovery to normal Idle. The simulator uses its coarse Sun controller to stop Bdot (`MODE=2`, dispatch status bit 20). Mission fine Sun pointing stays unmapped. Also exercise Detumble from Experiment, which brings MGR to Idle with damping, and from Safe, which retains the Safe configuration and latch.
4. Command `SAFE` during Experiment, after checkout, or with Detumble active. Confirm Safe housekeeping and rejected experiment starts. Send simulated completion or recovery events and confirm the Safe latch holds. Release to Idle explicitly and require a fresh checkout before the next run.

The NOS3 test stimuli are disabled on MK3. The physical team procedure still needs the flight checkout and experiment completion signals, a confirmed ADCS rate-limit and recovery signal, and physical subsystem states and range checks. The mode packet reports desired outputs and software dispatch. The TR-600 product downlink requires a scheduled contact and its own hardware evidence. The OBC procedure excludes the TR-600, and the simulator's Sun-safe controller does not reproduce the physical Safe magnetic Sun-acquisition algorithm with wheels off.

### Run the physical FlatSat checks

Run with the identified flight EPS, ADCS, PayOBC, thermistors and heaters, storage, radio and ground equipment. Before commanding power changes, attach the installed EPS serial/revision, PDU option sheet, approved harness map and interface control documents. The October CDR shows planned P60 PDU-200 outputs 0 for busOBC/TR600, 1 for ANT2150, 2 for Pi/camera/torque sensor, 3 for the tank heater and 6 for DCE. The busOBC supply and LED assignments still need reconciliation with the as-built harness. Test with current limits, a secured actuator fixture, approved conducted RF attenuation, and independently powered ground and serial logging. [October CDR, slides 102–103](https://docs.google.com/presentation/d/1QK3c-x8OkpcFiUi8ChESl7t-ZmD-ze4GWhuCbWVvQ3s/edit) · [Cabled packet test notes, pp. 4–5](https://drive.google.com/file/d/1HPipqeYsNGJzBB9hKCem7Knm9ecW31bm/view)

Record the software commit and archive SHA-256, board and image IDs, subsystem versions, rail map revision, test operator, and command/telemetry timestamps. In each row capture `MGR_HK`, `MGR_MODE_CFG` and events, then compare the physical state with independent subsystem telemetry. A successful command dispatch bit is not physical readback.

| Stage | Expected physical state and evidence |
| --- | --- |
| Startup/recovery to Safe | Record the first mode, EPS output state, power-good/current, commanded coarse sun, ADCS mode/rates, torquers enabled, wheels and tracker off, IMU and magnetometer available. Confirm PayOBC rail and J14 link off, DCE inhibited, payload sensors/camera/LED off, only SOH NVM activity and downlink. Exercise ground uplink and 20 kbps SOH. Verify thermostat remains available. |
| Operator releases to Idle | Capture `MGR_EXIT_SAFE` and first Idle HK. Verify fine sun, wheels, torquers and star tracker enabled, IMU/magnetometer available, PayOBC/J14/DCE and payload devices off. Verify experiment-data downlink only during a qualifying contact, and continued command receive and SOH outside it. |
| Enter Experiment after approved prechecks | Uplink a new run. Confirm experiment slew, wheels on, torquers and tracker off, PayOBC/J14/DCE and MSS/LSS on, camera and LED off for a normal run and on only for an explicitly selected camera run. Record experiment storage write and continued low-rate SOH, while high-rate experiment downlink is inhibited. Test the successful return to Idle and transfer the stored data only during an eligible contact. |
| Enter Safe with a run pending and separately with a run active | Verify all Safe outputs again, experiment inhibition, no experiment downlink, and continued ground command/SOH. After the operator returns to Idle, let the old scheduled time pass and verify neither run resumes. Re-uplink a new run and show that only the newly authorized request executes. Preserve any previously recorded experiment products without downlinking them in Safe. |
| Exercise ADCS detumble and recovery | Record rate damping, tracker off and payload/experiment downlink inhibition during detumble. Record EPS, heaters and ground SOH throughout and verify that detumble cannot clear MGR's Safe latch. |

The physical DitL needs the approved EPS rail map, flight XACT connector and command/readback paths, DCE and payload sensor/camera/LED ownership, thermostat/thermistor wiring, experiment queue, storage policy and S-band high-rate gate. The November 26 wiring BOM still labels the busOBC and antenna channels as proposed, and its assignments differ from the CDR draft. The ADCS CDR slide showing wheels enabled in Safe also conflicts with MDD Table 18. Resolve both with the assignees before implementing physical bindings. The MK3 bench candidate refuses Experiment and keeps J14 payload open, transmit and receive paths inhibited at build time. PAYLOAD_IF ground housekeeping remains available. [November wiring BOM](https://drive.google.com/file/d/1ctySvmeiIcGKpAz6U1S78onhTekFhb3f/view) · [ADCS CDR plan](https://docs.google.com/presentation/d/1QK3c-x8OkpcFiUi8ChESl7t-ZmD-ze4GWhuCbWVvQ3s/edit#slide=id.h530a6e7df922e2ed_89_586)

## FSW-2 OBC-only CET

Use [the FSW-2 checklist](MK3_FSW2_BENCH.md) with the versioned `link` package and J2 or J1 hardline. Check `SAFE` and `SAFE_REBOOT` separately. Capture mode before and after each invalid command and autonomous-command replay, then capture an explicit operator exit and initial Idle. Keep the requirement open until the hardware evidence is reviewed.

### Quick physical OBC run

The operator's summary identifies the staged `link` release `71919f65`. The archive SHA-256 for this release is `762351d1e51c36d94b91af919688d3801aadc9c2d823d86e0733bae50990acd7`. Attach the board's manifest and checksum output with the as-run record.

| Requirement | Operator-reported result and remaining evidence |
| --- | --- |
| FSW-1 | MGR published the requested configuration with `mapped=0` and `sent=0`. The full FlatSat DitL must confirm applied subsystem states from physical readbacks. |
| FSW-2 | Manual cFS startup reached `SAFE_REBOOT`. Ordinary `SET_MODE` was rejected, `EXIT_SAFE` reached Idle, and the operator commanded Safe again. Retain the raw command, mode and event logs. Formal closure requires review against the full CET matrix for both Safe states. |
| FSW-8 | `SIGTERM` stopped cFS. The subsequent read-only inspection showed `watchdog0` bound to `cdns-wdt`, a 10-second initialization setting and no userspace watchdog descriptors. The reset-capable path and the cFS-dependent watchdog owner are still open. |
| FSW-9 | Manual startup reached `SAFE_REBOOT`. `spicesat-cfs.service` was staged in the release and systemd reported `LoadState=not-found`. Collect automatic startup and first Safe telemetry after the hardware watchdog reset in the combined run. |

The subsequent physical run reported 27/27 FSW-2 checks with both packages verified on the OBC. The watchdog package also selected canonical `SAFE` on a manual restart from saved `IDLE` with the watchdog unarmed. The unchanged Linux boot ID establishes a process-restart test. Keep this evidence with the [pre-FlatSat verification record](MK3_PRESAT_VERIFICATION.md) and retain the raw logs for formal review.

## Stage a versioned release through J2

On the OBC, check that `/data` is mounted, then create the transfer directory. From Windows, upload the matching archive and `.sha256` file. Substitute the actual filename in both shells.

```sh
mountpoint -q /data && mkdir -p /data/spicesat/inbox /data/spicesat/releases
```

```powershell
scp .\<archive>.tar.gz .\<archive>.tar.gz.sha256 root@192.168.99.1:/data/spicesat/inbox/
```

```sh
cd /data/spicesat/inbox
archive='<actual-release-archive>.tar.gz'
sha256sum -c "$archive.sha256" || exit 1
release="/data/spicesat/releases/${archive%.tar.gz}"
mkdir "$release" || exit 1
tar -xzf "$archive" -C "$release" || exit 1
(cd "$release" && sha256sum -c SHA256SUMS && grep -E '^(profile|repository_commit)=' MANIFEST.txt) || exit 1
```

Record the hash listed in the `.sha256` file. Keep any current release pointer and its known-good target intact until the service setup is approved. `.tar.gz` checksums and `MANIFEST.txt` identify the build used on the board.

## FSW-8 and FSW-9 reset run for review

**Hold before arming.** The December 1 live/disk DTB comparison confirmed the stock Cadence node is interrupt-only. The local NV3 DTS patch requests a reset. The compiled review DTB adds only `reset-on-timeout` to the shipped tree. Board approval, a controlled boot path, board-wide reset scope, and independent J1 recovery remain open. See the [watchdog progress notes](MK3_WATCHDOG_PROGRESS.md). Ten seconds is a design value. Report both the effective timeout and measured intervals.

1. **Prove recovery before testing.** Connect J1 and confirm a usable serial login independent of J2. Record the existing service, `/data/spicesat/current` target if present, and how to restore both. Confirm who can disarm the watchdog or operate the vendor-approved external reset. Rehearse the serial service-bypass and rollback with the watchdog unarmed. If serial access, the bypass, or disarm is unconfirmed, stop here.
2. **Stage and preflight the supervised candidate.** Use the verified `watchdog` release and the approval file provisioned by the bench owner after the BSP, settings and rollback are reviewed. `--check` reads metadata without opening the watchdog or starting cFS. On the observed stock DTB it must fail. Preserve the existing release pointer and verify only the authorized service will run. With approval to perform a deliberate J1 disarm rehearsal, install and start the staged `spicesat-cfs-watchdog.service` while it is disabled at boot. Record the supervisor PID, direct cFS child PID, release executable and working directory. Confirm initial `SAFE`, physical readbacks and healthy progress. Wait for the explicit `armed` log and subsequent keepalives. The first authenticated progress report permits arming during a separate 20-second startup window. A pre-arm timeout fails service startup and leaves the hardware watchdog untouched.

   ```sh
   (cd "$release/cpu1" && ../bin/mk3-flight-supervisor --check /etc/spicesat/mk3-watchdog.approved)
   ```

3. **Capture the non-Safe baseline.** Once the deliberate stop has logged a successful hardware disarm, the board owner may approve enabling `spicesat-cfs-watchdog.service` for the joint test. With the payload independently inhibited, have the operator send `MGR_EXIT_SAFE` over hardline, then request `MGR_REQ_HK`. Record Idle, verify byte 18 of `"$release/cpu1/cf/mgr.bin"` is `5` with `od -An -tu1 -j18 -N1`, and run `sync` before the hang. Save `cat /proc/sys/kernel/random/boot_id /proc/uptime`, watchdog owner and accepted timeout, and a trace across several healthy keepalive intervals.
4. **Stop cFS progress once.** With J1 recording and host monotonic timing active, use the approved stall method on the verified `core-cpu1` child. If approved for this run, send `SIGSTOP` to that child while keeping the supervisor and Linux observable. Capture the last health report and keepalive, the hang marker, the first reset indication and the start of the new boot. Measure hang-to-reset and last-keepalive-to-reset separately.
5. **Verify the same reboot for FSW-9.** Record the changed Linux boot ID, uptime, watchdog reset evidence and active service. Capture `journalctl -b -u spicesat-cfs-watchdog.service` and the first MGR mode/configuration telemetry. For board-local telemetry use `"$release/bin/sbtool" to-enable`, wait for TO_LAB output enable to complete and request `"$release/bin/sbtool" cmd 0x18F9 0` while another session is running `"$release/bin/sbtool" tlm 8`. Expect canonical `SAFE` in the supervised profile, independently confirm actual Safe outputs, and check that the preserved Idle record did not resume activity. Attribute the reset with fresh bootloader or hardware evidence before closing FSW-8. The profile selects Safe on every supervised boot and leaves the reset cause unknown unless the platform provides trusted evidence.
6. **Recover over J1.** If expiry misses the agreed abort deadline, follow the approved maintenance disarm on J1. The supervisor handles its maintenance signal before stopping cFS. A failed disarm leaves expiry active. Use the rehearsed known-good boot and service bypass for a boot loop, verify the watchdog is disarmed, and restore the previous release pointer and service as required. Capture the result and leave both requirements open on any failed or ambiguous run.

Keep wall-clock checks separate. Use monotonic time for sample age and reset interval. RTC driver, battery and UTC accuracy belong to a separate clock check.
