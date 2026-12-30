# virtual-sx1262 issue: a frame kept by the inbox grace raises RxDone inside SetRx and leaves MeshCore deaf

> Filed as MeshBench/virtual-sx1262#14 on 2026-12-19; open on 2026-12-30. virtual-sx1262 1.9.0 was not checked.

**Affects:** virtual-sx1262 1.6.0, as shipped in MeshBench 0.5.0 (`src/VirtualSX1262.cpp`, `startRx()` →
`settleInbox()` → `deliverPending()`). 1.7.0 has the same code. Hosts without strict receive: Renode, and any other
host that keeps the grace. Seen with official MeshCore repeater 1.14.1 on an emulated RAK4631.

## What happens

The engine reports `rx` for a node but the firmware's `stats-packets` `recv` does not rise and `recv_errors` stays 0.
Every later frame is lost the same way until the node transmits; then it receives again.

1. A frame reaches the chip while the driver has it in standby. The grace keeps it, up to one airtime.
2. The driver sends SetRx. `startRx()` delivers the kept frame there and then, so RxDone and DIO1 rise inside the SetRx
   SPI transaction.
3. MeshCore's DIO1 handler sets `STATE_INT_READY`. The interrupted code then returns from `startReceive()` and runs
   `state = STATE_RX` (`RadioLibWrappers.cpp`, `recvRaw()`), which erases the bit.
4. The driver now waits for a DIO1 edge, but RxDone is never read or cleared, so DIO1 stays high and no new edge can
   come. Later frames set a bit that is already set. `startTransmit()` clears the IRQ, which is why a TX cures it.

Trace of one case (1.6.0, frame sent over the air by another node). `fw` is MeshCore's `state` byte, read and watched in
the node's RAM: 00 idle, 01 RX, 10 `STATE_INT_READY`. 0x37efc is `setFlag()`, 0x37f92 the store after `startReceive()`.

```
virtual ms   chip ms
58879.500    121463   frame arrives             mode standby, irq 000, DIO1 0, fw 00
58895.900    121603   SPI 82 ff ff ff (SetRx)   mode standby -> RX, irq 000 -> 002 (RxDone), DIO1 0 -> 1
58895.900    121603   fw writes 10              pc 0x37efc
58895.901    121603   fw writes 01              pc 0x37f92, the flag is lost
58897.600    121613   SPI 12 (GetIrqStatus)     returns 0002, mode RX, DIO1 1, fw 01
...                                             the same until the next TX
```

A good reception on the same build: DIO1 rises with fw 01, the handler writes 11, `readData()` reads the buffer and
clears the IRQ, DIO1 falls, `startReceive()` arms again.

## Reproduction

One official MeshCore 1.14.1 repeater (RAK4631, Renode):

1. `reboot` on its console.
2. While the radio is in standby between the RNG scans and the first `SetRx` with RxDone enabled (about 300 ms of engine
   time here), hand it one frame with `radio.deliver`.
3. Deliver more frames and read `stats-packets`. Then send `advert`, deliver one more and read it again.

| Chip model | Frame given | RxDone inside SetRx | Deaf until own TX |
|---|---|---|---|
| 1.6.0, shipped library | only once the node listens (control) | 0/3 | 0/3 |
| 1.6.0, shipped library | around the first SetRx | 10/12 | 10/12, the same ten |
| 1.6.0, built from the tag | control | 0/2 | 0/2 |
| 1.6.0, built from the tag | in the standby gap | 4/4 | 4/4 |
| 1.6.0 with the change below | control | 0/2 | 0/2 |
| 1.6.0 with the change below | in the standby gap | 0/8 | 0/8, and the kept frame is received too |

In the two of twelve that were not deaf the frame came after SetRx. Over the air (a second node transmits while the
first one boots) 1.6.0 went deaf in 2 of 8 tries, the two where the frame ended in that gap; in the other six it
ended during the RNG scans, which have no IRQ enabled. With the change, the same eight tries gave 0 deaf.

The same gap exists every time MeshCore arms the receiver again (after each reception and each TX), shorter than at boot.

## Can a real SX1262 do it?

Not this way. After SetRx a receiver still has to hear preamble, sync word and header before any frame can complete:
tens of milliseconds at SF7/62.5 kHz. MeshCore stores `STATE_RX` as soon as the SetRx transaction returns, with no
other SPI command in between. The firmware would have to be held between those two points for a whole frame. The
lost-flag window in MeshCore is real, but this chip model is what makes it reachable.

On hardware: with a debugger, stop a repeater between `setRx()` and `state = STATE_RX`, send one frame from another
node and continue. It should go deaf until its next TX; that shows the window, not that it is hit in the field. On a
node found deaf, DIO1 high, GetIrqStatus with RxDone set and `state == STATE_RX` would mean this race; DIO1 low or RxDone
clear would mean another cause.

## Suggested fix

Keep the grace, but do not complete a kept frame sooner after SetRx than a real one could: preamble, sync word and
header.

```diff
 // startRx(), where the mode changes to receive
     rxSinceMs_ = nowMs_;
     cont_.write = rxBase_;
+    // A frame kept by the grace completes no sooner than a real one could:
+    // after a preamble, sync word and header, never inside SetRx itself.
+    graceHoldMs_ = inbox.empty() ? 0 : nowMs_ + (uint64_t)((preambleSyms_ + kSyncAndSfdSymbols +
+                                                            kHeaderBlockSymbols) * symbolMs());
 // settleInbox()
   if (mode_ == kModeRx) {
-    deliverPending();
+    if (nowMs_ >= graceHoldMs_) deliverPending();
     return;
   }
```

This keeps what the delivery in `startRx()` was added for: once the chip listens, the grace no longer runs, so the frame
cannot expire while it waits for a tick. It does change behaviour that `test/test_reception.cpp` pins: four checks fail,
two in "a brief re-arm gap still receives", which do not tick long enough, and two in "arming the receiver delivers,
without waiting to be ticked", which ask for DIO1 in the SetRx transaction itself. The rest of the suite passes.

## MeshCore side (optional hardening, separate report)

`main` and `dev` still store `STATE_RX` after `startReceive()` returns (checked 2026-12-19). Setting it before the call,
and back to `STATE_IDLE` on an error, would close the window whatever the chip does. Not tested.