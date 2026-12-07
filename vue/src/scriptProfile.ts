import type { CapabilityManifest } from 'vuesp-components/script/core';

import {
  SCRIPT_EVENTS,
  SCRIPT_EVENT_ARG_NAMES,
  SCRIPT_FUNCTIONS,
  SCRIPT_LIMITS,
} from '@/generated/scriptManifest';
import { SCRIPT_DATA } from '@/generated/scriptData';

const scriptDataKind = (kind: string): 'int' | 'uint' | 'float' | 'string' =>
  kind === 'uint' || kind === 'int' || kind === 'float' ? kind : 'string';

export const EVENT_ARG_NAMES = SCRIPT_EVENT_ARG_NAMES;

export const DEFAULT_MANIFEST: CapabilityManifest = {
  vm: 1,
  maxScripts: SCRIPT_LIMITS.maxSavedScripts,
  cacheSlots: SCRIPT_LIMITS.cacheSlots,
  maxCodeBytes: SCRIPT_LIMITS.maxCodeBytes,
  maxStack: SCRIPT_LIMITS.stackSize,
  vars: SCRIPT_LIMITS.vars,
  maxStringLen: SCRIPT_LIMITS.maxStringLen,
  maxArrayLen: SCRIPT_LIMITS.maxArrayLen,
  functions: SCRIPT_FUNCTIONS.map(({ id, name, min, max, ret }) => ({ id, name, min, max, ret })),
  events: SCRIPT_EVENTS.map(({ id, name, params, args }) => ({ id, name, params, args })),
  dataVars: SCRIPT_DATA.map((item) => ({
    name: `$${item.struct}.${item.name}`,
    kind: scriptDataKind(item.kind),
    writable: item.writable,
  })),
  limits: {
    instrPerTick: SCRIPT_LIMITS.instrPerTick,
    usPerTick: SCRIPT_LIMITS.usPerTick,
    updateBudgetUs: SCRIPT_LIMITS.updateBudgetUs,
  },
};
