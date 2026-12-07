export const MB_TYPE_U16 = 0;
export const MB_TYPE_S16 = 1;
export const MB_TYPE_U32 = 2;
export const MB_TYPE_S32 = 3;
export const MB_TYPE_U64 = 4;
export const MB_TYPE_S64 = 5;
export const MB_TYPE_FLOAT32 = 6;
export const MB_TYPE_FLOAT64 = 7;
export const MB_TYPE_BOOL = 8;
export const MB_TYPE_STRING = 9;
export const MB_TYPE_BIT = 10;
export const MB_TYPE_ENUM = 11;
export const MB_TYPE_BCD = 12;

export const MB_FLAG_WORD_LITTLE = 1;
export const MB_FLAG_BYTE_LITTLE = 2;

export interface IBankPoint {
  type: number;
  registers: number;
  flags: number;
  scale: number;
  offset: number;
}

export interface IDecodedValue {
  value: number;
  text: string;
}

export const mbRegisters = (type: number, registers: number): number => {
  let minimum = 1;
  if (type === MB_TYPE_U32 || type === MB_TYPE_S32 || type === MB_TYPE_FLOAT32) minimum = 2;
  if (type === MB_TYPE_U64 || type === MB_TYPE_S64 || type === MB_TYPE_FLOAT64) minimum = 4;
  const count = registers || minimum;
  return Math.max(minimum, Math.min(count, 16));
};

const word = (cells: number[], index: number, byteLittle: boolean): number => {
  const cell = cells[index] ?? 0;
  if (byteLittle) return ((cell & 0xff) << 8) | (cell >> 8);
  return cell;
};

const u64 = (regs: number[]): number => Number(BigInt(regs[0]) * 0x100000000n + BigInt(regs[1]));
const s64 = (regs: number[]): number => {
  const raw = BigInt(regs[0]) * 0x100000000n + BigInt(regs[1]);
  const signed = raw >= 0x8000000000000000n ? raw - 0x10000000000000000n : raw;
  return Number(signed);
};

const floatFromBits = (bits: number): number => {
  const buffer = new ArrayBuffer(4);
  new DataView(buffer).setUint32(0, bits >>> 0, false);
  return new DataView(buffer).getFloat32(0, false);
};

const doubleFromBits = (high: number, low: number): number => {
  const buffer = new ArrayBuffer(8);
  const view = new DataView(buffer);
  view.setUint32(0, high >>> 0, false);
  view.setUint32(4, low >>> 0, false);
  return view.getFloat64(0, false);
};

export const decodeCells = (point: IBankPoint, cells: number[]): IDecodedValue => {
  const count = mbRegisters(point.type, point.registers);
  const byteLittle = Boolean(point.flags & MB_FLAG_BYTE_LITTLE);
  const wordLittle = Boolean(point.flags & MB_FLAG_WORD_LITTLE);

  const regs: number[] = [];
  for (let i = 0; i < count; i++) regs.push(word(cells, i, byteLittle));

  if (wordLittle) {
    if (count === 2) [regs[0], regs[1]] = [regs[1], regs[0]];
    else if (count === 4) {
      const swapped = [regs[3], regs[2], regs[1], regs[0]];
      for (let i = 0; i < 4; i++) regs[i] = swapped[i];
    }
  }

  let raw = 0;
  let text = '';

  switch (point.type) {
    case MB_TYPE_S16:
      raw = regs[0] > 0x7fff ? regs[0] - 0x10000 : regs[0];
      break;
    case MB_TYPE_U32:
      raw = regs[0] * 0x10000 + regs[1];
      break;
    case MB_TYPE_S32: {
      const value = regs[0] * 0x10000 + regs[1];
      raw = value > 0x7fffffff ? value - 0x100000000 : value;
      break;
    }
    case MB_TYPE_FLOAT32:
      raw = floatFromBits(regs[0] * 0x10000 + regs[1]);
      break;
    case MB_TYPE_U64:
      raw = u64([regs[0] * 0x10000 + regs[1], regs[2] * 0x10000 + regs[3]]);
      break;
    case MB_TYPE_S64:
      raw = s64([regs[0] * 0x10000 + regs[1], regs[2] * 0x10000 + regs[3]]);
      break;
    case MB_TYPE_FLOAT64:
      raw = doubleFromBits(regs[0] * 0x10000 + regs[1], regs[2] * 0x10000 + regs[3]);
      break;
    case MB_TYPE_STRING: {
      let out = '';
      for (let i = 0; i < count; i++) {
        const hi = (regs[i] >> 8) & 0xff;
        const lo = regs[i] & 0xff;
        if (hi) out += String.fromCharCode(hi);
        if (lo) out += String.fromCharCode(lo);
      }
      text = out;
      break;
    }
    case MB_TYPE_BCD:
      raw = ((regs[0] >> 12) & 0xf) * 1000 + ((regs[0] >> 8) & 0xf) * 100 + ((regs[0] >> 4) & 0xf) * 10 + (regs[0] & 0xf);
      break;
    default:
      raw = regs[0];
      break;
  }

  const scale = point.scale || 1;
  return { value: raw * scale + point.offset, text };
};
