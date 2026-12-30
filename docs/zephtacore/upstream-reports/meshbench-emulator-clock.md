# MeshBench: emulated nodes run on their own clock, so firmware timing and air timing disagree

> Not filed. MeshBench/meshbench#774 ("Emulated boards should run on simulated time") asks for the same underlying change and was open on 2026-12-30.

Target: MeshBench/meshbench (with MeshBench/virtual-sx1262 for the chip side), issue. Checked with the bundled
MeshBench 0.5.0 (macOS arm64 and Linux x86_64) and virtual-sx1262 `main` as published on GitHub.

## Summary

With Renode nodes in the default free-running mode the engine stamps every transmission and reception in engine
time, while each firmware measures its own delays with an emulated clock that runs faster or slower than the
engine by a factor that changes from run to run and within a run. MeshBench already says so in `run.json`
("run in an emulator, on the host's clock rather than the run's ... this run's timings can be compared with
nothing but themselves"). The consequence for listen-before-talk tests is larger than that sentence suggests:
the distortion moves transmissions relative to each other and stretches the time between a firmware's channel
check and its transmit, so collisions appear that the firmware's own timing would have avoided, and frames handed
to a chip that is between two receive commands are dropped although the firmware would have been listening.

## Measured distortion

Same RAK4631 images, SF8/62.5 kHz. Firmware-reported durations against the client's stamps (engine time plus a
constant offset) for the same interval; USB latency is included, so the ratios are approximate:

| Node, firmware | Firmware says | Engine/client time | Ratio |
| --- | --- | --- | --- |
| Alice, ZephtaCore companion: message round trip | 5861 ms | 5860 ms | 1.0 |
| Alice, same image, another run | 18320 ms | 4980 ms | 3.7 (firmware fast) |
| Alice, same image, another run | 2528 ms | 6890 ms | 0.37 (firmware slow) |
| Bob, MeshCore 1.19.0 companion: message round trip | 169 ms | 1910 ms | 0.09 |
| Relay2, MeshCore 1.14.1 repeater: `stats-core` uptime | +6 s | at least 35 s | 0.17 or less |

The Arduino images busy-loop, so their clock lags the engine by roughly 9-12x locally and more on a GitHub hosted
runner. The Zephyr images sleep in WFI, so their clock can run ahead of the engine while idle.

## Effect 1: a collision the firmware timing would not produce

MeshBench interop case, Alice (ZephtaCore companion) and Bob (MeshCore 1.19.0 companion), one run of three:

1. 86870 Bob transmits the 22-byte flood PATH carrying the ACK for Alice's message; Alice receives it at 87247.
2. Alice answers with the reciprocal return path, `sendDirect(rpath, path, path_len, 500)` in `Mesh.cpp` (same
   as upstream MeshCore). The firmware waits 500 ms; the engine shows the transmit at 87480, 233 ms after the
   reception.
3. The test asks Bob for a message at 87350 (engine). Bob transmits at 87560, 80 ms after Alice's preamble began.
   Bob's channel check is the preamble/header flag (`CustomSX1262::isReceiving()`); virtual-sx1262 raises that
   flag when the carrier starts, so Bob must have checked before 87480 and needed more than 80 ms of engine time
   between the check and SetTx, a path that takes a few milliseconds on hardware. Bob's own "sent" response for
   that message reached the client about 4 s (engine) after the transmission it precedes in the firmware.
4. Both 22-byte frames are lost (half duplex at each end). In the two passing runs of the same case Bob's message
   went first and Alice deferred to it (the rpath left 1063 ms and 3800 ms after the PATH, not 233 ms).

On hardware Alice would have sent no earlier than 500 ms after the PATH, and Bob's blind time between check and
transmit would be a few milliseconds plus the preamble detection time.

## Effect 2: a reception the engine reports and the firmware never counts

Two GitHub hosted runs (Actions runs 49904033274 `mixed_chain` and 50030258360 `candidate` in
xejarque/ZephtaCore): an official MeshCore 1.14.1 repeater appears as a receiver in the engine's events
("received, first time this node heard the message"), but its `stats-packets` reports `recv: 0` and it does not
forward. It was not transmitting at the time and MeshCore 1.14.1 runs no CAD. In 12 local runs of the same two cases
(macOS arm64) every engine reception inside the observation window was counted by the receiving firmware. The likely mechanism
is the inbox rule of virtual-sx1262 for emulated hosts: a frame is handed over when it ends and is dropped if the
chip is not in receive within the grace (`kInboxGraceFloorMs`, 50 ms of the chip's clock); on a loaded runner the
Arduino firmware's receive re-arm (standby, configure, SetRx) is stretched by the same factor as the rest of its
code. The chip's `frames_dropped` counter would confirm it, but `node.radio` does not return the chip counters
for Renode nodes and `node.output(source="radio")` is empty for them.

## What would help

1. Report, per emulated node, the ratio of firmware time to engine time over the run (and its range), so a test
   can tell a timing result from a clock artefact.
2. Expose the virtual-sx1262 counters (`frames_dropped`, `cad_runs`, `cad_detections`) for Renode nodes, and
   mark an engine reception that the chip dropped, so "received" in the event list means the firmware got it.
3. A pacing mode between free-running and lockstep: hold the engine back while an emulator lags more than a bound
   behind it. Lockstep (`MESHBENCH_RENODE_LOCKSTEP=1`) is about 14x slower and on MeshCore 1.14.1 trips
   `Dispatcher::outbound_expiry` before TxDone.

## Evidence

Event timelines (`events-all.jsonl`), console and emulator logs and the USB transcript of each run are kept by
the ZephtaCore MeshBench suite (`tests/meshbench/test_relay.py`) and are available on request.