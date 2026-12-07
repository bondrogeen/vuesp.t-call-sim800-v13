#!/usr/bin/env node
// Generates the Modbus hardware/slave map from config/modbus/map.yaml.
//
// Outputs:
//   src/generated/modbusMap.h
//   vue/src/generated/modbusMap.json
//
// Usage:
//   node scripts/generators/modbus-map.mjs
//   node scripts/generators/modbus-map.mjs --check

import { createRequire } from 'node:module';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const requireFromWeb = createRequire(new URL('../../vue/package.json', import.meta.url));
let YAML;
try {
  YAML = requireFromWeb('yaml');
} catch {
  console.error('[modbus-map] missing "yaml" dependency; run: cd vue && npm install');
  process.exit(1);
}

const root = resolve(dirname(fileURLToPath(import.meta.url)), '../..');
const check = process.argv.includes('--check');

const SOURCES = {
  none: 'MODBUS_MAP_SRC_NONE',
  firmware: 'MODBUS_MAP_SRC_FIRMWARE',
  uptime: 'MODBUS_MAP_SRC_UPTIME',
  address: 'MODBUS_MAP_SRC_ADDRESS',
  baud: 'MODBUS_MAP_SRC_BAUD',
  role: 'MODBUS_MAP_SRC_ROLE',
  lastError: 'MODBUS_MAP_SRC_LAST_ERROR',
  requests: 'MODBUS_MAP_SRC_REQUESTS',
  errors: 'MODBUS_MAP_SRC_ERRORS',
  rtc: 'MODBUS_MAP_SRC_RTC',
  inputMask: 'MODBUS_MAP_SRC_INPUT_MASK',
  outputMask: 'MODBUS_MAP_SRC_OUTPUT_MASK',
  input: 'MODBUS_MAP_SRC_INPUT',
  output: 'MODBUS_MAP_SRC_OUTPUT',
  inputRaw: 'MODBUS_MAP_SRC_INPUT_RAW',
  outputRaw: 'MODBUS_MAP_SRC_OUTPUT_RAW',
  adc: 'MODBUS_MAP_SRC_ADC',
  dac: 'MODBUS_MAP_SRC_DAC',
  port: 'MODBUS_MAP_SRC_PORT',
};

const TYPES = {
  u16: 'MODBUS_MAP_TYPE_U16',
  s16: 'MODBUS_MAP_TYPE_S16',
  u32: 'MODBUS_MAP_TYPE_U32',
  s32: 'MODBUS_MAP_TYPE_S32',
  float32: 'MODBUS_MAP_TYPE_FLOAT32',
  bool: 'MODBUS_MAP_TYPE_BOOL',
  string: 'MODBUS_MAP_TYPE_STRING',
  bit: 'MODBUS_MAP_TYPE_BIT',
  enum: 'MODBUS_MAP_TYPE_ENUM',
  bcd: 'MODBUS_MAP_TYPE_BCD',
};

const ROLES = {
  off: 'MODBUS_MAP_ROLE_OFF',
  slave: 'MODBUS_MAP_ROLE_SLAVE',
  master: 'MODBUS_MAP_ROLE_MASTER',
};

const BUILTIN_SYSTEM = [
  { register: 8, count: 3, type: 'u16', access: 0, source: 'firmware', index: 0, label: 'modbus.sysFirmware' },
  { register: 11, count: 2, type: 'u16', access: 0, source: 'uptime', index: 0, label: 'Uptime' },
  { register: 13, count: 1, type: 'u16', access: 0, source: 'address', index: 0, label: 'Modbus address' },
  { register: 14, count: 1, type: 'u16', access: 0, source: 'baud', index: 0, label: 'Baud rate' },
  { register: 15, count: 1, type: 'u16', access: 0, source: 'role', index: 0, label: 'modbus.sysRole' },
  { register: 16, count: 1, type: 'u16', access: 0, source: 'lastError', index: 0, label: 'modbus.sysLastError' },
  { register: 17, count: 1, type: 'u16', access: 0, source: 'requests', index: 0, label: 'modbus.sysRequests' },
  { register: 18, count: 1, type: 'u16', access: 0, source: 'errors', index: 0, label: 'modbus.sysErrors' },
  { register: 19, count: 2, type: 'u16', access: 0, source: 'rtc', index: 0, label: 'RTC (Unix time)' },
];

const errors = [];
const fail = (message) => errors.push(message);
const integer = (value, fallback, label, min, max) => {
  if (value === undefined || value === null) return fallback;
  if (!Number.isInteger(value) || value < min || value > max) {
    fail(`${label}: expected ${min}..${max}, got ${value}`);
    return fallback;
  }
  return value;
};
const string = (value, fallback, label) => {
  if (value === undefined || value === null) return fallback;
  if (typeof value !== 'string') {
    fail(`${label}: expected string`);
    return fallback;
  }
  return value;
};
const requiredString = (value, label) => {
  if (typeof value !== 'string' || value.length === 0) {
    fail(`${label}: expected non-empty string`);
    return '';
  }
  return value;
};
const cString = (value) =>
  `"${String(value)
    .replace(/\\/g, '\\\\')
    .replace(/"/g, '\\"')
    .replace(/\n/g, '\\n')
    .replace(/\r/g, '\\r')}"`;

const path = join(root, 'config/modbus/map.yaml');
if (!existsSync(path)) {
  console.error(`[modbus-map] missing ${path}`);
  process.exit(1);
}

let raw;
try {
  raw = YAML.parse(readFileSync(path, 'utf8')) ?? {};
} catch (error) {
  console.error(`[modbus-map] cannot parse config/modbus/map.yaml: ${error.message}`);
  process.exit(1);
}

const version = integer(raw.version, 1, 'version', 1, 1);
const rawHardware = raw.hardware ?? {};
const roleName = string(rawHardware.role, 'off', 'hardware.role');
if (!ROLES[roleName]) fail(`hardware.role: expected ${Object.keys(ROLES).join(', ')}`);
const hardware = {
  role: ROLES[roleName] ?? ROLES.off,
  rx: integer(rawHardware.rx, 27, 'hardware.rx', 0, 48),
  tx: integer(rawHardware.tx, 14, 'hardware.tx', 0, 48),
  de: integer(rawHardware.de, -1, 'hardware.de', -1, 48),
  coils: {
    count: integer(rawHardware.coils?.count, 0, 'hardware.coils.count', 0, 64),
    source: string(rawHardware.coils?.source, 'output', 'hardware.coils.source'),
    invert: rawHardware.coils?.invert === true,
    label: string(rawHardware.coils?.label, '', 'hardware.coils.label'),
  },
  discretes: {
    count: integer(rawHardware.discretes?.count, 0, 'hardware.discretes.count', 0, 64),
    source: string(rawHardware.discretes?.source, 'input', 'hardware.discretes.source'),
    invert: rawHardware.discretes?.invert === true,
    label: string(rawHardware.discretes?.label, '', 'hardware.discretes.label'),
  },
  adc: [],
  dac: [],
};
for (const section of ['coils', 'discretes']) {
  if (!['output', 'input'].includes(hardware[section].source)) {
    fail(`hardware.${section}.source: expected "output" or "input"`);
  }
}
for (const section of ['adc', 'dac']) {
  const items = Array.isArray(rawHardware[section]) ? rawHardware[section] : [];
  hardware[section] = items.map((item, index) => {
    const label = `hardware.${section}[${index}]`;
    if (!item || typeof item !== 'object') {
      fail(`${label}: expected object`);
      return { gpio: 0, register: 0 };
    }
    return {
      gpio: integer(item.gpio, null, `${label}.gpio`, 0, 48) ?? 0,
      register: integer(item.register, null, `${label}.register`, 0, 65535) ?? 0,
    };
  });
}

const rawSystem = Array.isArray(rawHardware.system) ? rawHardware.system : [];
const system = BUILTIN_SYSTEM.map((item) => ({ ...item }));
const usedRegisters = new Set(system.flatMap((item) => Array.from({ length: item.count }, (_, i) => item.register + i)));
for (let index = 0; index < rawSystem.length; index += 1) {
  const item = rawSystem[index];
  const label = `hardware.system[${index}]`;
  if (!item || typeof item !== 'object') {
    fail(`${label}: expected object`);
    continue;
  }
  const register = integer(item.register, null, `${label}.register`, 0, 65535);
  if (register === null) continue;
  const count = integer(item.count, 1, `${label}.count`, 1, 32);
  const sourceName = string(item.source, 'none', `${label}.source`);
  if (!SOURCES[sourceName]) fail(`${label}.source: expected ${Object.keys(SOURCES).join(', ')}`);
  const typeName = string(item.type, 'u16', `${label}.type`);
  if (!TYPES[typeName]) fail(`${label}.type: expected ${Object.keys(TYPES).join(', ')}`);
  const access = item.access === 'rw' || item.access === 'write' ? 1 : 0;
  if (access && !['dac', 'port'].includes(sourceName)) {
    fail(`${label}: access rw is only supported for source "dac" or "port"`);
  }
  if (sourceName === 'port' && (count ?? 1) != 1) {
    fail(`${label}: source "port" supports count 1 only`);
  }
  for (let offset = 0; offset < (count ?? 1); offset += 1) {
    if (usedRegisters.has(register + offset)) fail(`${label}: register ${register + offset} is already used`);
    usedRegisters.add(register + offset);
  }
  system.push({
    register,
    count: count ?? 1,
    type: typeName,
    access,
    source: sourceName,
    index: integer(item.index, 0, `${label}.index`, 0, 255),
    label: requiredString(item.label, `${label}.label`),
  });
}
system.sort((a, b) => a.register - b.register);

const rawBank = raw.bank ?? {};
if (Array.isArray(rawBank) || typeof rawBank !== 'object') {
  fail('bank: expected object { start, count }');
}
const bankStart = integer(rawBank.start, 100, 'bank.start', 100, 65535);
const bankCount = integer(rawBank.count, 128, 'bank.count', 1, 512);
if ((bankStart ?? 100) + (bankCount ?? 128) > 65536) {
  fail('bank: start + count exceeds 65535');
}
for (let offset = 0; offset < (bankCount ?? 128); offset += 1) {
  const register = (bankStart ?? 100) + offset;
  if (usedRegisters.has(register)) {
    fail(`bank: register ${register} overlaps a system register`);
  }
}
const bank = { start: bankStart ?? 100, count: bankCount ?? 128 };

if (errors.length > 0) {
  for (const message of errors) console.error(`[modbus-map] error: ${message}`);
  process.exit(1);
}

const renderHeader = () => `#ifndef VUESP_GENERATED_MODBUS_MAP_H
#define VUESP_GENERATED_MODBUS_MAP_H

// AUTO-GENERATED from config/modbus/map.yaml — do not edit by hand.
// Run: node scripts/generators/modbus-map.mjs

#include "../modbus/map.h"

#define VUESP_MODBUS_MAP_VERSION ${version}

static const ModbusMapHardware kModbusMapHardware = {
    ${hardware.role},
    ${hardware.rx},
    ${hardware.tx},
    ${hardware.de},
    ${hardware.coils.count},
    ${hardware.discretes.count},
    ${hardware.coils.invert ? 1 : 0},
    ${hardware.discretes.invert ? 1 : 0},
};

${
  hardware.adc.length > 0
    ? `static const ModbusMapAnalog kModbusMapAdc[] = {\n${hardware.adc
        .map((item) => `    {${item.gpio}, ${item.register}},`)
        .join('\n')}\n};\nstatic const uint8_t kModbusMapAdcCount = ${hardware.adc.length};`
    : 'static const ModbusMapAnalog kModbusMapAdc[1] = {{0, 0}};\nstatic const uint8_t kModbusMapAdcCount = 0;'
}

${
  hardware.dac.length > 0
    ? `static const ModbusMapAnalog kModbusMapDac[] = {\n${hardware.dac
        .map((item) => `    {${item.gpio}, ${item.register}},`)
        .join('\n')}\n};\nstatic const uint8_t kModbusMapDacCount = ${hardware.dac.length};`
    : 'static const ModbusMapAnalog kModbusMapDac[1] = {{0, 0}};\nstatic const uint8_t kModbusMapDacCount = 0;'
}

static const ModbusMapSystem kModbusMapSystem[] = {
${system
  .map(
    (item) =>
      `    {${item.register}, ${item.count}, ${TYPES[item.type]}, ${item.access}, ${SOURCES[item.source]}, ${item.index}, ${cString(item.label)}},`,
  )
  .join('\n')}
};
static const uint8_t kModbusMapSystemCount = ${system.length};

#endif
`;

const json = {
  version,
  hardware: {
    role: roleName,
    rx: hardware.rx,
    tx: hardware.tx,
    de: hardware.de,
    coils: { count: hardware.coils.count, source: hardware.coils.source, invert: hardware.coils.invert, label: hardware.coils.label },
    discretes: { count: hardware.discretes.count, source: hardware.discretes.source, invert: hardware.discretes.invert, label: hardware.discretes.label },
    adc: hardware.adc,
    dac: hardware.dac,
  },
  system: system.map((item) => ({
    register: item.register,
    count: item.count,
    type: item.type,
    access: item.access === 1 ? 'rw' : 'r',
    source: item.source,
    index: item.index,
    label: item.label,
  })),
  bank: { start: bank.start, count: bank.count },
};

const configHeader = `#ifndef VUESP_GENERATED_MODBUS_MAP_CONFIG_H
#define VUESP_GENERATED_MODBUS_MAP_CONFIG_H

// AUTO-GENERATED from config/modbus/map.yaml — do not edit by hand.
#define MODBUS_MAP_DEFAULT_ROLE ${hardware.role === 'MODBUS_MAP_ROLE_SLAVE' ? 1 : hardware.role === 'MODBUS_MAP_ROLE_MASTER' ? 2 : 0}
#define MODBUS_MAP_DEFAULT_RX ${hardware.rx}
#define MODBUS_MAP_DEFAULT_TX ${hardware.tx}
#define MODBUS_MAP_DEFAULT_DE ${hardware.de}
#define MODBUS_MAP_BANK_START ${bank.start}
#define MODBUS_MAP_BANK_COUNT ${bank.count}

#endif
`;

const outputs = {
  'src/generated/modbusMapConfig.h': configHeader,
  'src/generated/modbusMap.h': renderHeader(),
  'vue/src/generated/modbusMap.json': `${JSON.stringify(json, null, 2)}\n`,
};

const stale = [];
for (const [file, content] of Object.entries(outputs)) {
  const absolute = join(root, file);
  if (check) {
    if (!existsSync(absolute) || readFileSync(absolute, 'utf8') !== content) stale.push(file);
    continue;
  }
  mkdirSync(dirname(absolute), { recursive: true });
  writeFileSync(absolute, content);
}

if (check) {
  if (stale.length > 0) {
    console.error(`[modbus-map] stale: ${stale.join(', ')}`);
    process.exit(1);
  }
  console.log('[modbus-map] up to date');
} else {
  console.log('[modbus-map] generated modbusMap.h and modbusMap.json');
}
