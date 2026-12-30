// Flasheador web: copia de seguridad, instalar, actualizar y restaurar.
// Todo ocurre en el navegador; ningun archivo sale del PC.
import { ESPLoader, Transport } from "esptool-js";
import { md5 } from "js-md5";

const NAME = "zum-gw-walkiefleet";
const FLASH = 4 * 1024 * 1024;
const APP = 0x10000;
const PARTITIONS = [0x8000, 0xc00];
const CHUNK = 256 * 1024;
const $ = (id) => document.getElementById(id);

const firmware = Uint8Array.from(atob($("firmware").textContent.trim()), (c) => c.charCodeAt(0));
let loader, transport, board, busy = false, saved = false;

const text = (bytes) => new TextDecoder().decode(bytes).split("\0")[0];

/** Nombre y version del programa (esp_app_desc_t), o null. */
function program(bytes) {
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (v.getUint32(0, true) !== 0xabcd5432) return null;
  return { version: text(bytes.subarray(16, 48)), name: text(bytes.subarray(48, 80)) };
}

function say(message, kind = "") {
  $("said").textContent = message;
  $("said").className = kind;
}

function progress(label, done, total) {
  $("bar").hidden = false;
  $("bar").value = total ? done / total : 0;
  say(`${label}: ${Math.floor((100 * done) / total)} %`);
}

function explain(e) {
  const m = String(e?.message || e);
  if (/open|access|in use/i.test(m)) return "No se pudo abrir el puerto. Cierra cualquier consola o programa que lo use y prueba otra vez.";
  if (/connect|timeout|sync|Timed out|No serial data/i.test(m)) return "La placa no responde. Desconecta el USB, vuelve a conectarlo y prueba otra vez.";
  if (/lost|disconnected|break/i.test(m)) return "Se perdió la conexión USB. Vuelve a conectar la placa y repite el paso: se puede empezar de nuevo sin problema.";
  return "Algo falló: " + m;
}

function refresh() {
  const on = !!board && !busy;
  $("connect").hidden = !!board;
  $("connect").disabled = busy;
  $("work").hidden = !board;
  if (!board) return;
  const safe = board.ours || saved || $("have").checked;
  $("backup").disabled = !on;
  $("install").disabled = !on || !safe;
  $("update").disabled = !on;
  $("restore").disabled = !on || !$("file").files.length;
  $("update").hidden = !board.updatable;
  $("install").className = board.updatable ? "plain" : "";
  $("need").hidden = board.ours || saved;
}

/** Hace un trabajo con la placa ocupada, y avisa si se intenta cerrar. */
async function work(task) {
  if (busy) return;
  busy = true;
  refresh();
  let lock;
  try {
    lock = await navigator.wakeLock?.request("screen").catch(() => null);
    await task();
  } catch (e) {
    console.error(e);
    if (e?.name !== "NotFoundError") {
      say(explain(e), "bad");
      await release();
    }
  } finally {
    busy = false;
    $("bar").hidden = true;
    lock?.release();
    refresh();
  }
}
window.addEventListener("beforeunload", (e) => busy && e.preventDefault());

async function release() {
  board = null;
  const limit = new Promise((done) => setTimeout(done, 3000));
  try {
    await Promise.race([transport?.disconnect(), limit]);   // no quedarse esperando
  } catch { /* ya estaba suelta */ }
}

/** Lee por tramos y compara cada uno con la suma que calcula el chip. */
async function read(address, size, label) {
  const out = new Uint8Array(size);
  for (let at = 0; at < size; at += CHUNK) {
    const n = Math.min(CHUNK, size - at);
    for (let attempt = 1; ; attempt++) {
      const part = await loader.readFlash(address + at, n, (_, got) => label && progress(label, at + got, size));
      if (part.length === n && md5(part) === (await loader.flashMd5sum(address + at, n))) {
        out.set(part, at);
        break;
      }
      if (attempt === 3) throw new Error("la lectura no coincide con la placa");
    }
  }
  return out;
}

async function write(address, data, label, eraseAll = false) {
  await loader.writeFlash({
    fileArray: [{ address, data }], flashMode: "keep", flashFreq: "keep", flashSize: "keep",
    eraseAll, compress: true, calculateMD5Hash: (image) => md5(image),
    reportProgress: (_, done, total) => progress(label, done, total),
  });
}

async function finish(message) {
  // reinicio automatico para que arranque con el firmware nuevo
  try { await loader.after("hard_reset"); } catch (e) { console.warn(e); }
  const nap = (ms) => new Promise((r) => setTimeout(r, ms));
  try {                                   // refuerzo del reset por DTR/RTS
    await transport.setDTR(false); await transport.setRTS(true);
    await nap(120);
    await transport.setDTR(true); await transport.setRTS(false);
    await nap(120);
    await transport.setDTR(false);
  } catch (e) { console.warn(e); }
  await release();
  say(message, "ok");
}

async function connect() {
  const port = await navigator.serial.requestPort();
  say("Conectando…");
  transport = new Transport(port, false);
  const quiet = { clean() {}, write() {}, writeLine(t) { console.log(t); } };
  loader = new ESPLoader({ transport, baudrate: 460800, romBaudrate: 115200, terminal: quiet });
  await loader.main();
  const chip = loader.chip.CHIP_NAME;
  const mac = (await loader.chip.readMac(loader)).replace(/[^0-9a-f]/gi, "").toLowerCase();
  const size = await loader.detectFlashSize();
  if (chip !== "ESP32" || size !== "4MB") {
    await release();
    say(`Esta placa no es una ZUM AMBE: tiene un ${chip} con ${size} de memoria. No he cambiado nada.`, "bad");
    return;
  }
  const now = program(await read(APP + 0x20, 256));
  const ours = now?.name === NAME;
  const [at, n] = PARTITIONS;
  const updatable = ours && (await loader.flashMd5sum(at, n)) === md5(firmware.subarray(at, at + n));
  board = { mac, ours, updatable };
  $("now").textContent = ours ? `${NAME} ${now.version}` : "otro (el original, si no lo has cambiado)";
  $("mac").textContent = mac.match(/../g).join(":");
  $("copyof").textContent = ours
    ? "Esta placa ya tiene Zum-GW-Walkiefleet: la copia guardará el firmware con tus ajustes, no el original de ZUM Radio."
    : "Guarda en este PC todo lo que tiene la placa ahora. Es lo que necesitarás para volver atrás.";
  say("Placa conectada.", "ok");
}

async function backup() {
  const data = await read(0, FLASH, "Leyendo la placa");
  const name = `${board.ours ? "copia-zum-gw-walkiefleet" : "zum-original"}-${board.mac}.bin`;
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([data], { type: "application/octet-stream" }));
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 60000);
  saved = saved || !board.ours;
  say(`Copia comprobada: ${name}. Mira que esté en tus descargas y no la compartas: puede llevar la clave de tu wifi.`, "ok");
}

async function install() {
  if (board.ours && !confirm("Se borrarán los ajustes y el teléfono emparejado. ¿Instalar desde cero?")) return;
  await write(0, firmware, "Instalando");
  await finish("Instalado. Conecta el cable de red (o, sin cable, la placa abre el WiFi \u2018Zum-GW-Walkiefleet\u2019 para configurarla). La pantalla muestra la direcci\u00f3n IP; \u00e1brela en el navegador y entra con la contrase\u00f1a 12345678.");
}

async function update() {
  await write(APP, firmware.subarray(APP), "Actualizando");
  await finish("Actualizado. Conserva los ajustes y el teléfono emparejado.");
}

function crc32(bytes) {
  let c = -1;
  for (const b of bytes) {
    c ^= b;
    for (let i = 0; i < 8; i++) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
  }
  return ~c >>> 0;
}

/** Saca de un zip el .bin del firmware, y comprueba su suma. Null si no hay. */
async function unzip(zip) {
  const v = new DataView(zip.buffer, zip.byteOffset, zip.byteLength);
  let end = zip.length - 22;
  while (end >= 0 && v.getUint32(end, true) !== 0x06054b50) end--;
  if (end < 0) return null;
  let at = v.getUint32(end + 16, true);
  for (let left = v.getUint16(end + 10, true); left && v.getUint32(at, true) === 0x02014b50; left--) {
    const name = v.getUint16(at + 28, true);
    const size = v.getUint32(at + 24, true);
    const file = text(zip.subarray(at + 46, at + 46 + name));
    if (/\.bin$/i.test(file) && !/(^|\/)(\._|__MACOSX)/.test(file) && size > APP && size <= FLASH) {
      const from = v.getUint32(at + 42, true);
      const start = from + 30 + v.getUint16(from + 26, true) + v.getUint16(from + 28, true);
      const packed = zip.subarray(start, start + v.getUint32(at + 20, true));
      const data = v.getUint16(at + 10, true) === 0 ? packed : new Uint8Array(await new Response(
        new Blob([packed]).stream().pipeThrough(new DecompressionStream("deflate-raw"))).arrayBuffer());
      return data.length === size && crc32(data) === v.getUint32(at + 16, true) ? data : null;
    }
    at += 46 + name + v.getUint16(at + 30, true) + v.getUint16(at + 32, true);
  }
  return null;
}

async function restore() {
  const file = $("file").files[0];
  let data = new Uint8Array(await file.arrayBuffer());
  const zipped = data[0] === 0x50 && data[1] === 0x4b;
  if (zipped) {
    data = await unzip(data).catch(() => null);
    if (!data) {
      say("Ese zip está dañado o no trae el firmware. Descárgalo otra vez. No he cambiado nada.", "bad");
      return;
    }
  }
  // una copia de toda la memoria, o el .bin original, que empieza en 0
  const copy = data.length === FLASH && data[0x1000] === 0xe9;
  const image = data.length > APP && data.length < FLASH && data[0x1000] === 0xe9 &&
    data[0x8000] === 0xaa && data[0x8001] === 0x50;
  if (!copy && !image) {
    say("Ese archivo no sirve: elige tu copia, o el zip o el .bin original. No he cambiado nada.", "bad");
    return;
  }
  const other = /-([0-9a-f]{12})\b/i.exec(file.name)?.[1].toLowerCase();
  if (program(data.subarray(APP + 0x20, APP + 0x120))?.name === NAME &&
      !confirm("Este archivo es de bt-gateway, no del firmware original. ¿Grabarlo?")) return;
  if (other && other !== board.mac && !confirm("Esta copia es de otra placa. ¿Grabarla de todos modos?")) return;
  if (image) say("Borrando la placa…");
  await write(0, data, "Restaurando", image);
  await finish(copy && !zipped ? "Restaurado: la placa vuelve a estar como en la copia."
    : "Restaurado el firmware de ese archivo. Tendrás que configurarlo de nuevo.");
}

if (!("serial" in navigator)) {
  $("connect").hidden = true;
  say("Este navegador no puede usar el USB. Abre esta página con Chrome o Edge en un PC.", "bad");
}
for (const [id, task] of Object.entries({ connect, backup, install, update, restore })) {
  $(id).addEventListener("click", () => work(task));
}
$("have").addEventListener("change", refresh);
$("file").addEventListener("change", refresh);
navigator.serial?.addEventListener("disconnect", () => {
  if (board && !busy) {
    board = null;
    say("Se desconectó la placa.");
    refresh();
  }
});
