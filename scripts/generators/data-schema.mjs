#!/usr/bin/env node
// Generates vue/src/generated/scriptData.ts from src/data/DataSchema.h.
//
// The C++ table is the single source of truth: field names, types, offsets and
// access flags all come from the struct definitions. This script only compiles
// a tiny host program and converts its JSON output to TypeScript.
//
// Usage:
//   node scripts/generators/data-schema.mjs
//   node scripts/generators/data-schema.mjs --check

import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '../..');
const generator = join(root, 'scripts/generators/data_schema_gen.cpp');
const output = join(root, 'vue/src/generated/scriptData.ts');
const check = process.argv.includes('--check');
const tempDir = mkdtempSync(join(tmpdir(), 'vuesp-data-schema-'));
const binary = join(tempDir, 'data-schema-gen');

const quote = (value) =>
  `'${String(value)
    .replace(/\\/g, '\\\\')
    .replace(/'/g, "\\'")
    .replace(/\n/g, '\\n')
    .replace(/\r/g, '\\r')}'`;

try {
  execFileSync('g++', ['-std=c++11', '-o', binary, generator], { stdio: 'pipe' });
  const schema = JSON.parse(execFileSync(binary, { encoding: 'utf8' }));

  const lines = [
    '// AUTO-GENERATED from src/data/DataSchema.h — do not edit by hand.',
    '// Run: node scripts/generators/data-schema.mjs',
    '',
    'export const SCRIPT_DATA = [',
  ];

  for (const group of schema.structs) {
    for (const field of group.fields) {
      lines.push(
        `  { struct: ${quote(group.name)}, name: ${quote(field.name)}, ` +
          `kind: ${quote(field.kind)}, size: ${field.size}, writable: ${field.writable} },`,
      );
    }
  }

  lines.push('] as const;', '');

  const content = lines.join('\n');

  if (check) {
    if (!existsSync(output) || readFileSync(output, 'utf8') !== content) {
      console.error(
        '[data-schema] generated file is stale; run: node scripts/generators/data-schema.mjs',
      );
      process.exit(1);
    }
    console.log('[data-schema] up to date');
  } else {
    writeFileSync(output, content);
    console.log(`[data-schema] wrote ${output.replace(`${root}/`, '')}`);
  }
} finally {
  rmSync(tempDir, { recursive: true, force: true });
}
