// The web version in a headless browser, for the scripts that read it: a small server for web/, and the page opened.
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { existsSync } from "node:fs";
import { basename, extname, join, normalize } from "node:path";
import { fileURLToPath } from "node:url";
import { createRequire } from "node:module";

export const ROOT = fileURLToPath(new URL("..", import.meta.url));
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".json": "application/json", ".woff2": "font/woff2", ".webp": "image/webp" };

/** `byName`: folders searched by a file's name alone when the path leads nowhere, as the plugin serves its window's files */
export async function serve(dir = join(ROOT, "web"), byName = []) {
  const server = createServer(async (req, res) => {
    const path = normalize(decodeURIComponent(new URL(req.url, "http://x").pathname)).replace(/^([/\\])+/, "") || "index.html";
    for (const file of [join(dir, path), ...byName.map((d) => join(d, basename(path)))]) {
      try {
        const body = await readFile(file);
        res.writeHead(200, { "content-type": TYPES[extname(path)] ?? "application/octet-stream" }); res.end(body); return;
      } catch { /* the next place */ }
    }
    res.writeHead(404); res.end();
  });
  await new Promise((done) => server.listen(0, "127.0.0.1", done));
  return { url: `http://127.0.0.1:${server.address().port}/`, close: () => server.close() };
}

/** The plugin's page as an iPad or iPhone gets it: the edits plugin/src/Editor.cpp makes there (its function page),
 *  read from that file and made here. { html, missed }: missed lists the edits that found nothing to replace. */
export async function iosPage() {
  const cpp = await readFile(join(ROOT, "plugin/src/Editor.cpp"), "utf8"), lit = String.raw`((?:"(?:[^"\\]|\\.)*"\s*)+)`;
  const text = (s) => [...s.matchAll(/"((?:[^"\\]|\\.)*)"/g)].map((m) => JSON.parse(`"${m[1]}"`)).join("");
  let html = await readFile(join(ROOT, "plugin/ui/index.html"), "utf8"); const missed = [];
  for (const m of cpp.matchAll(new RegExp(String.raw`html = html\.replace\(${lit},\s*${lit}\);`, "g"))) {
    const from = text(m[1]), to = text(m[2]);
    if (!html.includes(from)) missed.push(from);
    html = html.replaceAll(from, to);
  }
  return { html, missed };
}

/** the page, open: { page, errors, requests, close }. Playwright from the project if it is there, else the machine's.
 *  `touch`: a screen for fingers. `ios`: the plugin's page as an iPad or iPhone gets it (iosPage). */
export async function open(url, { width = 1280, height = 800, scale = 1, init = null, touch = false, ios = false } = {}) {
  const require = createRequire(import.meta.url);
  let playwright; try { playwright = require("playwright"); } catch { playwright = createRequire("/usr/lib/node_modules/")("playwright"); }
  const own = process.env.PLAYWRIGHT_BROWSERS_PATH && existsSync(`${process.env.PLAYWRIGHT_BROWSERS_PATH}/chromium`) ? `${process.env.PLAYWRIGHT_BROWSERS_PATH}/chromium` : undefined;
  let browser; try { browser = await playwright.chromium.launch(); } catch { browser = await playwright.chromium.launch({ executablePath: own }); }
  const page = await browser.newPage({ viewport: { width, height }, deviceScaleFactor: scale, hasTouch: touch });
  if (init) await page.addInitScript(init);
  if (ios) { const { html } = await iosPage(); await page.route("**/plugin/ui/index.html", (r) => r.fulfill({ contentType: "text/html; charset=utf-8", body: html })); }
  const errors = []; page.on("pageerror", (e) => errors.push(String(e)));
  const requests = []; page.on("request", (r) => requests.push(r.url()));      // every address the page asked for, from its first
  await page.goto(url);
  await page.waitForFunction(() => document.querySelector("[data-synth]")?.synth);
  return { page, errors, requests, close: () => browser.close() };
}
