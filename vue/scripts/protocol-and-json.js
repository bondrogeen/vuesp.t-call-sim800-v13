import { promises as fs } from 'fs';
import { join, normalize } from 'path';

import { parseProtocol } from 'vuesp-struct';

const check = process.argv.includes('--check');

const cwd = process.cwd();
const pathProtocol = normalize(join(cwd, '../src/const/protocol.h'));
const pathJson = normalize(join(cwd, 'json'));
const pathDefaultJson = normalize(join(cwd, 'public/default.json'));
const pathTs = normalize(join(cwd, 'src/generated/protocol.ts'));
const pathHeader = normalize(join(cwd, '../src/const/protocol.generated.h'));
const pathLocaleSections = normalize(join(cwd, 'src/generated/localeSections.json'));
const pathDashboardTypes = normalize(join(cwd, 'src/generated/dashboardTypes.json'));
const pathModbusMap = normalize(join(cwd, 'src/generated/modbusMap.json'));

const mergeJsonFiles = async (path) => {
  const items = await fs.readdir(path);
  const result = {};

  for (const item of items) {
    const itemPath = join(path, item);
    const stat = await fs.stat(itemPath);

    if (stat.isDirectory()) {
      result[item] = await mergeJsonFiles(itemPath);
    } else if (stat.isFile() && item.endsWith('.json')) {
      const fileContent = await fs.readFile(itemPath, 'utf8');
      result[item.replace('.json', '')] = JSON.parse(fileContent);
    }
  }

  return result;
};

const CONSTANT_TYPES = ['int', 'uint', 'float', 'string', 'bool'];
const CONSTANT_RESULTS = ['number', 'string', 'array'];

const validateConstants = (constants) => {
  if (constants === undefined) return;
  if (!constants || typeof constants !== 'object' || Array.isArray(constants)) {
    throw new Error('constants.json: expected an object');
  }

  const items = constants.items;
  if (!items || typeof items !== 'object' || Array.isArray(items)) {
    throw new Error('constants.json: items must be an object');
  }

  const groups = new Set();
  for (const [name, item] of Object.entries(items)) {
    if (!/^DEF_[A-Z0-9_]+$/.test(name)) {
      throw new Error(`constants.json: invalid name '${name}' (expected DEF_NAME)`);
    }
    if (!item || typeof item !== 'object' || Array.isArray(item)) {
      throw new Error(`constants.json: '${name}' must be an object`);
    }
    const value = item.value;
    const valueTypeOf = value === null ? 'null' : Array.isArray(value) ? 'array' : typeof value;
    if (!['number', 'string', 'boolean'].includes(valueTypeOf)) {
      throw new Error(`constants.json: '${name}.value' must be a number, string or boolean`);
    }
    if (item.type !== undefined) {
      if (!CONSTANT_TYPES.includes(item.type)) {
        throw new Error(`constants.json: '${name}.type' must be one of ${CONSTANT_TYPES.join(', ')}`);
      }
      if (item.type === 'string' && typeof value !== 'string') {
        throw new Error(`constants.json: '${name}.value' must be a string`);
      }
      if (item.type === 'bool' && typeof value !== 'boolean') {
        throw new Error(`constants.json: '${name}.value' must be a boolean`);
      }
      if (item.type === 'int' || item.type === 'uint') {
        if (typeof value !== 'number' || !Number.isInteger(value)) {
          throw new Error(`constants.json: '${name}.value' must be an integer`);
        }
      }
      if (item.type === 'float' && typeof value !== 'number') {
        throw new Error(`constants.json: '${name}.value' must be a number`);
      }
    }
    if (item.result !== undefined && !CONSTANT_RESULTS.includes(item.result)) {
      throw new Error(`constants.json: '${name}.result' must be one of ${CONSTANT_RESULTS.join(', ')}`);
    }
    if (item.group !== undefined) {
      if (typeof item.group !== 'string' || !/^[a-z][a-z0-9_]*$/.test(item.group)) {
        throw new Error(`constants.json: '${name}.group' must be lowercase`);
      }
      groups.add(item.group);
    }
    if (item.description !== undefined) {
      if (typeof item.description !== 'string' || item.description.length > 40) {
        throw new Error(`constants.json: '${name}.description' must be at most 40 characters`);
      }
    }
  }

  const args = constants.args;
  if (args === undefined) return;
  if (!args || typeof args !== 'object' || Array.isArray(args)) {
    throw new Error('constants.json: args must be an object');
  }
  for (const [fn, groupsList] of Object.entries(args)) {
    if (!Array.isArray(groupsList)) {
      throw new Error(`constants.json: args.${fn} must be an array`);
    }
    for (const group of groupsList) {
      if (group !== null && (typeof group !== 'string' || !groups.has(group))) {
        throw new Error(`constants.json: args.${fn} references unknown group '${group}'`);
      }
    }
  }
};

const valueType = (field) => {
  if (field.name === 'command' && field.kind === 'scalar' && field.type === 'uint8_t') return 'TCommand';

  if (field.type === 'char' && field.kind === 'scalar') return 'string';
  if (field.kind === 'struct') {
    const base = `I${field.type}`;
    return (field.dimensions ?? []).reduce((acc) => `${acc}[]`, base);
  }

  const base = field.type === 'bool' ? 'boolean' : 'number';
  return (field.dimensions ?? []).reduce((acc) => `${acc}[]`, base);
};

const renderEnums = (enums) =>
  Object.entries(enums)
    .map(([name, values]) => {
      const entries = Object.entries(values)
        .map(([key, value]) => `${key}: ${value}`)
        .join(', ');
      return `  ${name}: { ${entries} },`;
    })
    .join('\n');

const renderStructs = (structs) =>
  Object.entries(structs)
    .map(([name, def]) => {
      const fields = def.fields
        .map((field) => {
          const dimensions = field.dimensions ? `, dimensions: [${field.dimensions.join(', ')}]` : '';
          return `    { name: '${field.name}', type: '${field.type}'${dimensions} },`;
        })
        .join('\n');
      return `  ${name}: [\n${fields}\n  ],`;
    })
    .join('\n');

const renderMessages = (protocol) => {
  const structNames = Object.keys(protocol.structs);
  const pairs = Object.keys(protocol.enums.KEY)
    .map((key) => {
      const struct = structNames.find((name) => name.toLowerCase() === key.toLowerCase());
      return struct ? [key, struct] : null;
    })
    .filter(Boolean);

  return `export interface IMessageMap {
${pairs.map(([key, struct]) => `  ${key}: I${struct};`).join('\n')}
}

export type TMessage =
${pairs.map(([key, struct]) => `  | { key: typeof KEY.${key}; object: I${struct} }`).join('\n')};`;
};

const renderInterfaces = (structs) =>
  Object.entries(structs)
    .map(([name, struct]) => {
      const fields = struct.fields
        .map((field) => `  ${field.name}${field.name === 'key' ? '?' : ''}: ${valueType(field)};`)
        .join('\n');
      return `export interface I${name} {\n${fields}\n}`;
    })
    .join('\n\n');

const renderTs = (protocol) => `// AUTO-GENERATED by scripts/protocol-and-json.js — не редактировать вручную.

export const PROTOCOL_VERSION = ${protocol.protocol};

export const ENUMS = {
${renderEnums(protocol.enums)}
} as const;

export const KEY = ENUMS.KEY;
export const CMD = ENUMS.CMD;
${Object.keys(protocol.enums)
  .filter((group) => group !== 'KEY' && group !== 'CMD')
  .map((group) => `export const ${group} = ENUMS.${group};`)
  .join('\n')}

export type TKey = keyof typeof KEY;
export type TCommand = typeof CMD[keyof typeof CMD];
export type TProtocol = typeof ENUMS;

export const STRUCTS = {
${renderStructs(protocol.structs)}
} as const;

${renderInterfaces(protocol.structs)}

${renderMessages(protocol)}
`;

const renderHeader = (protocol) => {
  const lines = [
    '// AUTO-GENERATED by scripts/protocol-and-json.js — не редактировать вручную.',
    '#pragma once',
    '',
    '#include <stddef.h>',
    '',
  ];

  for (const [name, struct] of Object.entries(protocol.structs)) {
    lines.push(`static_assert(sizeof(${name}) == ${struct.size}, "${name}: размер не совпадает с protocol.h");`);
    for (const field of struct.fields) {
      lines.push(`static_assert(offsetof(${name}, ${field.name}) == ${field.offset}, "${name}.${field.name}: смещение не совпадает");`);
    }
  }

  return lines.join('\n') + '\n';
};

const writeOrCheck = async (path, content) => {
  if (!check) {
    await fs.mkdir(normalize(join(path, '..')), { recursive: true });
    await fs.writeFile(path, content);
    return true;
  }

  const current = await fs.readFile(path, 'utf8').catch(() => null);
  if (current === content) return true;

  console.error(`[protocol] устарел: ${path}`);
  return false;
};

const filterLocales = async (data) => {
  try {
    const raw = await fs.readFile(pathLocaleSections, 'utf8');
    const { drop = [] } = JSON.parse(raw);
    if (!Array.isArray(drop) || !data.locales) return;
    for (const locale of Object.values(data.locales)) {
      if (!locale || typeof locale !== 'object') continue;
      for (const key of drop) delete locale[key];
    }
  } catch {
    // No generated filter: keep every locale section.
  }
};

const filterDashboard = async (data) => {
  try {
    const raw = await fs.readFile(pathDashboardTypes, 'utf8');
    const { types = [] } = JSON.parse(raw);
    if (!Array.isArray(types) || !Array.isArray(data.dashboard)) return;
    data.dashboard = data.dashboard.filter((item) => item && types.includes(item.type ?? 'info'));
  } catch {
    // No generated filter: keep the dashboard as is.
  }
};

const pathResolved = normalize(join(cwd, '../config/project.resolved.json'));

const attachModbusMap = async (data) => {
  try {
    const resolved = JSON.parse(await fs.readFile(pathResolved, 'utf8'));
    if (!resolved?.features?.modbus) {
      delete data.modbusMap;
      return;
    }
    data.modbusMap = JSON.parse(await fs.readFile(pathModbusMap, 'utf8'));
  } catch {
    delete data.modbusMap;
  }
};

const mergeModuleScriptFiles = async (data) => {
  let resolved;
  try {
    resolved = JSON.parse(await fs.readFile(pathResolved, 'utf8'));
  } catch {
    return;
  }
  const modules = Array.isArray(resolved.enabledModules) ? resolved.enabledModules : [];
  for (const id of modules) {
    const base = normalize(join(cwd, '../config/modules', id));
    try {
      const constants = JSON.parse(await fs.readFile(join(base, 'constants.json'), 'utf8'));
      data.constants = data.constants ?? { items: {}, args: {} };
      data.constants.items = { ...(data.constants.items ?? {}), ...(constants.items ?? {}) };
      data.constants.args = { ...(data.constants.args ?? {}), ...(constants.args ?? {}) };
    } catch {
      // Module has no constants.json.
    }
    try {
      const suggestions = JSON.parse(await fs.readFile(join(base, 'suggestions.json'), 'utf8'));
      if (Array.isArray(suggestions)) {
        data.suggestions = [...(Array.isArray(data.suggestions) ? data.suggestions : []), ...suggestions];
      }
    } catch {
      // Module has no suggestions.json.
    }
  }
};

const run = async () => {
  const source = await fs.readFile(pathProtocol, 'utf8');
  const protocol = parseProtocol(source, { file: 'src/const/protocol.h' });
  const dataJson = await mergeJsonFiles(pathJson);
  await mergeModuleScriptFiles(dataJson);
  await attachModbusMap(dataJson);
  validateConstants(dataJson.constants);
  await filterLocales(dataJson);
  await filterDashboard(dataJson);

  const ts = renderTs(protocol);
  const header = renderHeader(protocol);
  const merged = { ...dataJson, struct: protocol };
  const staleProtocolPath = normalize(join(cwd, 'public/protocol.json'));

  const results = await Promise.all([
    writeOrCheck(pathDefaultJson, `${JSON.stringify(merged)}\n`),
    writeOrCheck(pathTs, ts),
    writeOrCheck(pathHeader, header),
  ]);

  // The separate protocol file is no longer produced; remove stale copies so a
  // local build cannot keep serving an outdated second JSON.
  if (check) {
    const stale = await fs.access(staleProtocolPath).then(() => true).catch(() => false);
    if (stale) {
      console.error(`[protocol] лишний файл: ${normalize(staleProtocolPath).replace(cwd, '.')}`);
      results.push(false);
    }
  } else {
    await fs.rm(staleProtocolPath, { force: true });
  }

  if (check && results.includes(false)) {
    process.exitCode = 1;
    return;
  }

  console.log(
    check
      ? '[protocol] всё актуально'
      : `[protocol] обновлено: ${[pathDefaultJson, pathTs, pathHeader].map((path) => normalize(path).replace(cwd, '.')).join(', ')}`,
  );
};

run().catch((error) => {
  console.error(error.message ?? error);
  process.exitCode = 1;
});
