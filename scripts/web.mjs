// The web version in a headless browser, for the scripts that read it: a small server for web/, and the page opened.
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { existsSync } from "node:fs";
import { extname, join, normalize } from "node:path";
import { fileURLToPath } from "node:url";
import { createRequire } from "node:module";

export const ROOT = fileURLToPath(new URL("..", import.meta.url));
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".json": "application/json", ".woff2": "font/woff2", ".webp": "image/webp" };

export async function serve(dir = join(ROOT, "web")) {
  const server = createServer(async (req, res) => {
    const path = normalize(decodeURIComponent(new URL(req.url, "http://x").pathname)).replace(/^([/\\])+/, "");
    try {
      const body = await readFile(join(dir, path || "index.html"));
      res.writeHead(200, { "content-type": TYPES[extname(path || "index.html")] ?? "application/octet-stream" }); res.end(body);
    } catch { res.writeHead(404); res.end(); }
  });
  await new Promise((done) => server.listen(0, "127.0.0.1", done));
  return { url: `http://127.0.0.1:${server.address().port}/`, close: () => server.close() };
}

/** the page, open: { page, close }. Playwright from the project if it is there, else the machine's. */
export async function open(url, { width = 1280, height = 800, init = null } = {}) {
  const require = createRequire(import.meta.url);
  let playwright; try { playwright = require("playwright"); } catch { playwright = createRequire("/usr/lib/node_modules/")("playwright"); }
  const own = process.env.PLAYWRIGHT_BROWSERS_PATH && existsSync(`${process.env.PLAYWRIGHT_BROWSERS_PATH}/chromium`) ? `${process.env.PLAYWRIGHT_BROWSERS_PATH}/chromium` : undefined;
  let browser; try { browser = await playwright.chromium.launch(); } catch { browser = await playwright.chromium.launch({ executablePath: own }); }
  const page = await browser.newPage({ viewport: { width, height } });
  if (init) await page.addInitScript(init);
  const errors = []; page.on("pageerror", (e) => errors.push(String(e)));
  await page.goto(url);
  await page.waitForFunction(() => document.querySelector("[data-synth]")?.synth);
  return { page, errors, close: () => browser.close() };
}
