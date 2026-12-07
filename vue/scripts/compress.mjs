import { promises as fs } from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const { gzipAsync } = require('@gfx/zopfli');

const args = process.argv.slice(2);
const dirArg = args.indexOf('--dir');
const dir = path.resolve(dirArg >= 0 ? args[dirArg + 1] : '../data/www');
const keepOriginal = args.includes('--keep');
const include = /\.(js|css|svg|ttf|woff|eot|json)$/i;

const walk = async (root, out = []) => {
  const entries = await fs.readdir(root, { withFileTypes: true });
  for (const entry of entries) {
    const full = path.join(root, entry.name);
    if (entry.isDirectory()) await walk(full, out);
    else if (include.test(entry.name)) out.push(full);
  }
  return out;
};

const files = await walk(dir);
let sourceBytes = 0;
let gzipBytes = 0;

for (const file of files) {
  const data = await fs.readFile(file);
  const gzip = await gzipAsync(data, { numiterations: 15 });
  await fs.writeFile(`${file}.gz`, gzip);
  if (!keepOriginal) await fs.unlink(file);
  sourceBytes += data.length;
  gzipBytes += gzip.length;
}

const kb = (bytes) => (bytes / 1024).toFixed(1);
console.log(`[compress] ${files.length} files: ${kb(sourceBytes)} KB -> ${kb(gzipBytes)} KB gz${keepOriginal ? ' (originals kept)' : ''}`);
