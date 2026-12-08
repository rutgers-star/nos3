# STAR bench link plugin

OpenC3 definitions for the real busOBC and payOBC on the bench, reached through
`../../laptop/sdr-link`. The separate NOS3 plugin uses the same PayOBC command,
ACK/NACK, and heartbeat formats through the PAYLOAD_IF wrapper.

The PayOBC packets follow ICD RevB section 5 with the D7 counters, which PiDaemon
reads and writes:

- Every command on APID 0x010 carries `COMMAND_COUNTER`, and the Pi echoes it in
  `CMD_RESPONSE`. The screen buttons share one counter, kept in the browser's
  local storage, and advance it before each command. In Command Sender, give each
  new command a new value. A Pi that implements D7 treats a repeated counter as a
  resend: it acknowledges it again without running it again.
- The Pi numbers its attitude requests (`ADCS_*`, APID 0x021) with
  `REQUEST_COUNTER`. `ADCS_RESPONSE` names the request it answers by that counter.
- Bulk acknowledgements in both directions (APID 0x035) carry `CHUNKS_RECEIVED`
  after the status.
