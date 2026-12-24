const test = require("node:test");
const assert = require("node:assert/strict");
const L = require("../../custom_builder_web/js/flasher-logic.js");
const B = require("../../custom_builder_web/js/node-backup.js");

const PRV = "a1".repeat(64);
const PUB = "b2".repeat(32);

// Replies as the firmware writes them, after the "-> " mark.
const REPEATER = {
  "get role": "> repeater",
  "get public.key": `> ${PUB}`,
  "get prv.key": `> ${PRV}`,
  "get password": "> admin pass",
  "get name": "> Cima Norte",
  "get owner.info": ">",
  "get guest.password": "> guest",
  "get radio": "> 869.618,62.5,7,6",
  "get tx": "> 22",
  "get radio.rxgain": "> on",
  "get radio.fem.rxgain": "> off",
  "get af": "> 1.00",
  "get int.thresh": "> 14",
  "get multi.acks": "> 1",
  "get cad.auto": "> on",
  "get cad.offset": "> -3",
  "get cad.busycap": "> 0 (off)",
  "get cad.ceiling": "> 15",
  "get probe.interval": "> 15",
  "get extra.sf": "9,10",
  "get rxduty": "> 0",
  "get gps duty": "> always on (0)",
  "get gps standby": "> 300",
  "gps firstfix": "> 0 (no limit)",
  "powersaving": "off",
  "get lat": "> 41.390000",
  "get lon": "> 2.170000",
  "gps": "> off, periodic (900s)",
  "gps advert": "> prefs",
  "get repeat": "> on",
  "get advert.interval": "> 0",
  "get flood.advert.interval": "> 47",
  "get flood.max": "> 64",
  "get flood.max.unscoped": "> 64",
  "get flood.max.advert": "> 8",
  "get twin.guard": "> on, 0 refused",
  "get loop.detect": "> off",
  "get path.hash.mode": "> 1",
  "get allow.read.only": "unknown config: allow.read.only",
  "get meshtimesync": "on - 2 peers\r\n a1b2 h1",
  "mt.enable": "> on",
  "mt.role": "> router",
  "mt.relay": "> essential",
  "mt.relay.opaque": "> on",
  "mt.hops": "> 7",
  "mt.nodeinfo.interval": "> 3",
  "mt.position.interval": "> 86400",
  "mt.telemetry": "> 1",
  "mt.channel": "> LongFast (default key)",
  "mt.zerohop": "> auto !a1b2c3d4 !0000beef",
  "mc.fw.drop": "> none",
  "mc.fw.gap": "> 0",
  "mc.fw.rate": "> 0",
  "mt.fw.drop": "> text 3 position 0",
  "mt.fw.gap": "> 0",
  "mt.fw.rate": "> 0",
  "mc.ping.trigger": ">",
  "mc.ping.enable": "> off",
  "mt.ping.trigger": "> !ping",
  "mt.ping.enable": "> on",
  "zc.ping.snr": "> on",
  "zc.ping.rssi": "> on",
  "zc.ping.ignore.direct": "> off",
  "zc.ping.ignore.remote": "> off",
  "mc.room.access": "> private",
  "mc.room.password": "> room",
  "mc.room.enable": "> on",
  "zc.autoshutdown": "> 3200 mV",
  "mc.regions 1": "Regions 1/2\n* F\n es F\n  cat^ F",
  "mc.regions 2": "Regions 2/2\n  mad\n $privada",
  "region default": "default scope is cat"
};

// A node that answers from the table; a command it does not know is refused.
function fakeNode(replies = {}) {
  const table = { ...REPEATER, ...replies };
  const asked = [];
  const ask = async (command, options = {}) => {
    asked.push({ command, secret: Boolean(options.secret) });
    if (table[command] === null) throw new Error(`el nodo no respondió a "${command}"`);
    const reply = L.nodeReply(`${command}\r\n  -> ${table[command] ?? `??: ${command}`}\r\n`);
    return { reply, refused: L.isErrorReply(reply) };
  };
  return { ask, asked };
}

const noQuestion = async () => assert.fail("the password must not be asked");
const collect = (replies) => B.collect(fakeNode(replies).ask, noQuestion);

test("a repeater is read into a versioned backup that warns what it holds", async () => {
  const { backup, warnings } = await collect();
  assert.deepEqual(warnings, []);
  assert.equal(backup.format, "zephtacore-node-backup");
  assert.equal(backup.version, 1);
  assert.match(backup.warning, /clave privada/);
  assert.equal(backup.role, "repeater");
  assert.equal(backup.publicKey, PUB);
  assert.equal(backup.identity.prv, PRV);
  assert.equal(backup.password, "admin pass");
  const s = backup.settings;
  assert.equal(s.name, "Cima Norte");
  assert.equal(s["owner.info"], "");
  assert.equal(s.gps, "off");
  assert.equal(s.meshtimesync, "on");
  assert.equal(s["z.mt.fw.drop"], "text position");
  assert.equal(s["z.mc.fw.drop"], "");
  assert.equal(s["z.autoshutdown"], "3200");
  assert.equal("allow.read.only" in s, false);
  assert.deepEqual(backup.regions, { lines: ["* F", " es F", "  cat^ F", "  mad", " $privada"], default: "cat" });
});

test("secrets are asked for as secrets", async () => {
  const node = fakeNode();
  await B.collect(node.ask, noQuestion);
  const secrets = node.asked.filter((a) => a.secret).map((a) => a.command);
  assert.deepEqual(secrets, ["get prv.key", "get password", "get guest.password", "get ro.password", "mc.room.password"]);
});

test("an older firmware: the password is asked for and the regions are left out", async () => {
  const node = fakeNode({ "get password": "??: password", "mc.regions 1": "Error: unknown command" });
  const { backup, warnings } = await B.collect(node.ask, async () => "typed");
  assert.equal(backup.password, "typed");
  assert.equal(backup.regions, null);
  assert.match(warnings.join(" "), /regiones/);

  const without = await B.collect(node.ask, async () => "");
  assert.equal(without.backup.password, null);
  assert.match(without.warnings.join(" "), /clave de administrador/);
});

test("settings the board does not have are left out", async () => {
  const { backup } = await collect({
    "gps": "Can't find GPS",
    "gps firstfix": "Error, gps provider not found",
    "get twin.guard": "unknown config: twin.guard",
    "zc.autoshutdown": "Error: not available on this board",
    "get meshtimesync": "not available"
  });
  for (const key of ["gps", "gps.firstfix", "twin.guard", "z.autoshutdown", "meshtimesync"]) {
    assert.equal(key in backup.settings, false, key);
  }
  const bare = await collect({
    "get extra.sf": "No extra SF configured",
    "get gps duty": "> 900",
    "gps firstfix": "> 300"
  });
  assert.equal("extra.sf" in bare.backup.settings, false);
  assert.equal(bare.backup.settings["gps.duty"], "900");
  assert.equal(bare.backup.settings["gps.firstfix"], "300");
});

test("radio, power and GPS settings are saved and set again with the words each command takes", async () => {
  const cmds = await commands();
  for (const cmd of [
    "set radio.fem.rxgain off", "set af 1.00", "set int.thresh 14", "set multi.acks 1", "set cad.auto on",
    "set cad.offset -3", "set cad.busycap 0", "set cad.ceiling 15", "set probe.interval 15", "set extra.sf 9 10",
    "set rxduty 0", "set twin.guard on", "set gps duty 0", "set gps standby 300", "gps firstfix 0"
  ]) assert.ok(cmds.includes(cmd), cmd);
  assert.ok(cmds.indexOf("set radio 869.618,62.5,7,6") < cmds.indexOf("set cad.offset -3"));
});

test("a gain the radio does not have is stored by the node and not reported", async () => {
  const { backup } = await collect();
  const refused = await B.restore(backup, async (s) => {
    const no = /rxgain|set af /.test(s.cmd);
    return { refused: no, reply: no ? "Error: unsupported" : "OK" };
  });
  assert.deepEqual(refused.map((r) => r.command), ["set af 1.00"]);
});

test("a custom Meshtastic channel is warned about and not set again", async () => {
  const { backup, warnings } = await collect({ "mt.channel": "> Privado (custom key)" });
  assert.match(warnings.join(" "), /canal Meshtastic/);
  assert.equal(B.restoreSteps(backup).some((s) => s.cmd.startsWith("mt.channel")), false);
});

test("nothing is saved from a companion, a silent node or one that withholds what a restore needs", async () => {
  await assert.rejects(collect({ "get role": "> companion" }), /repetidor y room server/);
  await assert.rejects(collect({ "get radio": "Error: nope" }), /radio/);
  await assert.rejects(collect({ "get prv.key": "??: prv.key" }), /prv\.key/);
  await assert.rejects(collect({ "get flood.max": null }), /no respondió/);
  await assert.rejects(collect({ "mc.regions 2": "Regions: page 2 of 1" }), /regiones/);
});

const commands = async (replies) => B.restoreSteps((await collect(replies)).backup).map((s) => s.cmd);

test("restore sets the values again, the identity last and then a reboot", async () => {
  const cmds = await commands();
  assert.equal(cmds[0], "set name Cima Norte");
  assert.equal(cmds[1], "set owner.info ");
  for (const cmd of [
    "set radio 869.618,62.5,7,6", "set tx 22", "gps off", "gps advert prefs", "set meshtimesync on",
    "mt.channel LongFast default", "mt.ping.trigger !ping", "mc.room.password room",
    "zc.autoshutdown 3200"
  ]) assert.ok(cmds.includes(cmd), cmd);
  assert.deepEqual(cmds.slice(-5),
    ["password admin pass", "set guest.password guest", `set prv.key ${PRV}`, "powersaving off", "reboot"]);
  assert.equal(cmds.some((c) => c.startsWith("mc.ping.trigger")), false);
});

test("read-only passwords round-trip as optional repeater settings", async () => {
  const { backup, warnings } = await collect({ "get ro.password": "> fake-read-only" });
  assert.deepEqual(warnings, []);
  assert.equal(backup.settings["ro.password"], "fake-read-only");
  const parsed = B.parseBackup(JSON.stringify(backup));
  for (const legacy of [false, true]) {
    const steps = B.restoreSteps(parsed, legacy, "repeater");
    const index = steps.findIndex((s) => s.cmd === "set ro.password fake-read-only");
    assert.ok(steps.findIndex((s) => s.cmd === "set ro.password") < steps.findIndex((s) => s.cmd === "password admin pass"));
    assert.deepEqual(steps[index], { cmd: "set ro.password fake-read-only", wait: true, secret: true, shown: "set ro.password ••••" });
    assert.ok(steps.findIndex((s) => s.cmd === "password admin pass") < index);
    assert.ok(steps.findIndex((s) => s.cmd === "set guest.password guest") < index);
    assert.ok(index < steps.findIndex((s) => s.shown === "set prv.key ••••"));
  }
  const isReadOnly = (s) => s.cmd.startsWith("set ro.password");
  const sent = [];
  assert.deepEqual(await B.restore(parsed, async (s) => {
    sent.push(s.cmd);
    return { refused: isReadOnly(s), reply: `Error: ${s.cmd}` };
  }, false, "repeater"), Array(2).fill({ command: "set ro.password ••••", reply: "" }));
  assert.equal(sent.at(-1), "reboot");

  const room = fakeNode({ "get role": "> room_server", "get ro.password": "> fake-read-only" });
  const roomBackup = (await B.collect(room.ask, noQuestion)).backup;
  assert.equal(room.asked.some((a) => a.command === "get ro.password"), false);
  assert.equal("ro.password" in roomBackup.settings, false);
  assert.equal(B.restoreSteps(parsed, false, "room_server").some(isReadOnly), false);
  assert.equal(B.restoreSteps(parsed, false, "companion").some(isReadOnly), false);
  assert.equal(B.restoreSteps({ ...parsed, role: "room_server" }, false, "repeater").some(isReadOnly), false);

  const old = await collect();
  assert.deepEqual(old.warnings, []);
  assert.equal("ro.password" in old.backup.settings, false);
  assert.equal(B.restoreSteps(B.parseBackup(JSON.stringify(old.backup))).some(isReadOnly), false);
  const off = (await collect({ "get ro.password": "> " })).backup;
  assert.equal(off.settings["ro.password"], "");
  const steps = B.restoreSteps(off);
  const clear = steps.findIndex(isReadOnly);
  assert.deepEqual(steps[clear], { cmd: "set ro.password", wait: true, secret: true, shown: "set ro.password ••••" });
  assert.ok(clear < steps.findIndex((s) => s.cmd === "password admin pass"));
  assert.equal(steps.filter(isReadOnly).length, 1);
});

test("restore rebuilds lists: firewall rules and fixed neighbours", async () => {
  const cmds = await commands();
  const from = (start) => cmds.filter((c) => c.startsWith(start));
  assert.deepEqual(from("mt.fw.drop"), ["mt.fw.drop none", "mt.fw.drop text on", "mt.fw.drop position on"]);
  assert.deepEqual(from("mc.fw.drop"), ["mc.fw.drop none"]);
  assert.deepEqual(from("mt.zerohop"), [
    "mt.zerohop auto", "mt.zerohop.clear",
    "mt.zerohop.add !a1b2c3d4", "mt.zerohop.add !0000beef"
  ]);
});

test("the room is switched on after its access and password; no room password clears it", async () => {
  const cmds = await commands({ "mc.room.password": "> (none)" });
  const at = (c) => cmds.indexOf(c);
  assert.ok(at("mc.room.access private") < at("mc.room.password clear"));
  assert.ok(at("mc.room.password clear") < at("mc.room.enable on"));
});

test("the region map is loaded without the home mark, then flags, default and home are set", async () => {
  const cmds = await commands();
  const from = cmds.indexOf("region load");
  assert.deepEqual(cmds.slice(from, cmds.indexOf("region save") + 1), [
    "region load", " es F", "  cat F", "  mad", " $privada", "",
    "region default cat",
    "region allowf *", "region allowf es", "region allowf cat", "region denyf mad", "region denyf $privada",
    "region home cat",
    "region save"
  ]);
  const steps = B.restoreSteps((await collect()).backup);
  assert.deepEqual(steps.slice(from, from + 6).map((s) => s.wait), [false, false, false, false, false, true]);
});

test("no secret is shown", async () => {
  const steps = B.restoreSteps((await collect()).backup);
  const shown = steps.map((s) => s.shown).join("\n");
  for (const secret of [PRV, "admin pass", "set guest.password guest", "mc.room.password room"]) {
    assert.equal(shown.includes(secret), false, secret);
  }
  assert.deepEqual(steps.filter((s) => s.secret).map((s) => s.shown), [
    "mc.room.password ••••", "set guest.password ••••", "password ••••", "set guest.password ••••",
    "set prv.key ••••"
  ]);
});

test("restore goes on after a refusal and reports it without secrets", async () => {
  const { backup } = await collect();
  const sent = [];
  const refused = await B.restore(backup, async (s) => {
    sent.push(s.cmd);
    const no = s.cmd === "set tx 22" || s.secret;
    return { refused: no, reply: no ? `Error: ${s.cmd}` : "OK" };
  });
  assert.equal(sent.at(-1), "reboot");
  assert.deepEqual(refused.find((r) => r.command === "set tx 22"), { command: "set tx 22", reply: "Error: set tx 22" });
  assert.equal(JSON.stringify(refused).includes(PRV), false);
});

test("a saved backup is read back; a damaged or crafted file is not", async () => {
  const { backup } = await collect();
  const text = JSON.stringify(backup, null, 2);
  assert.deepEqual(B.parseBackup(text), backup);
  const broken = (change) => {
    const copy = JSON.parse(text);
    change(copy);
    return () => B.parseBackup(JSON.stringify(copy));
  };
  assert.throws(broken((b) => (b.format = "prefs")), /no es un respaldo/);
  assert.throws(broken((b) => (b.version = 2)), /no es un respaldo/);
  assert.throws(broken((b) => (b.role = "companion")), /dañado/);
  assert.throws(broken((b) => (b.identity.prv = "abc")), /dañado/);
  assert.throws(broken((b) => (b.settings.name = "x\r\nerase")), /dañado/);
  assert.throws(broken((b) => (b.password = "")), /dañado/);
  assert.throws(broken((b) => delete b.created), /dañado/);
  assert.throws(broken((b) => delete b.settings.name), /dañado/);
  assert.throws(broken((b) => (b.regions.lines = [" a\nerase"])), /dañado/);
  assert.throws(() => B.parseBackup("not json"), SyntaxError);
});


test("the same version 1 backup restores to the connected firmware syntax", async () => {
  const { backup } = await collect();
  const modern = B.restoreSteps(backup);
  const legacy = B.restoreSteps(backup, true);
  assert.ok(modern.some((s) => s.cmd === "mt.nodeinfo.interval 3"));
  assert.ok(legacy.some((s) => s.cmd === "set z.mt.nodeinfo 3"));
  assert.ok(modern.some((s) => s.cmd === "mc.room.password room" && s.shown === "mc.room.password ••••"));
  assert.ok(legacy.some((s) => s.cmd === "set z.room.password room" && s.shown === "set z.room.password ••••"));
});

test("1.18.2 and 1.18.3 gps replies are parsed and removed backoff.multiplier backups restore cleanly", async () => {
  const oldOff = await collect({ gps: "off" });
  assert.equal(oldOff.backup.settings.gps, "off");
  const newOn = await collect({ gps: "> on, active, 7 sats 2m ago, continuous" });
  assert.equal(newOn.backup.settings.gps, "on");

  const { backup } = await collect();
  const legacyBackupJson = JSON.stringify({
    ...backup,
    settings: { ...backup.settings, "backoff.multiplier": "0.20" }
  });
  const parsed = B.parseBackup(legacyBackupJson);
  const cmds = B.restoreSteps(parsed).map((s) => s.cmd);
  assert.equal(cmds.some((c) => c.includes("backoff.multiplier")), false);
});

// A node that keeps the firmware's rule: the admin, guest and read-only passwords must differ.
async function restoreOnto(backup, held) {
  const keys = { "password ": "admin", "set guest.password ": "guest", "set ro.password": "ro" };
  const node = { ...held };
  await B.restore(backup, async (s) => {
    const prefix = Object.keys(keys).find((p) => s.cmd.startsWith(p));
    if (!prefix) return { refused: false, reply: "OK" };
    const key = keys[prefix];
    const value = s.cmd.slice(prefix.length).replace(/^ /, "");
    const refused = value !== "" && Object.keys(node).some((k) => k !== key && node[k] === value);
    if (!refused) node[key] = value;
    return { refused, reply: refused ? "Error, must differ" : "OK" };
  }, false, "repeater");
  return node;
}

test("the admin password is restored whatever shared passwords the node holds", async () => {
  const { backup } = await collect({ "get ro.password": "> reader" });
  const swapped = { admin: "password", guest: "admin pass", ro: "guest" };
  assert.deepEqual(await restoreOnto(backup, swapped), { admin: "admin pass", guest: "guest", ro: "reader" });
});

test("a backup with equal admin and guest passwords still restores the admin one", async () => {
  const { backup } = await collect({ "get guest.password": "> admin pass" });
  const node = await restoreOnto(backup, { admin: "password", guest: "", ro: "" });
  assert.equal(node.admin, "admin pass");
  assert.equal(node.guest, "");
});
