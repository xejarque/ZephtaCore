/**
 * "Respaldo del nodo" of the flasher: saves the backup of the node on the serial port and restores
 * one from a file. node-backup.js knows what is read and sent; this file drives the page.
 */
function initFlasherBackup() {
  const t = window.ZephtaSite?.t ?? ((es) => es);
  const section = document.getElementById("backupSection");
  const saveButton = document.getElementById("btnBackupSave");
  const pickButton = document.getElementById("btnBackupPick");
  const fileInput = document.getElementById("backupFileInput");
  const restoreButton = document.getElementById("btnBackupRestore");
  const status = document.getElementById("backupStatus");
  if (!section) return;

  // A node takes a line without answering it ("region load" rows) well within this.
  const NO_REPLY_PAUSE_MS = 100;
  // A reply may wait for a flash write.
  const REPLY_TIMEOUT_MS = 5000;

  // Flashing and sending settings use the same serial port as a backup.
  const FLASH_CONTROLS = ["btnUnifiedFlash", "btnInjectOnly", "btnNextStep", "flasherBoardSelect", "flasherRoleSelect"];

  let loaded = null;
  let busy = false;

  const say = (text) => (status.textContent = text);

  async function answerTo(command, options) {
    const reply = await window.ZephtacoreSerial.sendCommandAndWait(command, { timeoutMs: REPLY_TIMEOUT_MS, ...options });
    const name = options.secret || command;
    if (!reply.sent) throw new Error(t(`no se pudo enviar "${name}"`, `could not send "${name}"`));
    if (reply.timedOut) throw new Error(t(`el nodo no respondió a "${name}"`, `the node did not respond to "${name}"`));
    return { reply: reply.text, refused: window.ZephtacoreLogic.isErrorReply(reply.text) };
  }

  const ask = (command, { secret } = {}) => answerTo(command, { secret: secret ? command : "" });

  async function send(step) {
    if (step.wait) return answerTo(step.cmd, step.secret ? { secret: step.shown } : { raw: true });
    if (!(await window.ZephtacoreSerial.writeLine(step.cmd, step.shown))) {
      throw new Error(t(`no se pudo enviar "${step.shown}"`, `could not send "${step.shown}"`));
    }
    await new Promise((resolve) => setTimeout(resolve, NO_REPLY_PAUSE_MS));
    return { reply: "", refused: false };
  }

  const askPassword = () =>
    window.prompt("El firmware de este nodo no permite leer la clave de administrador. Escríbela para guardarla en el respaldo (vacío: no se guarda).");

  // Runs task on the node and leaves the serial port as it was: flashing needs it closed. The port
  // is asked for first, because the browser only allows that right after the click.
  async function onNode(task) {
    const consoleSection = document.getElementById("consoleSection");
    if (consoleSection) consoleSection.open = true;
    const serial = window.ZephtacoreSerial;
    const wasConnected = serial.isConnected();
    if (!(await serial.connect())) return;
    try {
      await task();
    } finally {
      if (!wasConnected) await serial.disconnect();
    }
  }

  // One exchange with the node at a time: its replies are matched to commands by order.
  async function alone(task) {
    if (busy) return;
    busy = true;
    try {
      const controls = FLASH_CONTROLS.map((id) => document.getElementById(id));
      await window.ZephtacoreLogic.withDisabled(controls, task);
    } finally {
      busy = false;
    }
  }

  function fileName(backup) {
    const name = backup.settings.name.replace(/[^\w-]+/g, "_");
    return `zephtacore-respaldo-${name}-${backup.created.slice(0, 10)}.json`;
  }

  function download(name, text) {
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([text], { type: "application/json" }));
    link.download = name;
    link.click();
  }

  const usesLegacyCommands = async () => (await ask("zc.info")).refused;

  async function save() {
    say(t("Leyendo el nodo, no lo desconectes...", "Reading the node. Keep the cable connected…"));
    try {
      const { backup, warnings } = await window.ZephtacoreBackup.collect(ask, askPassword, await usesLegacyCommands());
      download(fileName(backup), JSON.stringify(backup, null, 2));
      say([t(`Respaldo guardado en "${fileName(backup)}".`, `Backup saved to "${fileName(backup)}".`), ...warnings].join(" "));
    } catch (err) {
      say(t(`No se ha guardado ningún respaldo: ${err.message}.`, `Backup was not saved: ${err.message}.`));
    }
  }

  async function pick(file) {
    loaded = null;
    restoreButton.style.display = "none";
    try {
      loaded = window.ZephtacoreBackup.parseBackup(await file.text());
    } catch (err) {
      say(t(`No se puede usar "${file.name}": ${err.message}.`, `Could not load "${file.name}": ${err.message}.`));
      return;
    }
    restoreButton.style.display = "";
    say(t(`Cargado el respaldo de "${loaded.settings.name}" (${loaded.role}, ${loaded.created.slice(0, 10)}).`, `Loaded the backup of "${loaded.settings.name}" (${loaded.role}, ${loaded.created.slice(0, 10)}).`));
  }

  function confirmation(backup, nodeRole) {
    const lines = [
      t(`Se va a restaurar "${backup.settings.name}" en el nodo conectado.`, `Restore the backup for "${backup.settings.name}" to the connected node?`),
      t("Sustituye su identidad, sus claves y sus ajustes, y lo reinicia.", "This replaces the node identity, keys and settings, then restarts the node.")
    ];
    if (nodeRole !== backup.role) lines.push(t(`Atención: el nodo es ${nodeRole} y el respaldo es de ${backup.role}.`, `The connected node is ${nodeRole} and the backup was made on ${backup.role}.`));
    lines.push(t("No dejes encendidos a la vez dos nodos con la misma identidad.", "Keep only one node with this identity powered on at a time."));
    return lines.join("\n\n");
  }

  function summary(refused) {
    if (!refused.length) return t("Respaldo restaurado. El nodo se reinicia.", "Backup restored. The node is restarting.");
    const list = refused.map((r) => (r.reply ? `${r.command} (${r.reply})` : r.command)).join("; ");
    const identity = refused.some((r) => r.command.startsWith("set prv.key")) ? t("La identidad NO se ha restaurado. ", "The identity was not restored. ") : "";
    return t(`${identity}El nodo se reinicia. Rechazó: ${list}.`, `${identity}The node is restarting. It refused: ${list}.`);
  }

  async function restore() {
    try {
      const nodeRole = (await ask("get role")).reply.replace(/^>\s*/, "");
      if (!["repeater", "room_server"].includes(nodeRole)) {
        say(t(`No se ha enviado nada: el nodo conectado es ${nodeRole}, y el respaldo es para repetidor o room server.`, `Nothing was sent. The connected node is ${nodeRole}. Backups are for repeaters and room servers.`));
        return;
      }
      if (!window.confirm(confirmation(loaded, nodeRole))) return;
      say(t("Restaurando, no desconectes el nodo...", "Restoring. Keep the node connected…"));
      say(summary(await window.ZephtacoreBackup.restore(loaded, send, await usesLegacyCommands(), nodeRole)));
    } catch (err) {
      say(t(`Restauración interrumpida: ${err.message}. El nodo puede haber quedado a medias: vuelve a restaurar.`, `Restore interrupted: ${err.message}. It may be incomplete. Run the restore again.`));
    }
  }

  saveButton.addEventListener("click", () => alone(() => onNode(save)));
  pickButton.addEventListener("click", () => fileInput.click());
  fileInput.addEventListener("change", () => {
    const [file] = fileInput.files;
    // Cleared so that choosing the same file again is a change.
    fileInput.value = "";
    if (file) return alone(() => pick(file));
    return undefined;
  });
  restoreButton.addEventListener("click", () => alone(() => onNode(restore)));

  // The Builder links here.
  if (window.location && window.location.hash === "#backupSection") section.open = true;
}

if (document.readyState === "loading") {
  document.addEventListener("DOMContentLoaded", initFlasherBackup);
} else {
  initFlasherBackup();
}
