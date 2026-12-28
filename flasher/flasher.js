// Flasheador web: copia de seguridad, instalar, actualizar y restaurar.
// Todo ocurre en el navegador; ningun archivo sale del PC.
import { ESPLoader, Transport } from "esptool-js";
import { md5 } from "js-md5";

const NAME = "bt-gateway-esp32";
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
  await loader.after("hard_reset");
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
    ? "Esta placa ya tiene bt-gateway: la copia guardará bt-gateway con tus ajustes, no el firmware original."
    : "Guarda en este PC todo lo que tiene la placa ahora. Es lo que necesitarás para volver atrás.";
  say("Placa conectada.", "ok");
}

async function backup() {
  const data = await read(0, FLASH, "Leyendo la placa");
  const name = `${board.ours ? "copia-bt-gateway" : "zum-original"}-${board.mac}.bin`;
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
  await finish("Instalado. Conecta el cable de red: la pantalla muestra la dirección de la placa (o búscala en tu router). Ábrela en el navegador; la contraseña es 12345678.");
}

async function update() {
  await write(APP, firmware.subarray(APP), "Actualizando");
  await finish("Actualizado. Conserva los ajustes y el teléfono emparejado.");
}

async function restore() {
  const file = $("file").files[0];
  const data = new Uint8Array(await file.arrayBuffer());
  // una copia de toda la memoria, o el .bin de ZUM Radio, que empieza en 0
  const copy = data.length === FLASH && data[0x1000] === 0xe9;
  const image = data.length > APP && data.length < FLASH && data[0x1000] === 0xe9 &&
    data[0x8000] === 0xaa && data[0x8001] === 0x50;
  if (!copy && !image) {
    say("Ese archivo no sirve: elige tu copia o el .bin original de ZUM Radio, ya descomprimido. No he cambiado nada.", "bad");
    return;
  }
  const other = /-([0-9a-f]{12})\b/i.exec(file.name)?.[1].toLowerCase();
  if (program(data.subarray(APP + 0x20, APP + 0x120))?.name === NAME &&
      !confirm("Este archivo es de bt-gateway, no del firmware original. ¿Grabarlo?")) return;
  if (other && other !== board.mac && !confirm("Esta copia es de otra placa. ¿Grabarla de todos modos?")) return;
  if (image) say("Borrando la placa…");
  await write(0, data, "Restaurando", image);
  await finish(copy ? "Restaurado: la placa vuelve a estar como en la copia."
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
