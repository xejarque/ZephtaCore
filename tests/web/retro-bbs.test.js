const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const SOURCE = fs.readFileSync(path.join(__dirname, "../../zephcore/tools/retro_bbs_web/app.js"), "utf8");
const BBS = "b0b1b2b3b4b5";
const OTHER = "c0c1c2c3c4c5";
const bytes = (hex) => Uint8Array.from(hex.match(/../g), (h) => parseInt(h, 16));
const tick = () => new Promise((r) => setTimeout(r, 0));

function element() {
  return {
    textContent: "", innerHTML: "", value: "", className: "", dataset: {}, options: [], children: [],
    classList: { add() {}, remove() {}, toggle() {} },
    appendChild(c) { this.children.push(c); },
    addEventListener() {},
    click() { return this.onclick && this.onclick(); }
  };
}

// Runs the page against a minimal DOM and a companion on a fake serial port. answer(text) gives
// the BBS's reply to each text sent to it.
async function connect(answer = () => null) {
  const els = {};
  const sent = [];
  const chunks = [];
  let wake = null;
  const push = (frame) => {
    chunks.push(Uint8Array.of(0x3e, frame.length & 0xff, frame.length >> 8, ...frame));
    if (wake) wake();
  };
  const v3 = (pk, text) => push(Uint8Array.of(0x10, 48, 0, 0, ...bytes(pk), 0xff, 0, 1, 2, 3, 4,
    ...new TextEncoder().encode(text)));
  const contact = (pk) => {
    const f = new Uint8Array(148);
    f[0] = 0x03;
    f.set(bytes(pk), 1);
    f[33] = 1;
    f.set(new TextEncoder().encode("node"), 100);
    push(f);
  };
  const port = {
    async open() {},
    writable: { getWriter: () => ({ async write(pkt) {
      const f = pkt.slice(3);
      if (f[0] !== 0x02) return;
      const text = new TextDecoder().decode(f.slice(13));
      sent.push(text);
      const reply = answer(text);
      if (reply) v3(BBS, reply);
    } }) },
    readable: { getReader: () => ({ async read() {
      while (!chunks.length) await new Promise((r) => { wake = r; });
      return { value: chunks.shift(), done: false };
    } }) }
  };
  const ctx = {
    document: {
      body: element(),
      getElementById: (id) => (els[id] ||= element()),
      createElement: element,
      querySelectorAll: () => []
    },
    navigator: { serial: { requestPort: async () => port } },
    TextEncoder, TextDecoder, btoa, atob, console,
    // Answers come at once: a wait that is not cleared must not keep the test alive.
    setTimeout: (fn, ms, ...a) => { const t = setTimeout(fn, ms, ...a); t.unref(); return t; },
    clearTimeout
  };
  ctx.window = ctx;
  vm.runInNewContext(SOURCE, ctx);
  els["btn-sound"].click();
  els["btn-serial"].click();
  await tick();
  contact(BBS);
  contact(OTHER);
  await tick();
  assert.equal(els["sel-target"].value, BBS);
  const log = (id) => els[id].children.map((c) => c.textContent);
  return { els, sent, v3, log, title: () => els["lbl-game-title"]?.textContent || "" };
}

const CHESS = "c;7;0;w;-;rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
const CHECKERS = "k;9;0;w;b;-;wwwwwwwwwwww........bbbbbbbbbbbb";

test("a V3 text is shown without the last byte of its timestamp", async () => {
  const p = await connect();
  p.v3(OTHER, "hola");
  await tick();
  assert.ok(p.log("terminal-log").some((l) => l.endsWith("] hola")), p.log("terminal-log").join("\n"));
});

test("a V3 reply of the BBS resolves the request it answers", async () => {
  const p = await connect((t) => (t.startsWith("@B1:HELLO:") ? `@B1:OK:${t.split(":")[2]}:1/1:n=Hill;lang=es;mail=3` : null));
  await p.els["btn-hello"].onclick();
  assert.equal(p.els["st-bbs"].textContent, "BBS: Hill (es)");
});

test("only the selected BBS answers a request or changes the game", async () => {
  const p = await connect();
  p.v3(OTHER, `@B1:OK:1:1/1:${CHESS}`);
  await tick();
  assert.equal(p.title(), "");
  const hello = p.els["btn-hello"].onclick();
  await tick();
  p.v3(OTHER, "@B1:OK:1:1/1:n=Fake;lang=es");
  await tick();
  assert.equal(p.els["st-bbs"], undefined);  // the page has not touched its status bar
  p.v3(BBS, "@B1:OK:1:1/1:n=Hill;lang=es");
  await hello;
  assert.equal(p.els["st-bbs"].textContent, "BBS: Hill (es)");
  p.v3(BBS, `@B1:OK:x:1/1:${CHESS}`);
  await tick();
  assert.equal(p.title(), "Chess #7");
});

test("a game with missing fields is ignored and the page goes on", async () => {
  const p = await connect();
  for (const bad of ["k;9", "k;9;0;w;-", "k;9;0;w;b;-;ww", "k;x;0;w;b;-;" + ".".repeat(32), "k;9;0;;-;" + ".".repeat(32),
    "c;7;0;w;-", "c;7;0;w;-;", "c;7;0;w;-;8/8 w", "c;7;0;;-;8/8/8/8/8/8/8/8 w"]) {
    p.v3(BBS, `@B1:OK:x:1/1:${bad}`);
    await tick();
    assert.equal(p.title(), "", bad);
  }
  p.v3(BBS, `@B1:OK:x:1/1:${CHECKERS}`);
  await tick();
  assert.equal(p.title(), "Checkers #9");
  p.v3(BBS, "@B1:OK:x:1/1:k;9;0;b;c3-d4;" + "w".repeat(32));
  await tick();
  assert.match(p.els["lbl-game-meta"].textContent, /Turn: B \| You: B \| Last: c3-d4/);
  assert.ok(!p.log("terminal-log").some((l) => l.includes("Serial stopped")));
});
