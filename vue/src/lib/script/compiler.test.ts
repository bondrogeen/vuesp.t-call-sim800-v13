import test from 'node:test';
import assert from 'node:assert/strict';

import { compile } from './compiler.ts';
import { decompile } from './decompiler.ts';
import { readContainer } from './container.ts';
import { DEFAULT_MANIFEST } from './types.ts';
import { BYTECODE_EXAMPLES } from './examples.ts';
import type { CapabilityManifest, CompileError, CompileResult } from './types.ts';

function errorsText(errors: readonly CompileError[]): string {
  return errors.map((err) => `${err.code}@${err.pos.line}:${err.pos.column} ${err.message}`).join('\n');
}

function ok(result: CompileResult): Uint8Array {
  assert.ok(result.ok, errorsText(result.errors));
  assert.ok(result.bytecode, 'bytecode is missing');
  return result.bytecode;
}

const constantsManifest: CapabilityManifest = {
  ...DEFAULT_MANIFEST,
  constants: [
    { name: 'DEF_UDP_TEXT', type: 'int', value: 0, group: 'udp', result: 'string', description: 'Text, 31 chars max' },
    { name: 'DEF_UDP_INT', type: 'int', value: 1, group: 'udp', result: 'number', description: 'int32' },
    { name: 'DEF_UDP_UINT', type: 'int', value: 2, group: 'udp', result: 'number', description: 'uint32' },
    { name: 'DEF_UDP_FLOAT', type: 'int', value: 3, group: 'udp', result: 'number', description: 'float32' },
    { name: 'DEF_UDP_BYTES', type: 'int', value: 4, group: 'udp', result: 'array', description: 'Bytes, 64 max' },
  ],
  constantArgs: { udpData: ['udp'] },
};

function roundTrip(
  source: string,
  manifest: CapabilityManifest = DEFAULT_MANIFEST,
): { first: CompileResult; source: string; second: CompileResult } {
  const first = compile(source, { manifest });
  const bytecode = ok(first);
  const decoded = decompile(bytecode, { manifest });
  assert.ok(decoded.ok, errorsText(decoded.errors));
  assert.ok(decoded.source !== undefined);
  const second = compile(decoded.source, { manifest });
  const secondBytes = ok(second);
  const withoutHash = (bytes: Uint8Array) => {
    const copy = Array.from(bytes);
    for (let i = 20; i < 28; i++) copy[i] = 0;
    return copy;
  };
  assert.deepEqual(withoutHash(secondBytes), withoutHash(bytecode));
  return { first, source: decoded.source, second };
}

test('simple assignment round-trips', () => {
  const result = roundTrip('$u0 = 5;');
  assert.equal(result.source, '$u0 = 5;\n');
});

test('decompile keeps one line per top-level statement', () => {
  const result = compile('$u0 = 1; $u1 = 2;');
  const decoded = decompile(ok(result), { manifest: DEFAULT_MANIFEST });
  assert.ok(decoded.ok, errorsText(decoded.errors));
  assert.equal(decoded.source, '$u0 = 1;\n$u1 = 2;\n');
});

test('device data fields read and write', () => {
  const result = roundTrip("$device.message = 'ok';\n$u0 = $device.analog;");
  assert.match(result.source, /\$device\.message = 'ok';/);
  assert.match(result.source, /\$u0 = \$device\.analog;/);
});

test('udpData receives the event type', () => {
  const result = roundTrip(
    "on('udp', (peer, type, size) => {\n  log(peer, type, size, udpData(type));\n});",
    constantsManifest,
  );
  assert.match(result.source, /on\('udp'/);
  assert.match(result.source, /udpData\(type\)/);
});

test('udpData constant compiles to the same bytecode as its value', () => {
  const constant = compile('$u0 = udpData(DEF_UDP_UINT);', { manifest: constantsManifest });
  const literal = compile('$u0 = udpData(2);', { manifest: constantsManifest });
  const withoutHash = (bytes: Uint8Array) => {
    const copy = Array.from(bytes);
    for (let i = 20; i < 28; i++) copy[i] = 0;
    return copy;
  };
  assert.deepEqual(withoutHash(ok(constant)), withoutHash(ok(literal)));
});

test('udpData decompiles its argument back to a constant', () => {
  const result = roundTrip('$u0 = udpData(2);', constantsManifest);
  assert.match(result.source, /udpData\(DEF_UDP_UINT\)/);
});

test('udpData constant assignment checks the target type', () => {
  assert.equal(compile('$u1 = udpData(DEF_UDP_UINT);', { manifest: constantsManifest }).ok, true);
  assert.equal(compile('$s0 = udpData(DEF_UDP_TEXT);', { manifest: constantsManifest }).ok, true);
  assert.equal(compile('$a1 = udpData(DEF_UDP_BYTES);', { manifest: constantsManifest }).ok, true);

  const numericFromArray = compile('$u1 = udpData(DEF_UDP_BYTES);', { manifest: constantsManifest });
  assert.equal(numericFromArray.ok, false);
  assert.equal(numericFromArray.errors[0]?.code, 'E_TYPE');

  const stringFromNumber = compile('$s0 = udpData(DEF_UDP_UINT);', { manifest: constantsManifest });
  assert.equal(stringFromNumber.ok, false);
  assert.equal(stringFromNumber.errors[0]?.code, 'E_TYPE');

  const arrayFromNumber = compile('$a1 = udpData(DEF_UDP_UINT);', { manifest: constantsManifest });
  assert.equal(arrayFromNumber.ok, false);
  assert.equal(arrayFromNumber.errors[0]?.code, 'E_TYPE');
});

test('dynamic udpData type stays unchecked', () => {
  const result = compile(
    "on('udp', (peer, type, size) => { $u1 = udpData(type); });",
    { manifest: constantsManifest },
  );
  assert.equal(result.ok, true);
});

test('grouped constants do not leak into unrelated expressions', () => {
  const result = roundTrip('fade(0, 0, 1000);\n$u0 = 0;\n$u1 = 1;', constantsManifest);
  assert.doesNotMatch(result.source, /DEF_UDP_/);
});

test('ungrouped constants still decompile globally', () => {
  const manifest: CapabilityManifest = {
    ...DEFAULT_MANIFEST,
    constants: [{ name: 'DEF_ZERO', type: 'int', value: 0, description: 'zero' }],
  };
  const result = roundTrip('$u0 = 0;', manifest);
  assert.match(result.source, /DEF_ZERO/);
});

test('string, float and bool constants round-trip', () => {
  const manifest: CapabilityManifest = {
    ...DEFAULT_MANIFEST,
    constants: [
      { name: 'DEF_MODE_AUTO', type: 'string', value: 'auto', description: 'Auto' },
      { name: 'DEF_TEMP_MAX', type: 'float', value: 25.5, description: '°C' },
      { name: 'DEF_ON', type: 'bool', value: true, description: '1' },
    ],
  };
  const result = roundTrip(
    "$s0 = DEF_MODE_AUTO;\n$f0 = DEF_TEMP_MAX;\n$u0 = DEF_ON;",
    manifest,
  );
  assert.match(result.source, /DEF_MODE_AUTO/);
  assert.match(result.source, /DEF_TEMP_MAX/);
  assert.match(result.source, /DEF_ON/);
});

test('unknown constant is rejected', () => {
  const result = compile('$u0 = DEF_MISSING;', { manifest: constantsManifest });
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_UNKNOWN_CONSTANT');
});

test('udp send accepts text, number, array and a hex peer id', () => {
  const result = roundTrip("udp($p13, 'hi');\nudp($p13, 42);\nudp($p13, $a0);\nudp(0x00C49279, 1);");
  assert.match(result.source, /udp\(\$p13, 'hi'\);/);
  assert.match(result.source, /udp\(12882553, 1\);/);
});

test('read-only info field is rejected on write', () => {
  const result = compile('$info.freeHeap = 1;');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_DATA_READONLY');
});

test('read-only device field is rejected on write', () => {
  const result = compile('$device.now = 1;');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_DATA_READONLY');
});

test('operator precedence round-trips', () => {
  const result = roundTrip('$u0 = 1 + 2 * 3;');
  assert.equal(result.source, '$u0 = 1 + 2 * 3;\n');
});

test('parentheses are preserved by precedence', () => {
  const result = roundTrip('$u0 = (1 + 2) * 3;');
  assert.equal(result.source, '$u0 = (1 + 2) * 3;\n');
});

test('if/else round-trips', () => {
  const source = `$u0 = 1;
if ($u0 > 3) {
  $p2 = 255;
} else {
  $p2 = 0;
}`;
  const result = roundTrip(source);
  assert.match(result.source, /if \(\$u0 > 3\)/);
  assert.match(result.source, /else/);
});

test('while, break and continue round-trip', () => {
  const source = `$u0 = 0;
while ($u0 < 5) {
  $u0 = $u0 + 1;
  if ($u0 == 3) {
    continue;
  }
  log($u0);
}`;
  const result = roundTrip(source);
  assert.match(result.source, /while \(\$u0 < 5\)/);
  assert.match(result.source, /continue;/);
});

test('ternary round-trips', () => {
  const result = roundTrip('$u0 = $u1 > 0 ? 10 : 20;');
  assert.match(result.source, /\? 10 : 20/);
});

test('event handler round-trips', () => {
  const source = `on('btn') {
  log($e0, $e1);
  $p2 = 1;
}`;
  const result = roundTrip(source);
  assert.match(result.source, /on\('btn', \(gpio, value\) =>/);
  assert.match(result.source, /log\(gpio, value\)/);
});

test('wait normalizes to milliseconds', () => {
  const result = roundTrip('wait(1s);');
  assert.equal(result.source, 'wait(1000ms);\n');
});

test('external function round-trips', () => {
  const result = roundTrip('$u0 = fade(2, 255, 1000);');
  assert.match(result.source, /fade\(2, 255, 1000\)/);
});

test('array literal and indexing round-trip', () => {
  const result = roundTrip('$a0 = [1, 2, 3]; $u0 = $a0[1];');
  assert.match(result.source, /\[1, 2, 3\]/);
  assert.match(result.source, /\$a0\[1\]/);
});

test('data provider assignment round-trips', () => {
  const result = roundTrip('$info.date = 1700000000;');
  assert.match(result.source, /\$info\.date = 1700000000;/);
});

test('comments are ignored', () => {
  const result = roundTrip('// note\n$u0 = 1; /* inline */');
  assert.equal(result.source, '$u0 = 1;\n');
});

test('compile is deterministic', () => {
  const source = '$u0 = 1 + 2 * 3; log($u0);';
  const a = ok(compile(source));
  const b = ok(compile(source));
  assert.deepEqual(Array.from(a), Array.from(b));
});

test('container header and CRC are valid', () => {
  const bytes = ok(compile('$u0 = 1;'));
  const container = readContainer(bytes);
  assert.equal(container.header.magic, 'VBC1');
  assert.equal(container.header.version, 1);
  assert.equal(container.header.codeLength, container.code.length);
  assert.ok(container.header.constCount >= 0);

  const corrupted = new Uint8Array(bytes);
  corrupted[corrupted.length - 1] ^= 0xff;
  assert.throws(() => readContainer(corrupted), /CRC/);
});

test('unknown function is a compile error', () => {
  const result = compile('$u0 = nope(1);');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_UNKNOWN_FUNCTION');
});

test('wrong arity is a compile error', () => {
  const result = compile('fade(1, 2);');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_ARITY');
});

test('unknown event is a compile error', () => {
  const result = compile("on('nope') { }");
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_UNKNOWN_EVENT');
});

test('read-only event slot is rejected', () => {
  const result = compile('$e0 = 1;');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_READONLY');
});

test('slot range is checked', () => {
  const result = compile('$u10 = 1;');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_SLOT_RANGE');
});

test('wide port slots round-trip', () => {
  const result = roundTrip('$p17 = 255; $u0 = $p17; $p39 = 1;');
  assert.match(result.source, /\$p17 = 255;/);
  assert.match(result.source, /\$u0 = \$p17;/);
  assert.match(result.source, /\$p39 = 1;/);
});

test('port above 39 is rejected', () => {
  const result = compile('$p40 = 1;');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_SLOT_RANGE');
});

test('duplicate handler is rejected', () => {
  const result = compile("on('btn') { } on('btn') { }");
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_DUPLICATE_EVENT');
});

test('return outside handler is rejected', () => {
  const result = compile('return;');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_RETURN_SCOPE');
});

test('break outside loop is rejected', () => {
  const result = compile('break;');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_LOOP_SCOPE');
});

test('syntax error has a position', () => {
  const result = compile('if ($u0 > 1) { $u0 = 1;');
  assert.equal(result.ok, false);
  assert.ok(result.errors[0].code);
  assert.ok(result.errors[0].pos.line >= 1);
});

test('explicit return stays in handler', () => {
  const source = `on('btn') {
  if ($e1 == 1) {
    return;
  }
  $p2 = 0;
}`;
  const result = roundTrip(source);
  assert.match(result.source, /return;/);
});

test('studio examples compile', () => {
  for (const example of BYTECODE_EXAMPLES) {
    const result = compile(example.source);
    assert.ok(result.ok, `${example.name}: ${errorsText(result.errors)}`);
  }
});

test('call by name round-trips', () => {
  const result = roundTrip("call('blink', 1, 2);");
  assert.match(result.source, /call\('blink', 1, 2\);/);
});

test('call by name normalizes uppercase', () => {
  const result = compile("call('Blink');");
  assert.ok(result.ok, errorsText(result.errors));
  assert.ok(result.bytecode);
  const decoded = decompile(result.bytecode, { manifest: DEFAULT_MANIFEST });
  assert.ok(decoded.ok, errorsText(decoded.errors));
  assert.ok(decoded.source !== undefined);
  assert.match(decoded.source, /call\('blink'\);/);
});

test('call requires a string name', () => {
  const result = compile('call(1);');
  assert.equal(result.ok, false);
  assert.equal(result.errors[0].code, 'E_CALL_NAME');
});

test('call rejects invalid script names', () => {
  for (const source of ["call('bad name');", "call('1abc');", "call('abcdefghijklmnopq');"]) {
    const result = compile(source);
    assert.equal(result.ok, false);
    assert.equal(result.errors[0].code, 'E_CALL_NAME');
  }
});

test('container size is checked, not only code', () => {
  const source = Array.from({ length: 80 }, (_, i) => `log('k${i}');`).join('\n');
  const result = compile(source);
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_CODE_SIZE');
  assert.match(result.errors[0]?.message ?? '', /container is .* limit is 512/);
});

test('all shipped examples fit the 512-byte container', () => {
  for (const example of BYTECODE_EXAMPLES) {
    const result = compile(example.source);
    assert.ok(result.ok, `${example.name}: ${result.errors.map((err) => err.message).join('; ')}`);
    assert.ok(result.bytecode, `${example.name}: bytecode is missing`);
    assert.ok(result.bytecode.length <= DEFAULT_MANIFEST.maxCodeBytes, `${example.name}: ${result.bytecode.length} bytes`);
  }
});

test('named handler arguments round-trip', () => {
  const result = roundTrip(
    "on('btn_c', (gpio, value, count) => { log('x', gpio, value, count); });",
  );
  assert.match(result.source, /on\('btn_c', \(gpio, value, count\) =>/);
  assert.match(result.source, /log\('x', gpio, value, count\)/);
});

test('custom time handler round-trips with named arguments', () => {
  const result = roundTrip(
    "on('time', (hours, minutes) => { log('time', hours, minutes); });",
  );
  assert.match(result.source, /on\('time', \(hours, minutes\) =>/);
  assert.match(result.source, /log\('time', hours, minutes\)/);
});

test('time handler enforces its arity', () => {
  const result = compile("on('time', (a, b, c) => { });");
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_EVENT_ARITY');
});

test('handler arguments cannot exceed the event arity', () => {
  const result = compile("on('btn', (a, b, c) => { });");
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_EVENT_ARITY');
});

test('handler arguments are read-only', () => {
  const result = compile("on('btn_c', (gpio) => { gpio = 1; });");
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_READONLY');
});

test('duplicate handler arguments are rejected', () => {
  const result = compile("on('btn_c', (gpio, gpio) => { });");
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_DUPLICATE_PARAM');
});

test('reserved handler argument names are rejected', () => {
  const result = compile("on('btn', (log) => { });");
  assert.equal(result.ok, false);
  assert.equal(result.errors[0]?.code, 'E_PARAM_NAME');
});
