# DCE reaction wheel and attitude control apps: design

Status: approved 2026-12-10; the `DCE` app (build step 2) is implemented, `ATT_CTRL` is not yet. Owner: ADCS lead.

The busOBC (GomSpace SDR MK3) commands the BCT DCE over RS-422 through two new cFS apps. `DCE` owns the wheels. `ATT_CTRL` runs attitude control laws and asks `DCE` for wheel speeds. The same apps run in flight and on the FlatSat. At FSR, `ATT_CTRL` takes its sensor data from the 3DOF testbench, which arrives over Wi-Fi, the payOBC and the payload link.

This document is public. BCT's DCE interface control documents are BCT Proprietary and EAR export-controlled, so no opcode, telemetry address, framing or scaling from them appears here or anywhere else in this repository.

## Data flow at FSR

```
3DOF rig                          FlatSat
---------                         -------
IMU -> 3DOF Pi --Wi-Fi--> GL-MT3000 --Ethernet--> FlatSat Pi (payOBC)
          |                                            |
          +--> 3DOF DCE + wheels                       | RS-422 payload link, APID TESTBED_SENSOR
               (loop closed physically)                v
                                          busOBC: PAYLOAD_IF --SB 0x0862--> ATT_CTRL
                                                                              | wheel speed request
                                                                              v
                                                                             DCE --RS-422--> FlatSat DCE + bench wheels
```

The control loop is closed physically only on the 3DOF rig, where the 3DOF Pi drives its own DCE. The FlatSat computes commands from the same samples and spins bench wheels that do not move the 3DOF. Comparing the two command streams verifies the flight command chain. (Confirmed by the ADCS lead, 2026-12-10.)

## Components

| Piece | Where | Public | Purpose |
| --- | --- | --- | --- |
| `dce-protocol` | private repo `rutgers-star/dce-protocol`, submodule at `components/dce/fsw/dce-protocol` | no | Pure C99 encode and decode for Gen 3 (first) and Gen 4. No cFS or OS calls. Byte stream in, typed telemetry out. |
| `dce_proto.h` | `components/dce/fsw/shared/` | yes | Vendor-neutral interface the app calls: build a wheel mode, speed, torque or idle request, build a telemetry read, feed received bytes, get `DCE_Proto_Tlm_t`, and ask which wheels a single-wheel command can address. |
| `dce_proto_unavailable.c` | `components/dce/fsw/shared/` | yes | Stand-in linked when the submodule is absent. It refuses every request, so `ENABLE` fails with an event saying the protocol layer is missing. Public CI builds against it; the app's unit tests stub the interface instead. |
| `DCE` app | `components/dce/fsw/cfs/` | yes | Serial port, wheel modes, command arbitration, ramping, limits, fault handling, telemetry. |
| `ATT_CTRL` app | `components/att_ctrl/fsw/cfs/` | yes | Sensor ingest, control laws, gains in a cFS table, wheel speed requests to `DCE`. |
| Testbed sensor packet | `payload-apids` registry + `ATT_CTRL` | yes | New APID for 3DOF samples, payOBC to busOBC. |
| payOBC forwarder | PiDaemon (separate repo, separate PR) | yes | Receives the 3DOF Pi's UDP samples and sends them on the payload link. |
| OpenC3 targets | `components/{dce,att_ctrl}/gsw/` | yes | Commands and telemetry for operators. |

CMake builds the real protocol when `components/dce/fsw/dce-protocol/CMakeLists.txt` exists and the stand-in otherwise, and prints which one it chose. Housekeeping reports which one is in the build (`ProtoAvailable`). `.gitmodules` marks the private submodule `update = none`, so `git submodule update --init --recursive` and public CI skip it. People with access fetch it with `git submodule update --init --checkout components/dce/fsw/dce-protocol`; git needs GitHub credentials for that HTTPS URL (for example after `gh auth setup-git`). Public CI's token cannot read the private repository, so coverage never includes it. The private repo runs its own CI for its tests.

## DCE app

### Wheel command sources

Exactly one source commands the wheels at a time, chosen by ground command `SET_SOURCE`.

| Source | Who sends wheel setpoints | Typical use |
| --- | --- | --- |
| `NONE` | nobody; wheels idle | power-on default, Safe |
| `GROUND` | operator commands below | manual and constant-speed tests |
| `CONTROLLER` | `ATT_CTRL` wheel speed requests on the SB | closed-loop control |

Requests from the inactive source are counted and rejected with an event. `IDLE` is accepted from either source at any time; once no wheel is left running, the source switches to `NONE`.

### Ground commands

| Command | Arguments | Effect |
| --- | --- | --- |
| `NOOP`, `RESET_COUNTERS` | none | standard |
| `ENABLE` | none | Loads the limits from the table, opens the port and confirms the DCE answers (up to 3 tries). The wheels stay idle and the source stays `NONE`; wheels go to external mode only once a source gives them a setpoint. |
| `DISABLE` | none | Idles all wheels, closes the port. |
| `SET_SOURCE` | `NONE`, `GROUND`, `CONTROLLER` | Changes the command source. Entering `GROUND` or `CONTROLLER` starts from the measured wheel speeds, so nothing jumps. |
| `SET_SPEED` | wheel mask, RPM per wheel | Manual: target speeds applied through the ramp limiter. |
| `HOLD_SPEED` | wheel mask, RPM per wheel, ramp RPM/s | Constant: ramps to the targets at the given rate and keeps re-asserting them. |
| `SET_TORQUE` | wheel mask, mNm per wheel, duration s | Manual torque test, `GROUND` source only. Rejected if a torque exceeds `MaxTestTorqueNm`, the duration exceeds `MaxTorqueTestSec` (default 30 s), or a wheel cannot be commanded alone. Reverts to holding the measured speed when the duration ends. |
| `IDLE` | wheel mask | Isolates the windings. Accepted from any source. |
| `CLEAR_FAULT` | wheel mask | Clears the app's latched fault. The wheel stays idle until a source commands it again. A cause that persists (a dead link, for example) latches again on the next cycle. |
| `RAW_PWM` | wheel, counts | Reserved for a bench-only raw PWM test. Always rejected for now; it bypasses every speed limit, so it gets its own spec before it is built. |

### Safety rules

- **Automation only ever sends speed commands.** The app never counts on the DCE to stop a command by itself, so it assumes a torque command left running after a busOBC crash would accelerate the wheel until it saturates. `ATT_CTRL` therefore asks for speeds. A torque law turns its output into a speed with `w_cmd += (tau / J) * dt`, where J is the wheel inertia from the table. Torque mode exists only as the time-limited ground test.
- If the `CONTROLLER` source sends nothing for `CtrlTimeoutMs` (table, default 500 ms), the app holds the last measured speeds. Holding speed keeps wheel momentum constant, so no torque reaches the body. The app raises an event and does not drop to idle.
- Every speed setpoint is clamped to `MaxRpm` and ramped at no more than `MaxRampRpmPerSec` from the table. Controller requests that hit the clamp are counted. Non-finite requests are rejected.
- Each wheel latches a fault and idles if any of these happen: measured speed above `OverspeedRpm` (or not a number), the DCE reports a motor fault, or the DCE stops answering for `LinkTimeoutMs`. Only `CLEAR_FAULT` clears the latch.
- When the app exits, it idles all wheels before it closes the port. If MGR enters Safe, the app idles all wheels, sets the source to `NONE` and refuses wheel commands until MGR leaves Safe. Until the first MGR housekeeping arrives, the mode is unknown and the app behaves as in Safe. MDD Table 18 and the ADCS CDR slide disagree on whether wheels run in Safe; this design follows the MDD until that is settled.
- The app sends nothing until the DCE has answered a telemetry read, so it never commands wheels whose state it has not seen.
- The hardware kill is the EPS output that powers the DCE (CDR draft: P60 PDU output 6). The app does not control it.

### Wheel addressing

The DCE accepts commands for all wheels at once or for one wheel. The app picks the form that touches only the wheels it means to:

- When every wheel should be in the same mode, one all-wheel mode command. Otherwise one wheel at a time, starting with the first wheel whose mode is wrong. A changed mode goes out at once; the same mode is repeated only after `ModeRetryMs` if the DCE has not taken it.
- When every wheel holds a speed, one all-wheel speed command each cycle. Otherwise (a torque test, an idle or faulted wheel, or fewer than four configured wheels) single-wheel requests in turn, so each active wheel is updated at `PollHz` divided by the number of active wheels.
- Wheels the table does not configure are held idle.
- Some DCE generations cannot address every wheel alone for every command; `DCE_Proto_SingleWheelMask` reports which. If such a wheel must go idle, the app idles every wheel (always safe) and then switches the others back one by one. If it must go to external mode while another wheel stays idle, the app leaves it idle and raises `DCE_MODE_BLOCKED_EID` rather than wake the idle wheel. `SET_TORQUE` refuses such a wheel. `ENABLE` refuses a generation that cannot command each configured wheel's speed alone.

### Timing

A child task services the port at `PollHz` (table, default 20 Hz). Each cycle it sends at most one write and one telemetry read, spaced by the minimum gap the private protocol layer reports for the selected generation, then publishes `DCE_WHEEL_TLM`. The link task owns the serial port and its counters; the main task handles SB commands. Wheel state is shared under a mutex.

### Telemetry

- `DCE_HK_TLM` (on HK request): command and error counters, source, enabled flag, generation, Safe inhibit, whether the protocol layer is built in, per-wheel latched faults, link statistics (cycles, writes, reads, good replies, timeouts, bad check value or framing, unknown telemetry layout), controller request, reject, saturation and timeout counters, DCE accept and reject counters. Link counters restart at each `ENABLE`.
- `DCE_WHEEL_TLM` (every link cycle, default 20 Hz): per-wheel setpoint kind, ramped setpoint, target, measured speed, the DCE's own commanded speed and torque, current, temperature, DCE mode and fault flags, latched faults, plus the busOBC time of the cycle and the DCE's time tag. `ATT_CTRL` subscribes to it, and it is downlinked when the link allows.

### Message IDs

| MID | Name | Direction |
| --- | --- | --- |
| `0x1852` | `DCE_CMD_MID` | ground commands |
| `0x1853` | `DCE_REQ_HK_MID` | housekeeping request |
| `0x1854` | `DCE_SPEED_REQ_MID` | wheel speed requests from `ATT_CTRL` |
| `0x0863` | `DCE_HK_TLM_MID` | housekeeping |
| `0x0864` | `DCE_WHEEL_TLM_MID` | wheel telemetry |

`ATT_CTRL` will use `0x1855`, `0x1856`, `0x0865` and `0x0866`.

## ATT_CTRL app

### Inputs

- `PAYLOAD_IF_PAYOBC_TLM_MID` (0x0862), filtered to the testbed sensor APID. This is the FlatSat source.
- In flight, the same internal `ATT_CTRL_Sensor_t` is filled from the flight IMU and estimator apps. Control laws see only `ATT_CTRL_Sensor_t`, so the algorithm code is the same for the 3DOF and in flight.
- `DCE_WHEEL_TLM` for measured wheel speeds (momentum management, speed-to-torque conversion).
- `MGR_HK_TLM` for the spacecraft mode.

### Testbed sensor packet (new APID, payOBC to busOBC)

The 3DOF rig has an IMU only (gyro and accelerometer, no magnetometer). Big-endian. 36 bytes after the 6-byte CCSDS primary header.

| Field | Type | Notes |
| --- | --- | --- |
| version | uint8 | 1 |
| valid flags | uint8 | bit 0 gyro, bit 1 accel |
| sequence | uint16 | increments per sample on the 3DOF Pi |
| sample time | uint32 s + uint32 us | 3DOF Pi clock, chrony-synced to the FlatSat Pi |
| gyro | float32[3] | rad/s, 3DOF body frame |
| accel | float32[3] | m/s^2 |

With payload-link framing each sample is 50 bytes on the wire, so 20 Hz uses 1.0 kB/s of the 11.5 kB/s RS-422 link. The FlatSat Pi forwards the newest sample at `forward_hz` (default 20 Hz) and logs the full-rate stream locally. The busOBC clock is not synced to the Pis, so `ATT_CTRL` judges staleness by arrival time on the busOBC and by sequence gaps. The sample time is kept for latency analysis on the ground.

### Modes

| Mode | Law | Output |
| --- | --- | --- |
| `OFF` | none | no requests; `DCE` holds or stays idle |
| `CONSTANT` | fixed body torque or fixed wheel speeds from the table or a command | speed requests |
| `RATE_DAMP` | `tau = -Kd * w` | speed requests via inertia integration |
| `ATT_HOLD` | quaternion PD to a commanded target: `tau = -Kp * q_err_vec - Kd * w` | speed requests |
| `SLEW` | `ATT_HOLD` with a rate-limited target | speed requests |

Body torque maps to wheel torque through a 3 x N distribution matrix in the table, so the 3-wheel FlatSat and the flight layout differ only in the table. Gains, limits, the distribution matrix, wheel inertia and timeouts live in one cFS table, so the team can tune gains without a rebuild. If the sensor data goes stale (default 3 missed periods), the law stops issuing requests and `DCE`'s controller timeout holds the speeds.

New laws are added as `ATT_CTRL_Law_t` entries (init, step, reset). The app passes each one the sensor sample, wheel state and table.

### Attitude without a heading sensor

With only a gyro, `ATT_CTRL` integrates body rate into an attitude estimate:

- `ZERO_ATTITUDE` sets the current orientation as the reference (identity quaternion). `ATT_HOLD` and `SLEW` targets are relative to it.
- `CAL_GYRO_BIAS` averages the gyro over a commanded number of seconds while the rig is still and subtracts the result from later samples.
- Yaw drifts with the residual bias, so `ATT_HOLD` is good for minutes, not hours. On the air bearing, roll and pitch could be corrected from the accelerometer's gravity vector; yaw cannot. `RATE_DAMP` needs no attitude and is unaffected.

## Verification

| Level | What | Command | If it were broken |
| --- | --- | --- | --- |
| Protocol (private) | Gen 3 encode and decode match the ICD worked examples byte for byte; the check value matches the ICD example; the parser recovers from noise, truncation and corrupted bytes (randomized); the single-wheel masks match what the encoders accept | `ctest` in `dce-protocol` | A wrong byte or check value fails the example test. |
| App units | `DCE`: arbitration, ramp and clamp, controller timeout hold, torque test expiry, fault latches, Safe idling, exit idling, wheel addressing, plus a randomized check that no request ever exceeds a limit or reaches an idle, faulted or unconfigured wheel. `ATT_CTRL`: packet parsing, each control law against hand-computed outputs | `make build-test && make test-fsw` (CI) | The tests assert exact setpoints, requests and states. Deliberately broken limits, latches and Safe handling were confirmed to fail them. |
| Host integration | `DCE` app on a Linux build talking to a fake Gen 3 DCE (in the private repo) over a pty | script in the private repo | A framing or timing bug shows as link errors or a wrong commanded speed. |
| FlatSat bench | Gen 3 DCE + one wheel: `ENABLE`, `HOLD_SPEED 1000 RPM`, readback within tolerance, `IDLE` coasts down; pull the RS-422 cable and confirm the link fault latch | procedure in `docs/` | The DCE's own telemetry and a tachometer or phone-camera check disagree with commands. |
| End to end | Recorded 3DOF samples replayed from the FlatSat Pi; `ATT_CTRL` speed requests compared with an offline run of the same law | replay script | The command streams diverge. |

**Merge gate:** `.github/workflows/build.yml` must be green (unit tests, FSW build, sim build), the private repo's CI must be green for the pinned commit, and Julian approves the merge. Nothing merges to `main` without both.

## Build order

1. Private `dce-protocol` repo, Gen 3 only, with its tests. The GitHub repo is created only after Julian approves.
2. `dce_proto.h`, the stand-in, and the `DCE` app with `GROUND` source (manual and constant speed), unit tests, OpenC3 target. The MK3 `star` profile compiles it; a profile that starts it waits for the DCE port's device node to be confirmed on the bench. **This is the FSR-critical slice.**
3. Testbed APID in `payload-apids`, `ATT_CTRL` with `OFF`, `CONSTANT` and `RATE_DAMP`, the controller source in `DCE`.
4. PiDaemon forwarder and the 3DOF Pi sender (other repos).
5. `ATT_HOLD` and `SLEW`, then the Gen 4 backend.

## Open questions

- Which IMU is on the 3DOF, and at what rate does it sample? (IMU only, no magnetometer: confirmed 2026-12-11.)
- Who may read `dce-protocol`? Its content is EAR-controlled, and every member of the `rutgers-star` organization can read the organization's private repositories.
- Confirm with BCT the single-wheel addressing limits that the private layer encodes from the ICD.
- Which MK3 port drives the DCE? J11 (PL RS-485-1) is proposed and still undecided. The device path is a platform config value either way.
- How many wheels, and which models, are on the FlatSat DCE? And what are the wheel inertia and speed limits from the wheel ICD (private)?
- The payload team needs to agree to the new APID, since ICD RevB is the authority for APIDs.
- Do wheels run in Safe? MDD Table 18 and the ADCS CDR slide disagree.
