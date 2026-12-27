"""Compile the RX boost and packet read functions of the radio drivers, and the adapter's
setRxBoost(), against fake buses.

Usage: ztc_extract_lr_rx.py <lr11xx_lora.c> <lr20xx_lora.c> <0003 patch> <LoRaRadio.cpp> <build dir>
"""
import sys
from pathlib import Path

from extract_sx126x_helpers import extract, functions

lr11xx, lr20xx, sx126x, adapter, build = map(Path, sys.argv[1:])
(build / "ztc_lr11_rx.inc").write_text(functions(lr11xx.read_text(), (
    "lr11xx_status", "op_is_rx", "lr11xx_rx_boost_sync", "lr11xx_rx_start", "lr11xx_rx_duty_cycle_start",
    "lr11xx_rx_read", "lr11xx_set_rx_boost")), encoding="utf-8")
(build / "ztc_lr20_rx.inc").write_text(functions(lr20xx.read_text(), (
    "op_is_rx", "lr20xx_set_rx_path", "lr20xx_rx_rearm_prep", "lr20xx_rx_read", "lr20xx_set_rx_boost")),
    encoding="utf-8")
(build / "ztc_sx_boost.inc").write_text(extract(sx126x.read_text(), ("sx126x_set_rx_boost",)), encoding="utf-8")
(build / "ztc_adapter_boost.inc").write_text(functions(adapter.read_text(), (r"LoRaRadio::setRxBoost",)),
                                             encoding="utf-8")
