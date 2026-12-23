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

/** the page, open: { page, close }. Playwright from the project if it is there, else the machine's. */
export async function open(url, { width = 1280, height = 800, scale = 1, init = null } = {}) {
  const require = createRequire(import.meta.url);
  let playwright; try { playwright = require("playwright"); } catch { playwright = createRequire("/usr/lib/node_modules/")("playwright"); }
  const own = process.env.PLAYWRIGHT_BROWSERS_PATH && existsSync(`${process.env.PLAYWRIGHT_BROWSERS_PATH}/chromium`) ? `${process.env.PLAYWRIGHT_BROWSERS_PATH}/chromium` : undefined;
  let browser; try { browser = await playwright.chromium.launch(); } catch { browser = await playwright.chromium.launch({ executablePath: own }); }
  const page = await browser.newPage({ viewport: { width, height }, deviceScaleFactor: scale });
  if (init) await page.addInitScript(init);
  const errors = []; page.on("pageerror", (e) => errors.push(String(e)));
  await page.goto(url);
  await page.waitForFunction(() => document.querySelector("[data-synth]")?.synth);
  return { page, errors, close: () => browser.close() };
}
