#!/bin/bash
# Crea docs/index.html: el flasheador web en un solo archivo, con el firmware
# dentro. Hace falta Node, y haber compilado antes con ./compilar.sh zum
set -euo pipefail
cd "$(dirname "$0")"
version=$(sed -n 's/.*PROJECT_VER "\(.*\)".*/\1/p' ../CMakeLists.txt)
[[ -d node_modules ]] || npm ci --no-audit --no-fund
npx esbuild flasher.js --bundle --minify --format=iife --target=chrome100 \
    --legal-comments=inline --outfile=node_modules/salida.js
VERSION=$version node -e '
const fs = require("fs");
const v = process.env.VERSION;
const bin = fs.readFileSync(`../firmware/bt-gateway-esp32-${v}-zum.bin`);
const script = fs.readFileSync("node_modules/salida.js", "utf8").replace(/<\/(script)/gi, "<\\/$1");
const page = fs.readFileSync("pagina.html", "utf8")
    .replace("@VERSION@", () => v)
    .replace("@FIRMWARE@", () => bin.toString("base64"))
    .replace("@SCRIPT@", () => script);
fs.mkdirSync("../docs", { recursive: true });
fs.writeFileSync("../docs/index.html", page);
console.log(`docs/index.html: version ${v}, ${(page.length / 1e6).toFixed(1)} MB`);
'
touch ../docs/.nojekyll
