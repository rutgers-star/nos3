# Rev E FSW-1, FSW-2, FSW-8 and FSW-9 bench plan

All four verification items remain open. The software build and QEMU provide development evidence. Retain the signed as-run hardware results with the verification record. Use J2 USB Ethernet for SSH and transfer, J1 for an independent serial log and recovery console, and J14 for the Pi RS-422 link. Keep the vendor image installed.

## FSW-1 full FlatSat DitL

Run with the identified flight EPS, ADCS, PayOBC, thermistors and heaters, storage, radio and ground equipment. Before commanding power changes, attach the installed EPS serial/revision, PDU option sheet, approved harness map and interface control documents. The October CDR shows planned P60 PDU-200 outputs 0 for busOBC/TR600, 1 for ANT2150, 2 for Pi/camera/torque sensor, 3 for the tank heater and 6 for DCE. The busOBC supply and LED assignments still need reconciliation with the as-built harness. Test with current limits, a secured actuator fixture, approved conducted RF attenuation, and independently powered ground and serial logging. [October CDR, slides 102–103](https://docs.google.com/presentation/d/1QK3c-x8OkpcFiUi8ChESl7t-ZmD-ze4GWhuCbWVvQ3s/edit) · [Cabled packet test notes, pp. 4–5](https://drive.google.com/file/d/1HPipqeYsNGJzBB9hKCem7Knm9ecW31bm/view)

Record the software commit and archive SHA-256, board and image IDs, subsystem versions, rail map revision, test operator, and command/telemetry timestamps. In each row capture `MGR_HK`, `MGR_MODE_CFG` and events, then compare the physical state with independent subsystem telemetry. A successful command dispatch bit is not physical readback.

| Stage | Expected physical state and evidence |
| --- | --- |
| Startup/recovery to Safe | Record the first mode, EPS output state, power-good/current, commanded coarse sun, ADCS mode/rates, torquers enabled, wheels and tracker off, IMU and magnetometer available. Confirm PayOBC rail and J14 link off, DCE inhibited, payload sensors/camera/LED off, only SOH NVM activity and downlink. Exercise ground uplink and 20 kbps SOH. Verify thermostat remains available. |
| Operator releases to Idle | Capture `MGR_EXIT_SAFE` and first Idle HK. Verify fine sun, wheels, torquers and star tracker enabled, IMU/magnetometer available, PayOBC/J14/DCE and payload devices off. Verify experiment-data downlink only during a qualifying contact, and continued command receive and SOH outside it. |
| Enter Experiment after approved prechecks | Uplink a new run. Confirm experiment slew, wheels on, torquers and tracker off, PayOBC/J14/DCE and MSS/LSS on, camera and LED off for a normal run and on only for an explicitly selected camera run. Record experiment storage write and continued low-rate SOH, while high-rate experiment downlink is inhibited. Test the successful return to Idle and transfer the stored data only during an eligible contact. |
| Enter Safe with a run pending and separately with a run active | Verify all Safe outputs again, experiment inhibition, no experiment downlink, and continued ground command/SOH. After the operator returns to Idle, let the old scheduled time pass and verify neither run resumes. Re-uplink a new run and show that only the newly authorized request executes. Preserve any previously recorded experiment products without downlinking them in Safe. |
| Exercise ADCS detumble and recovery | Record rate damping, tracker off and payload/experiment downlink inhibition during detumble. Record EPS, heaters and ground SOH throughout and verify that detumble cannot clear MGR's Safe latch. |

The physical DitL needs the approved EPS rail map, flight XACT connector and command/readback paths, DCE and payload sensor/camera/LED ownership, thermostat/thermistor wiring, experiment queue, storage policy and S-band high-rate gate. This MK3 candidate refuses Experiment until the flight configuration is bound.

## FSW-2 OBC-only CET

Use [the FSW-2 checklist](MK3_FSW2_BENCH.md) with the versioned `link` package and J2 or J1 hardline. Check `SAFE` and `SAFE_REBOOT` separately. Capture mode before and after each invalid command and autonomous-command replay, then capture an explicit operator exit and initial Idle. Keep the requirement open until the hardware evidence is reviewed.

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
archive='<actual-link-archive>.tar.gz'
sha256sum -c "$archive.sha256" || exit 1
release="/data/spicesat/releases/${archive%.tar.gz}"
mkdir "$release" || exit 1
tar -xzf "$archive" -C "$release" || exit 1
(cd "$release" && sha256sum -c SHA256SUMS && grep -E '^(profile|repository_commit)=' MANIFEST.txt) || exit 1
```

Record the hash listed in the `.sha256` file. Keep any current release pointer and its known-good target intact until the service setup is approved. `.tar.gz` checksums and `MANIFEST.txt` identify the build used on the board.

## FSW-8 and FSW-9 reset run for review

**Hold before arming.** Confirm the running device tree or vendor watchdog interface actually resets the busOBC, the present owner can be safely handed over, and the effective timeout, disarm behavior and independent reset path are known. The checked BSP's Cadence node has a nominal 10-second property and lacks `reset-on-timeout`. The driver will select interrupt behavior in that configuration. The FM33256B RTC/FRAM interface is separate. Read the live findings and [watchdog progress notes](MK3_WATCHDOG_PROGRESS.md) before choosing a backend. Ten seconds is a design value to confirm. Report the measured interval and effective timeout.

1. **Prove recovery before testing.** Connect J1 and confirm a usable serial login independent of J2. Record the existing service, `/data/spicesat/current` target if present, and how to restore both. Confirm who can disarm the watchdog or operate the vendor-approved external reset. Rehearse the serial service-bypass and rollback with the watchdog unarmed. If serial access, the bypass, or disarm is unconfirmed, stop here.
2. **Stage and start cFS once while the unit is disabled.** Run this only after review, with any existing cFS instance stopped, no existing `spicesat-cfs.service` unit to overwrite and the verified `release` variable from staging. Verify the exact running executable and working directory. Record startup mode and policy, and independently verify the bound Safe outputs and the closed payload link. The unit waits for `/data` and starts ground/SOH independently of J14.

   ```sh
   test -f "$release/boot/spicesat-cfs.service" || exit 1
   test "$(systemctl show -p LoadState --value spicesat-cfs.service)" = not-found || exit 1
   if [ -L /data/spicesat/current ]; then
     readlink /data/spicesat/current
   elif [ -e /data/spicesat/current ]; then
     exit 1
   fi
   ln -sfn "$release" /data/spicesat/current || exit 1
   cp "$release/boot/spicesat-cfs.service" /etc/systemd/system/ || exit 1
   systemctl daemon-reload && systemctl start spicesat-cfs.service || exit 1
   pid=$(systemctl show -p MainPID --value spicesat-cfs.service)
   readlink -f "/proc/$pid/exe"
   readlink -f "/proc/$pid/cwd"
   ```

3. **Capture the non-Safe baseline.** With the payload independently inhibited, have the operator issue `MGR_EXIT_SAFE` over hardline, then request `MGR_REQ_HK`. Record Idle and the persisted mode using `od -An -tu1 -j18 -N1 "$release/cpu1/cf/mgr.bin"` (expect `5`). Save the current boot ID and uptime (`cat /proc/sys/kernel/random/boot_id /proc/uptime`), `systemctl show -p MainPID spicesat-cfs.service`, and the approved backend's owner, effective timeout and bootstatus. Only after recovery rehearsal, enable the verified boot unit with `systemctl enable spicesat-cfs.service`. Establish healthy ES/MGR progress samples before arming the approved backend.
4. **Stop actual progress once.** With J1 recording, use the approved test method to stall the cFS process. If `SIGSTOP` is approved, record the monotonic host stopwatch time and use `kill -STOP <recorded MainPID>`. Verify progress stops and watchdog service writes cease. The independent timer must cause a board reset. Record the J1 reboot banner and elapsed time from the host stopwatch.
5. **Verify the same reboot for FSW-9.** Record the new boot ID, uptime, hardware reset cause/bootstatus when available, and service state. Start the hardline telemetry recorder, enable `TO_LAB`, and send `MGR_REQ_HK` to collect both MGR packets. For a board-local capture use `"$release/bin/sbtool" to-enable`, `"$release/bin/sbtool" tlm 8`, and from another session `"$release/bin/sbtool" cmd 0x18F9 0`. Save `journalctl -b -u spicesat-cfs.service` for events emitted before output was enabled. Expect `SAFE_REBOOT` after the saved Idle test and independently confirm all bound Safe outputs before any operator release. An unchanged boot ID or a cFS-only restart fails the hardware-reset check.
6. **Recover over J1.** If the reset misses the agreed abort deadline and the cFS process is stopped, use `kill -CONT <recorded MainPID>` only if allowed by the approved recovery plan. Disarm the approved backend before stopping, disabling, or rolling back the service. For a boot loop use the rehearsed vendor serial bypass, then `systemctl disable --now spicesat-cfs.service` and restore the previous release pointer or remove the newly created pointer if there was none. Capture the log and leave both requirements open.

Keep wall-clock checks separate. Use monotonic time for sample age and reset interval. RTC driver, battery and UTC accuracy belong to a separate clock check.
