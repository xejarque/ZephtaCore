"""Opt-in: two repeaters that do not hear each other, under MeshBench 0.5.0 (ztc ADR 0046)."""
from dataclasses import asdict
from datetime import timedelta
import json
import os
from pathlib import Path
import re
import tempfile

import pytest

import radio_profile
from test_bbs import _command, _setup_env, expect, verify_flash

# Lockstep keeps the emulators on the engine's clock: free-running ones drift by more than a slot.
WALL = 20
ROUNDS = 10
NEAR, FAR = 95, 200
LINKS = [("Alice", "Hub", NEAR), ("Alice", "Relay", FAR), ("Alice", "Relay2", FAR), ("Alice", "Bob", FAR),
	("Hub", "Relay", NEAR), ("Hub", "Relay2", NEAR), ("Hub", "Bob", FAR),
	("Relay", "Relay2", FAR), ("Relay", "Bob", NEAR), ("Relay2", "Bob", NEAR)]


def airtime(tx):
	return int(re.search(r"(\d+) ms on air", tx.detail).group(1))


# leaf: Bob only listens, as a companion does. repeater: Bob also repeats, and then Hub and Bob are hidden from each
# other too, around Relay and Relay2.
@pytest.mark.skipif("ZTC_LAB" not in os.environ, reason="requires prepared MeshBench lab")
@pytest.mark.parametrize("bob", ["leaf", "repeater"])
def test_hidden(bob, monkeypatch, tmp_path):
	from meshbench import Board, Workbench

	lab = Path(os.environ["ZTC_LAB"]).resolve()
	candidate = Path(os.environ["ZTC_UF2"]).resolve()
	images = {"Alice": lab / "official.uf2", "Hub": candidate, "Relay": candidate, "Relay2": candidate, "Bob": candidate}
	binary, nodes, out = _setup_env("hidden_" + bob, monkeypatch, tmp_path, images)
	monkeypatch.setenv("ZTC_ZEPHYR_NODES", "Hub,Relay,Relay2,Bob")
	monkeypatch.setenv("MESHBENCH_RENODE_LOCKSTEP", "1")
	try:
		with tempfile.TemporaryDirectory(dir="/tmp") as sock, (out / "engine.log").open("w") as log:
			with Workbench.headless(binary=str(binary), socket=f"{sock}/mb.sock", stderr=log) as wb:
				try:
					run_hidden(wb, Board, nodes, images, out, bob)
				finally:
					wb.events.dump(str(out / "events-all.jsonl"))
	finally:
		for path in nodes.glob("*/*.log"):
			(out / f"{path.parent.name}-{path.name}").write_bytes(path.read_bytes())


def run_hidden(wb, Board, nodes, images, out, bob):
	wb.project.new()
	places = {"Alice": (56.19, -3.19), "Hub": (56.19, -3.18), "Relay": (56.19, -3.17), "Relay2": (56.20, -3.17),
		"Bob": (56.19, -3.16)}
	peers = {name: wb.nodes.place(name, board=Board.RAK_4631, lat=lat, lon=lon) for name, (lat, lon) in places.items()}
	radio_profile.apply_engine(wb, len(peers), out)
	for name, image in images.items():
		peers[name].set_firmware(wb.firmware.import_(str(image), "repeater", board=Board.RAK_4631,
			label="hidden" + name, dialect="none"), apply=False)
	for a, b, loss in LINKS:
		wb.call("link.pin", {"a": a, "b": b, "loss_db": loss})

	def command(name, line, reply):
		return _command(peers, nodes, name, line, reply, timeout_s=120 * WALL)

	def advance(seconds):
		wb.sim.wait_until(timedelta(milliseconds=wb.sim.state().now_ms, seconds=seconds),
			timeout=timedelta(minutes=4 * WALL))

	wb.sim.start(firmware_wait=timedelta(minutes=3 * WALL))
	for name, image in images.items():
		verify_flash(nodes / name, image)
		expect(nodes / name / "console.log", "Repeater ID:" if name == "Alice" else "=== ZephCore Repeater ===",
			timeout_s=120 * WALL)
	command("Alice", f"set radio {radio_profile.params()}", "OK - reboot to apply")
	log = nodes / "Alice/console.log"
	start = len(log.read_text(errors="replace"))
	peers["Alice"].console.send("reboot")
	expect(log, "Repeater ID:", start, timeout_s=120 * WALL)
	for line in ("set name Alice", "set advert.interval 0"):
		command("Alice", line, "-> OK")
	command("Alice", "time 1788220800", "OK - clock set")
	for name in ("Hub", "Relay", "Relay2", "Bob"):
		command(name, radio_profile.tempradio(), "OK - temp params")
	if bob == "leaf":
		command("Bob", "set repeat off", "repeat is now OFF")
	# Past the 30 s NodeInfo broadcast of the Zephyr images.
	advance(max(3, 52 - wb.sim.state().now_ms / 1000))

	# Each relay can learn of the other from its flood advert, if it decodes Hub's copy.
	learned = {}
	for name, other in (("Relay", "Relay2"), ("Relay2", "Relay")):
		start = wb.sim.state().now_ms
		command(name, "advert", "OK - Advert sent")
		advance(10)
		events = [e for e in wb.events.recent(200) if e.at_ms >= start]
		sent = [e for e in events if e.kind == "tx" and e.from_ == name]
		learned[other] = any(e.kind == "rx" and e.from_ == "Hub" and e.to == other
			and e.message_id in {t.message_id for t in sent} for e in events)
	(out / "learned.json").write_text(json.dumps(learned))

	rounds = []
	for index in range(ROUNDS):
		start = wb.sim.state().now_ms
		command("Alice", "advert", "OK - Advert sent")
		advance(12)
		events = [e for e in wb.events.recent(200) if e.at_ms >= start]
		(out / f"events-{index}.json").write_text(json.dumps([asdict(e) for e in events], indent=2))
		origin, = [e for e in events if e.kind == "tx" and e.from_ == "Alice"]
		group = [e for e in events if e.message_id == origin.message_id]
		relays = sorted((e for e in group if e.kind == "tx" and e.from_ in ("Relay", "Relay2")), key=lambda e: e.at_ms)
		assert {e.from_ for e in relays} == {"Relay", "Relay2"} and len(relays) == 2
		heard = [e.at_ms for e in group if e.kind == "rx" and e.to in ("Relay", "Relay2") and e.from_ == "Hub"]
		rounds.append({"round": index, "first": relays[0].from_, "waits_ms": [e.at_ms - min(heard) for e in relays],
			"apart_ms": relays[1].at_ms - relays[0].at_ms, "airtime_ms": airtime(relays[0]),
			"bob": sum(e.kind == "rx" and e.to == "Bob" for e in group)})
		(out / "hidden.json").write_text(json.dumps(rounds, indent=2))
	assert not any(e.kind == "rx" and {e.from_, e.to} == {"Relay", "Relay2"} for e in wb.events.recent(200))
	lost = [r for r in rounds if not r["bob"]]
	overlapped = [r for r in rounds if r["apart_ms"] < r["airtime_ms"]]
	assert not lost and not overlapped, (f"Bob missed {len(lost)} and the relays overlapped in {len(overlapped)} "
		f"of {ROUNDS}; knew the other relay: {learned}")
