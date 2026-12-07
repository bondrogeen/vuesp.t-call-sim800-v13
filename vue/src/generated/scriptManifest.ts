// AUTO-GENERATED from vuesp.config.yaml — do not edit by hand.
// Run: node scripts/generators/script-manifest.mjs

export const SCRIPT_EVENTS = [
  { id: 1, name: 'btn', params: 2, args: ['gpio', 'value'], description: 'button edge' },
  { id: 2, name: 'btn_c', params: 3, args: ['gpio', 'value', 'count'], description: 'button click' },
  { id: 3, name: 'btn_l', params: 2, args: ['gpio', 'value'], description: 'button long press' },
  { id: 4, name: 'btn_r', params: 2, args: ['gpio', 'value'], description: 'button hold repeat' },
  { id: 6, name: 'time', params: 2, args: ['hours', 'minutes'], description: 'uptime clock' },
  { id: 10, name: 'udp', params: 3, args: ['peer', 'type', 'size'], description: 'UDP packet' },
  { id: 11, name: 'sms', params: 1, args: ['index'], description: 'incoming SMS stored in RAM' },
] as const;

export const SCRIPT_EVENT_ARG_NAMES: Readonly<Record<string, readonly string[]>> = {
  btn: ['gpio', 'value'],
  btn_c: ['gpio', 'value', 'count'],
  btn_l: ['gpio', 'value'],
  btn_r: ['gpio', 'value'],
  time: ['hours', 'minutes'],
  udp: ['peer', 'type', 'size'],
  sms: ['index'],
};

export const SCRIPT_FUNCTIONS = [
  { id: 1, name: 'fade', min: 3, max: 3, ret: 'int', description: 'PWM fade' },
  { id: 2, name: 'udp', min: 2, max: 2, ret: 'int', description: 'send UDP data' },
  { id: 8, name: 'udpData', min: 1, max: 1, ret: 'any', description: 'read UDP payload' },
  { id: 14, name: 'ds', min: 1, max: 1, ret: 'float', description: 'Dallas temperature' },
  { id: 15, name: 'dsCount', min: 0, max: 0, ret: 'uint', description: 'Dallas sensor count' },
  { id: 30, name: 'smsSend', min: 2, max: 2, ret: 'int', description: 'send SMS, returns 0 when queued' },
  { id: 31, name: 'smsCount', min: 0, max: 0, ret: 'uint', description: 'number of SMS stored in RAM' },
  { id: 32, name: 'smsRead', min: 1, max: 1, ret: 'string', description: 'SMS text by index' },
  { id: 33, name: 'gsmCsq', min: 0, max: 0, ret: 'int', description: 'signal level, -1 when the modem is off' },
  { id: 34, name: 'gsmReg', min: 0, max: 0, ret: 'int', description: 'network registration state' },
  { id: 35, name: 'gsmPower', min: 1, max: 1, ret: 'int', description: 'turn the modem on or off' },
] as const;

export const SCRIPT_LIMITS = {
  maxSavedScripts: 15,
  cacheSlots: 6,
  maxScripts: 15,
  maxContexts: 15,
  maxCodeBytes: 512,
  stackSize: 64,
  scratchBytes: 256,
  maxStringLen: 160,
  maxArrayLen: 64,
  maxEventParams: 4,
  instrPerTick: 32,
  usPerTick: 300,
  updateBudgetUs: 3000,
  vars: { u: 10, i: 10, f: 5, s: 2, a: 5, p: 40, e: 4, c: 4 },
} as const;
