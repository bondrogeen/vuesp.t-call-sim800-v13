#!/usr/bin/env node
// Compiles scripts/defaults/*.js into the VSP1 pack embedded in the firmware.
// Run: node scripts/generators/default-scripts.mjs [--check]
import { readFileSync, readdirSync, writeFileSync, existsSync } from 'node:fs';
import { createRequire } from 'node:module';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { compile } from '../../vue/src/lib/script/compiler.ts';
import { DEFAULT_MANIFEST } from '../../vue/src/lib/script/types.ts';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const defaultsDir = path.join(root, 'scripts/defaults');
const requireFromWeb = createRequire(new URL('../../vue/package.json', import.meta.url));
let YAML;
try {
  YAML = requireFromWeb('yaml');
} catch {
  console.error('[default-scripts] missing "yaml" dependency; run: cd vue && npm install');
  process.exit(1);
}
const outputPath = path.join(root, 'src/generated/defaultScripts.h');
const check = process.argv.includes('--check');

const PACK_HEADER_SIZE = 14;
const PACK_ENTRY_SIZE = 25;
const PACK_NAME_LEN = 16;
const PACK_MAX_ENTRIES = DEFAULT_MANIFEST.maxScripts;
const PACK_MAX_CODE = DEFAULT_MANIFEST.maxCodeBytes;
const PACK_VERSION = 1;

const crcTable = new Uint32Array(256);
for (let i = 0; i < 256; i++) {
  let value = i;
  for (let bit = 0; bit < 8; bit++) {
    value = value & 1 ? (value >>> 1) ^ 0xedb88320 : value >>> 1;
  }
  crcTable[i] = value >>> 0;
}

const crc32 = (data) => {
  let crc = 0xffffffff;
  for (const byte of data) crc = crcTable[(crc ^ byte) & 0xff] ^ (crc >>> 8);
  return (crc ^ 0xffffffff) >>> 0;
};

const fail = (message) => {
  console.error(`[default-scripts] ${message}`);
  process.exit(1);
};

const readJson = (file) => {
  try {
    return JSON.parse(readFileSync(file, 'utf8'));
  } catch {
    return undefined;
  }
};

const resolved = readJson(path.join(root, 'config/project.resolved.json')) ?? {};
const enabledModules = Array.isArray(resolved.enabledModules) ? resolved.enabledModules : [];

const constants = [];
const constantNames = new Set();
const addConstants = (data) => {
  if (!data || typeof data !== 'object' || !data.items || typeof data.items !== 'object') return;
  for (const [name, item] of Object.entries(data.items)) {
    if (!item || typeof item !== 'object') continue;
    if (constantNames.has(name)) fail(`duplicate script constant: ${name}`);
    constantNames.add(name);
    const value = item.value;
    const type =
      typeof value === 'boolean'
        ? 'bool'
        : typeof value === 'string'
          ? 'string'
          : Number.isInteger(value)
            ? 'int'
            : 'float';
    constants.push({ name, type, value, result: item.result });
  }
};

addConstants(readJson(path.join(root, 'vue/json/constants.json')));
for (const id of enabledModules) {
  addConstants(readJson(path.join(root, 'config/modules', id, 'constants.json')));
}

const manifest = { ...DEFAULT_MANIFEST, constants };

const sources = [];
for (const file of readdirSync(defaultsDir).filter((name) => name.endsWith('.js')).sort()) {
  sources.push({
    file,
    name: path.basename(file, '.js'),
    source: readFileSync(path.join(defaultsDir, file), 'utf8'),
  });
}

for (const id of enabledModules) {
  const dir = path.join(root, 'config/modules', id, 'examples');
  const manifestPath = path.join(dir, 'manifest.yaml');
  if (!existsSync(manifestPath)) continue;
  let parsed;
  try {
    parsed = YAML.parse(readFileSync(manifestPath, 'utf8')) ?? {};
  } catch (error) {
    fail(`config/modules/${id}/examples/manifest.yaml: ${error.message}`);
    continue;
  }
  const entries = Array.isArray(parsed.examples) ? parsed.examples : [];
  for (const entry of entries) {
    if (!entry || typeof entry !== 'object') {
      fail(`config/modules/${id}/examples/manifest.yaml: expected object`);
      continue;
    }
    if (entry.default === false) continue;
    const file = typeof entry.file === 'string' ? entry.file : '';
    if (!file.endsWith('.js') || file.includes('..')) {
      fail(`config/modules/${id}/examples/manifest.yaml: invalid file "${file}"`);
      continue;
    }
    const sourcePath = path.join(dir, file);
    if (!existsSync(sourcePath)) {
      fail(`config/modules/${id}/examples/${file}: file not found`);
      continue;
    }
    sources.push({
      file: `config/modules/${id}/examples/${file}`,
      name: typeof entry.name === 'string' && entry.name ? entry.name : path.basename(file, '.js'),
      source: readFileSync(sourcePath, 'utf8'),
    });
  }
}

if (sources.length > PACK_MAX_ENTRIES) {
  fail(`too many scripts: ${sources.length}, max ${PACK_MAX_ENTRIES}`);
}

const seenNames = new Set();
const scripts = sources.map((entry) => {
  if (!/^[a-z_][a-z0-9_-]{0,14}$/.test(entry.name)) {
    fail(`${entry.file}: name must be 1–15 chars: a-z, 0-9, _ or -`);
  }
  if (seenNames.has(entry.name)) fail(`duplicate script name: ${entry.name}`);
  seenNames.add(entry.name);

  const result = compile(entry.source, { manifest });
  if (!result.ok || !result.bytecode) {
    for (const error of result.errors) {
      console.error(`${entry.file}:${error.pos.line}:${error.pos.column} ${error.code}: ${error.message}`);
    }
    process.exit(1);
  }
  if (result.bytecode.length > PACK_MAX_CODE) {
    fail(`${entry.file}: ${result.bytecode.length} bytes, max ${PACK_MAX_CODE}`);
  }
  return { name: entry.name, code: Buffer.from(result.bytecode) };
});

const tocSize = scripts.length * PACK_ENTRY_SIZE;
const toc = Buffer.alloc(tocSize);
let codeOffset = PACK_HEADER_SIZE + tocSize;

for (let index = 0; index < scripts.length; index++) {
  const script = scripts[index];
  const offset = index * PACK_ENTRY_SIZE;
  toc.write(script.name, offset, PACK_NAME_LEN - 1, 'ascii');
  toc.writeUInt8(0, offset + 16); // flags
  toc.writeUInt16LE(codeOffset, offset + 17);
  toc.writeUInt16LE(script.code.length, offset + 19);
  toc.writeUInt32LE(crc32(script.code), offset + 21);
  codeOffset += script.code.length;
}

const header = Buffer.alloc(PACK_HEADER_SIZE);
header.write('VSP1', 0, 'ascii');
header.writeUInt8(PACK_VERSION, 4);
header.writeUInt8(scripts.length, 5);
header.writeUInt8(0, 6); // pack flags
header.writeUInt8(0, 7); // reserved
header.writeUInt16LE(tocSize, 8);
header.writeUInt32LE(crc32(toc), 10);

const pack = Buffer.concat([header, toc, ...scripts.map((script) => script.code)]);

const bytes = Array.from(pack);
const rows = [];
for (let i = 0; i < bytes.length; i += 12) {
  rows.push(`  ${bytes.slice(i, i + 12).map((value) => `0x${value.toString(16).padStart(2, '0')}`).join(', ')}`);
}

const content = `#ifndef VUESP_DEFAULT_SCRIPTS_H
#define VUESP_DEFAULT_SCRIPTS_H

#include <stdint.h>

// AUTO-GENERATED from scripts/defaults/*.js — do not edit by hand.
// Run: node scripts/generators/default-scripts.mjs

static const uint8_t kDefaultScriptPack[] = {
${rows.join(',\n')}
};
static const uint16_t kDefaultScriptPackSize = ${pack.length};

#endif
`;

if (check) {
  const current = existsSync(outputPath) ? readFileSync(outputPath, 'utf8') : '';
  if (current !== content) {
    fail(`${path.relative(root, outputPath)} is out of date`);
  }
  console.log(`[default-scripts] ${scripts.length} scripts, ${pack.length} bytes, up to date`);
} else {
  writeFileSync(outputPath, content);
  console.log(`[default-scripts] ${scripts.length} scripts, ${pack.length} bytes -> ${path.relative(root, outputPath)}`);
}
