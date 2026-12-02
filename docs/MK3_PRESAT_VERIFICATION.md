# Rev E pre-FlatSat C&DH and flight software

This record covers the seven G1 items in the C&DH-FSW verification plan. FSW-1 stays in the integrated FlatSat test. The RVM column records the published statuses. The December OBC handoff reports both archive and extracted checksums passing. The deployed archives record `71919f65` plus local changes, and the operator reported matching all 69 recorded source hashes to `1178d3eb40d4d8001d46f0fedd37d43c7000c9da`. Attach the Windows as-run ZIP to the verification record for formal review. [C&DH-FSW G1 rows 5–13](https://docs.google.com/spreadsheets/d/1rCFQ4XCJsU5cspdpFYkFFPPmXmgvwLAuUGnhMFK4wvk/edit?gid=966785229&range=A5:J13) · [Rev E spacecraft requirements](https://docs.google.com/spreadsheets/d/1paqaMUJ77agVSauEICsr32fSxNOsj9gEF4DwlThXcM0/edit?gid=1294587388)

| Requirement | RVM | Evidence and remaining action |
| --- | --- | --- |
| CDH-1 | Partial Compliance | Physical capacity check passed. Persistent ext4 `/data` is a 10 GiB partition on the 70.24 GiB device, with 9.17 GiB available during the run. CDR Action A2 still needs the approved mission allocation, product path, and retention policy. |
| CDH-4 | Partial Compliance | The 30-second quiet-Safe baseline reported at least 93.27% aggregate CPU idle, 90.35% available RAM, and a cFS RSS peak of 4,148 KiB. The two 50% margins still need representative Experiment load, throughput, and deadline evidence. |
| FSW-2 | Compliant | The operator reported 27/27 physical hardline checks after correcting the expected event text for mode 255. Both Safe states resisted other triggers and survived a cFS restart. Valid operator release reached Idle and a repeat was rejected. Attach and review the full CET record. |
| FSW-3 | Partial Compliance | The pinned NOS3 Stored Command application can exercise a timed command load. The MK3 link and watchdog startup lists omit it. The PayOBC experiment-table APID handles table transfer. Close the requirement with the approved stored experiment format, the flight time basis, and busOBC evidence linking each persisted row to its commanded start, with Safe inhibits applied. |
| FSW-8 | Partial Compliance | Physical non-arming preflight rejected missing approval and the stock interrupt-only DTB. The revised supervisor gives cFS a separate 20-second pre-arm startup window. Review the rebuilt NV3 DTB, confirm board reset scope and J1 recovery, then perform the controlled hang after arming. |
| FSW-9 | Partial Compliance | The physical watchdog build started in canonical `SAFE` after a manual cFS restart with saved `IDLE` and the watchdog unarmed. The Linux boot ID stayed the same. Capture automatic cFS startup and physical Safe readbacks after the FSW-8 reset. |
| UNP12-96 | Not Compliant | Power Rev 1A uses the separation switches as hardware power inhibits. A software-visible separation event, final approved delays, and output bindings are still needed. Verify on the OBC with an EGSE-simulated deploy switch, then collect integrated output evidence. |

## CDH-1 storage evidence

The RVM uses about 389 MB for two days at 1,555 Mbit per day, with a 400 MB margined allocation. The verification plan credits the datasheet and carries A2. The live RVM records Partial Compliance. Total eMMC capacity, `/data` filesystem capacity, and the mission's reserved data volume are separate records. Capture the following on the busOBC, with the storage/Data Budget owner confirming the applicable allocation. [Rev E CDH-1](https://docs.google.com/spreadsheets/d/1paqaMUJ77agVSauEICsr32fSxNOsj9gEF4DwlThXcM0/edit?gid=1294587388&range=A68:G68)

```sh
awk '$2 == "/data" { print }' /proc/mounts
df -kP /data
cat /sys/class/block/mmcblk1/size /sys/class/block/mmcblk1p5/size
```

Record the agreed product directory, retention/rotation policy, and free capacity with a representative population of experiment and SOH products. Keep the existing A2 action until the MDD and Data Budget distinguish the allocated volume from the installed media.

## CDH-4 resource captures

Copy `scripts/mk3/bench/sdr/profile-resources.sh` to a writable bench directory. With Linux flight software already running and the agreed load active, use its PID. Label each result with the release, workload, rate, duration, OBC identity, and test case. [Rev E CDH-4](https://docs.google.com/spreadsheets/d/1paqaMUJ77agVSauEICsr32fSxNOsj9gEF4DwlThXcM0/edit?gid=1294587388&range=A71:G71)

```sh
sh ./profile-resources.sh <flight-pid> 1 120 > ./cdh4-resources.csv
```

Capture an idle baseline and then the supported worst-case Experiment and downlink workload. Keep workload and completed work fixed while measuring throughput. Use per-core idle to flag single-core saturation, `MemAvailable / MemTotal` as the available RAM estimate, and flight process RSS for attribution. Save the trace and the workload's throughput/deadline results. A reduced bench load documents pre-FlatSat progress without closing the Experiment-load requirement.

## Remaining demonstrations

- **FSW-2.** Use the [OBC CET](MK3_FSW2_BENCH.md) for the two Safe states, blocked commands and autonomous triggers, and operator release.
- **FSW-3.** With the payload independently inhibited, stage an approved timed load and record the accepted rows, on-board time basis, start commands and observed execution times. Check distinct start times, cancellation or expiry after entering Safe, and a fresh uplink after operator recovery. For a scheduler-only rehearsal, use a new no-op-only ATS in a disposable NOS3 build. The stock example starts an RTS, and the pinned NOS3 setup uses one-second wakeups with default TAI. The MDD defines run fields and checkouts. The busOBC still needs the approved uplink, validation response, MET epoch and validity rules, run ID mapping, and experiment dispatch path. The PayOBC CSV transfer covers a separate internal interface. [Rev E FSW-3](https://docs.google.com/spreadsheets/d/1paqaMUJ77agVSauEICsr32fSxNOsj9gEF4DwlThXcM0/edit?gid=1294587388&range=A123:G123) · [MDD §§3.3.2–3.3.3, §3.7](https://drive.google.com/file/d/12v19bOyLw0DtmBu6zTUR3sWlGHmZSIkj/view) · [Command and telemetry list §§1.1, 8](https://drive.google.com/file/d/1fkt478JM_PI6r69Fp7rtqCrptY5RqZjN/view) · [PayOBC ICD §5.8.4](https://drive.google.com/file/d/1uqqysNXnET_SDVsI_EbR6nuS9tQFHa8x/view)
- **FSW-8 and FSW-9.** Use the [joint watchdog and Safe recovery procedure](MK3_REV_E_FSW_BENCH.md). The 10-second setting is a design value. Log the effective timeout, elapsed interval, and reset evidence.
- **UNP12-96.** Obtain the approved separation signal, polarity and inhibit logic, final delays, and actuator ownership/readbacks for RF transmission, active deployables, attitude maneuvers, and orbital maneuvers. Record an approved applicability disposition for any absent capability. The Power Rev 1A design gives the separation switches hardware inhibit roles. A separate verified separation event is needed for software timing. The ADCS design describes XACT pointing at power-up, so include verified standby or power inhibition in the attitude-maneuver check. Exercise pre-separation and simulated separation over EGSE. Confirm each output stays inhibited through its delay, that loss of valid separation input or startup follows the approved recovery policy, and that configured values can be changed and reverified. Use independent readback or a hardware trace and time the intervals with a monotonic clock. [Rev E UNP12-96](https://docs.google.com/spreadsheets/d/1paqaMUJ77agVSauEICsr32fSxNOsj9gEF4DwlThXcM0/edit?gid=589387085&range=A37:G37) · [Power Rev 1A verification matrix](https://drive.google.com/file/d/1QRfatWvCG0QNaEeCrHmVrtr9pNWcEwpb/view) · [ADCS CDR design](https://docs.google.com/presentation/d/1QK3c-x8OkpcFiUi8ChESl7t-ZmD-ze4GWhuCbWVvQ3s/edit#slide=id.h530a6e7df922e2ed_89_437)

For the FSW-3 scheduler rehearsal, run `python3 scripts/mk3/bench/laptop/sc-noop-ats.py "$template" "$output" "$tai_first" "$tai_second"` in the disposable NOS3 workspace. Set `template` to its installed `sc_ats1.tbl`, select a new output path, and choose increasing seconds from the test cFE TAI clock. Load the no-op table into `SC.ATS_TBL1` using cFE Table Services before starting ATS 1. Record both dispatch times. The two MK3 profiles continue to omit SC. Keep this evidence with the scheduler rehearsal.

For UNP12-96, check the inhibit at the physical output boundary ahead of any normal mode request, including a Safe-mode RF request. Keep EGSE hardline available for observability. An OBC boot, a CAN message arriving, or a mode transition does not establish the separation epoch.
