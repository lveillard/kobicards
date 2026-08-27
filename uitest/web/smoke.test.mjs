import assert from "node:assert/strict";
import fs from "node:fs";

const app = fs.readFileSync(new URL("app.js", import.meta.url), "utf8");
const html = fs.readFileSync(new URL("index.html", import.meta.url), "utf8");
assert.match(html, /Kobicards · UX lab/);
assert.match(app, /Romaji → español/);
assert.doesNotMatch(app + html, /localStorage|scheduler|sqlite|migration/i);
console.log("PASS · web UX lab has no persistence or learning-domain logic");
