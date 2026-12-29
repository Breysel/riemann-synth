// The iPhone and iPad app's icon: renders the drawings in plugin/ios/icon.html to PNG. "mika" is the one the app has.
//
//   node scripts/ios-icon.mjs [folder]   the app's icon into its asset catalogue; with a folder, all three there too,
//                                        and a sheet of them as they look on a phone
import { chromium } from "playwright";
import { mkdirSync } from "node:fs";
import { fileURLToPath } from "node:url";

const root = new URL("../", import.meta.url), APP = "mika", folder = process.argv[2];
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1024, height: 1024 } });
const shots = {};
for (const name of ["knob", "mika", "zeros"]) {
  await page.goto("about:blank");
  await page.goto(`${new URL("plugin/ios/icon.html", root)}#${name}`);
  shots[name] = await page.screenshot({ omitBackground: false }); // an opaque page: a PNG without an alpha channel
  if (folder) { mkdirSync(folder, { recursive: true }); await page.screenshot({ path: `${folder}/${name}.png` }); }
}
await page.goto("about:blank");
await page.goto(`${new URL("plugin/ios/icon.html", root)}#${APP}`);
await page.screenshot({ path: fileURLToPath(new URL("plugin/ios/Images.xcassets/AppIcon.appiconset/icon-1024.png", root)) });
if (folder) {
  const img = (name, size) => `<img width="${size}" height="${size}" style="border-radius:${size * 0.225}px" src="data:image/png;base64,${shots[name].toString("base64")}">`;
  await page.setViewportSize({ width: 1500, height: 1000 });
  await page.setContent(["#1b2430", "#eef0f4"].map((bg) => `<div style="background:${bg};padding:24px 30px;display:grid;gap:22px">${Object.keys(shots).map((n) =>
    `<div style="display:flex;gap:34px;align-items:center">${[180, 120, 80, 60, 40, 29].map((s) => img(n, s)).join("")}</div>`).join("")}</div>`).join("") + "<style>body{margin:0;display:grid;grid-template-columns:1fr 1fr}</style>");
  await page.screenshot({ path: `${folder}/on-a-phone.png` });
}
await browser.close();
