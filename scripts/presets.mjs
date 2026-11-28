// The presets, from the web version to the plugin: reads them off the page (web/riemann-synth.js is where they are
// written) and writes dsp/presets.h. Run after changing a preset: node scripts/presets.mjs
import { writeFile } from "node:fs/promises";
import { join } from "node:path";
import { ROOT, serve, open } from "./web.mjs";

const server = await serve(), { page, close } = await open(server.url);
const presets = await page.evaluate(() => document.querySelector("[data-synth]").synth.presets);
await close(); server.close();

const RATES = { "1/4": 12, "1/8.": 9, "1/8": 6, "1/8T": 4, "1/16": 3, "1/16T": 2 };
const RHYTHM = { straight: "straight", primes: "primes", 332: "r332", gallop: "gallop" };
const num = (v) => (Number.isInteger(v) ? `${v}.0` : String(v));
const rows = presets.map(({ id, cat, name, p }) =>
  `        {"${id}", "${cat}", "${name}", {{${[p.height, p.phase, p.width, p.shape, p.bright, p.attack, p.decay, p.release].map(num).join(", ")}, ${p.voices}, ${p.late ? "true" : "false"}, ${p.follow ? "true" : "false"}}, ` +
  `${num(p.reverb)}, ${num(p.size)}, ${num(p.echo)}, ${p.etime}, {GrooveKind::${p.groove}, ArpOrder::${p.arp.order}, ArpRhythm::${RHYTHM[p.arp.rhythm]}, ${RATES[p.arp.rate]}, ${p.arp.oct}, ${p.up}}}},`);
const text = `// The presets, as the web version has them. Written by scripts/presets.mjs from web/riemann-synth.js: change them there.
#pragma once

#include "patch.h"

#include <vector>

namespace riemann
{

inline const std::vector<Preset> &presets()
{
    static const std::vector<Preset> all{
${rows.join("\n")}
    };
    return all;
}

} // namespace riemann
`;
await writeFile(join(ROOT, "dsp/presets.h"), text);
console.log(`${presets.length} presets → dsp/presets.h`);
