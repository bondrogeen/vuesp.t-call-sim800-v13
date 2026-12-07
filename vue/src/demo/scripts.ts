import { BYTECODE_EXAMPLES, compile, configureScriptCore } from 'vuesp-components/script/core';

import { DEFAULT_MANIFEST, EVENT_ARG_NAMES } from '@/scriptProfile';
import { SCRIPT } from '@/generated/protocol';

export interface IDemoScript {
	source: string;
	bytes: Uint8Array;
	state: number;
}

const DEMO_SCRIPT_NAMES = new Set([
	'boot',
	'blink',
	'button_toggle',
	'button_long',
	'thermo_fan',
	'adc_alarm',
	'pwm_dimmer',
	'heartbeat',
	'counter',
	'time',
]);

export const createDemoScripts = (): Map<string, IDemoScript> => {
	configureScriptCore({ manifest: DEFAULT_MANIFEST, eventArgNames: EVENT_ARG_NAMES });
	const scripts = new Map<string, IDemoScript>();

	for (const example of BYTECODE_EXAMPLES) {
		if (!DEMO_SCRIPT_NAMES.has(example.name)) continue;
		const result = compile(example.source, { manifest: DEFAULT_MANIFEST });
		if (!result.ok || !result.bytecode) {
			console.warn(`[demo] failed to compile script "${example.name}"`, result.errors);
			continue;
		}
		scripts.set(example.name, {
			source: example.source,
			bytes: new Uint8Array(result.bytecode),
			state:
				example.name === 'boot'
					? SCRIPT.STATE_LOADED | SCRIPT.STATE_BOOT
					: SCRIPT.STATE_LOADED,
		});
	}

	return scripts;
};
