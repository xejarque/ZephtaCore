"""LR1110 receive check with lab-1.19.2.patch. It transmits on the air with every probe.

    python3 lab_probe.py RX_PORT TX_PORT COUNT OUT.csv [PAUSE_S]

RX is a T1000-E companion, TX a ThinkNode M1 companion, both built with the patch. Probes alternate
MeshCore (M: sync 0x12, 32 symbols) and Meshtastic (T: sync 0x2B, 16 symbols). A probe counts only
when the receiver's driver hands over all 48 bytes intact. Needs pyserial. CSV columns:
seconds, kind, id, RX mode (1 continuous, 2 duty cycle), rx_us, sleep_us, 0x12 writes, match.
"""
import csv
import secrets
import sys
import time

import serial


def ask(port, command, timeout=20):
	port.reset_input_buffer()
	port.write((command + "\r").encode())
	end = time.monotonic() + timeout
	while time.monotonic() < end:
		line = port.readline()
		if b"  -> " in line:
			return line.split(b"  -> ", 1)[1].strip().decode(errors="replace")
	raise TimeoutError(command)


def quiet(port, command):
	try:
		return ask(port, command)
	except Exception as e:
		return f"error {e!r}"


def bank(rx):
	tag, *values = ask(rx, "bank").split()
	if tag != "RX" or len(values) != 7:
		raise ValueError(values)
	return list(map(int, values))


def probe(rx, tx, kind, number):
	before = bank(rx)
	if ask(tx, f"lab {kind}{number:03}") != "QUEUED":
		raise RuntimeError("not queued")
	end = time.monotonic() + 30
	while ask(tx, "lab") != f"LAB TX {number}":
		if time.monotonic() > end:
			raise RuntimeError("tx not done")
		time.sleep(0.1)
	time.sleep(0.25)
	after = bank(rx)
	word = 0x12 if kind == "M" else 0x2B
	ok = after[5] > before[5] and after[3:5] == [word, number]
	return [before[0], *after[1:3], after[6] - before[6], int(ok)]


def main(rx_path, tx_path, count, out, pause=3.0):
	rx, tx = serial.Serial(rx_path, 115200, timeout=0.3), serial.Serial(tx_path, 115200, timeout=0.3)
	time.sleep(0.5)
	print("rx", quiet(rx, "resets"), "| dc.restarts", quiet(rx, "get dc.restarts"), "| bank", quiet(rx, "bank"), flush=True)
	results = {"M": [0, 0], "T": [0, 0]}
	errors, number, start = 0, secrets.randbelow(255), time.monotonic()
	with open(out, "a", newline="") as f:
		writer = csv.writer(f, lineterminator="\n")
		for i in range(count):
			kind = "MT"[i % 2]
			number = number % 255 + 1
			time.sleep(pause + secrets.randbelow(200) / 1000)
			try:
				row = probe(rx, tx, kind, number)
				results[kind][0] += row[-1]
				results[kind][1] += 1
				writer.writerow([round(time.monotonic() - start, 1), kind, number, *row])
			except Exception as e:
				errors += 1
				writer.writerow([round(time.monotonic() - start, 1), kind, number, "error", repr(e)])
			f.flush()
			if (i + 1) % 20 == 0 or i + 1 == count:
				print(f"{i + 1}/{count} M {results['M'][0]}/{results['M'][1]} T {results['T'][0]}/{results['T'][1]}"
				      f" errors {errors} | {quiet(rx, 'resets')} | dc.restarts {quiet(rx, 'get dc.restarts')}", flush=True)


if __name__ == "__main__":
	if len(sys.argv) < 5:
		sys.exit(__doc__)
	main(*sys.argv[1:3], int(sys.argv[3]), sys.argv[4], *map(float, sys.argv[5:6]))
