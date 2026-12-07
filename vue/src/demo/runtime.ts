import VuespStructModule from 'vuesp-struct';
import { CMD, ENUMS, KEY, PORT, SCRIPT, SCRIPTACT, SCRIPTRES, STRUCTS } from '@/generated/protocol';
import { DEFAULT_MANIFEST } from '@/scriptProfile';
import { createDemoFileSystem } from './filesystem';
import { createDemoScripts } from './scripts';

const VuespStruct = (VuespStructModule as unknown as { default?: typeof VuespStructModule }).default ?? VuespStructModule;

type TMessageHandler = ((event: MessageEvent) => void) | null;
type TEventHandler = ((event: Event) => void) | null;
type TCloseHandler = ((event: CloseEvent) => void) | null;
type TDemoTimer = ReturnType<typeof setTimeout> | ReturnType<typeof setInterval>;

const encoder = new TextEncoder();
const decoder = new TextDecoder();
const TEXT_UPLOAD_PATTERN = /\.(json|log|md|txt|vsp|html|js|css)$/i;

const truncateUtf8 = (text: string, maxBytes: number): string => {
	if (encoder.encode(text).byteLength <= maxBytes) return text;
	let result = '';
	let size = 0;
	for (const char of text) {
		const charSize = encoder.encode(char).byteLength;
		if (size + charSize > maxBytes) break;
		result += char;
		size += charSize;
	}
	return result;
};

const LIST_ALL = 0xff;

const buildPort = (gpio: number, overrides: Record<string, unknown> = {}) => ({
	gpio,
	value: 0,
	mode: PORT.OUTPUT,
	interrupt: 0,
	list: LIST_ALL,
	disabled: 0,
	isButton: 0,
	command: 0,
	isPressed: 0,
	count: 0,
	empty: 0,
	valueOld: 0,
	pressStart: 0,
	...overrides,
});

const jsonResponse = (body: unknown): Response =>
	new Response(JSON.stringify(body), {
		status: 200,
		headers: { 'Content-Type': 'application/json; charset=utf-8' },
	});

const textResponse = (body: string, contentType = 'text/plain; charset=utf-8'): Response =>
	new Response(body, { status: 200, headers: { 'Content-Type': contentType } });

const readRequestBody = async (body: BodyInit | null | undefined): Promise<ArrayBuffer> => {
	if (!body) return new ArrayBuffer(0);
	return new Response(body).arrayBuffer();
};


const installBadge = (firmwareVersion: string): void => {
	if (typeof document === 'undefined' || document.getElementById('vuesp-demo-badge')) return;

	const badge = document.createElement('div');
	badge.id = 'vuesp-demo-badge';
	badge.style.cssText = [
		'position:fixed',
		'right:16px',
		'bottom:16px',
		'z-index:2147483647',
		'display:flex',
		'align-items:center',
		'gap:10px',
		'padding:8px 10px',
		'border:1px solid rgba(255,255,255,.18)',
		'border-radius:8px',
		'background:rgba(6,11,40,.92)',
		'box-shadow:0 18px 50px -24px rgba(0,0,0,.9)',
		'backdrop-filter:blur(12px)',
		'color:var(--color-gray-light-30)',
		'font:12px/1.2 Roboto,system-ui,sans-serif',
	].join(';');

	const text = document.createElement('span');
	text.textContent = `Демо · Vuesp ${firmwareVersion}`;

	const reset = document.createElement('button');
	reset.type = 'button';
	reset.textContent = 'Сбросить';
	reset.style.cssText = 'border:1px solid rgba(255,255,255,.18);border-radius:6px;background:rgba(255,255,255,.08);color:inherit;font:inherit;padding:4px 8px;cursor:pointer';
	reset.onclick = () => window.location.reload();

	badge.append(text, reset);
	document.body.appendChild(badge);
};

export const installDemoRuntime = (): void => {
	const demoWindow = window as unknown as { __VUESP_DEMO__?: boolean };
	if (demoWindow.__VUESP_DEMO__) return;
	demoWindow.__VUESP_DEMO__ = true;

	try {
		localStorage.setItem('isShow', 'true');
		if (!localStorage.getItem('theme')) localStorage.setItem('theme', 'dark');
		if (!localStorage.getItem('locale')) localStorage.setItem('locale', 'ru');
	} catch {
	}

	const data = __DEMO_DATA__;
	const dashboardJson = data.dashboardJson;
	let blocksJson = sessionStorage.getItem('vuesp.demo.blocks') ?? JSON.stringify({ v: 1, b: [] });
	const filesystem = createDemoFileSystem({
		'/tmp/dashboard.json': dashboardJson,
		'/tmp/blocks.json': blocksJson,
	});
	const firmwareVersion = data.firmwareVersion;
	const versionLabel = firmwareVersion.join('.');
	const scripts = createDemoScripts();

	class DemoWebSocket {
		static readonly CONNECTING = 0;
		static readonly OPEN = 1;
		static readonly CLOSING = 2;
		static readonly CLOSED = 3;

		readonly CONNECTING = 0;
		readonly OPEN = 1;
		readonly CLOSING = 2;
		readonly CLOSED = 3;

		readyState = DemoWebSocket.CONNECTING;
		binaryType: BinaryType = 'arraybuffer';
		url: string;
		onopen: TEventHandler = null;
		onmessage: TMessageHandler = null;
		onclose: TCloseHandler = null;
		onerror: TEventHandler = null;
		keepAlive: ReturnType<typeof setInterval> | null = null;

		constructor(url: string | URL) {
			this.url = String(url);
			sockets.add(this);
			setTimeout(() => {
				this.readyState = DemoWebSocket.OPEN;
				this.onopen?.(new Event('open'));
				startSession(this);
			}, 60);
		}

		send(data: string | ArrayBufferLike | Blob | ArrayBufferView): void {
			if (this.readyState !== DemoWebSocket.OPEN) return;
			const buffer = data instanceof ArrayBuffer ? new Uint8Array(data) : ArrayBuffer.isView(data) ? new Uint8Array(data.buffer, data.byteOffset, data.byteLength) : null;
			if (!buffer) return;
			handleFrame(this, buffer);
		}

		close(code = 1000, reason = ''): void {
			if (this.readyState === DemoWebSocket.CLOSED) return;
			if (this.keepAlive) clearInterval(this.keepAlive);
			this.keepAlive = null;
			this.readyState = DemoWebSocket.CLOSED;
			sockets.delete(this);
			stopAllScripts();
			this.onclose?.(new CloseEvent('close', { code, reason, wasClean: true }));
		}

		addEventListener(type: string, listener: EventListenerOrEventListenerObject | null): void {
			if (!listener) return;
			const call = (event: Event) => (typeof listener === 'function' ? listener(event) : listener.handleEvent(event));
			if (type === 'open') this.onopen = call;
			if (type === 'message') this.onmessage = call as TMessageHandler;
			if (type === 'close') this.onclose = call as TCloseHandler;
			if (type === 'error') this.onerror = call;
		}

		removeEventListener(): void {
		}
	}

	const sockets = new Set<DemoWebSocket>();
	const scriptTimers = new Map<string, TDemoTimer[]>();

	const struct = new VuespStruct();
	struct.init({ enums: ENUMS, structs: STRUCTS });

	const now = Math.floor(Date.now() / 1000);
	const deviceFields: ReadonlyArray<{ name: string }> = STRUCTS.Device;
	const names = new Set(deviceFields.map((field) => field.name));

	const deviceState = {
		info: {
			firmware: firmwareVersion,
			totalBytes: filesystem.totalBytes,
			usedBytes: filesystem.usedBytes(),
			id: 0xda129b,
			uptime: 4 * 3600 + 45 * 60 + 19,
			date: Math.floor(Date.now() / 1000),
			name: 'VUESP-DEMO',
			board: 1,
			freeHeap: 148 * 1024,
			minFreeHeap: 96 * 1024,
			maxBlock: 110 * 1024,
			stackFree: 2560,
			fragmentation: 3,
			loopLastUs: 850,
			loopMaxUs: 12400,
			loopP95Us: 2100,
			loopCount: 128400,
			clients: 1,
			scripts: scripts.size,
			peers: 1,
			wifi: 1,
			diagnostics: 0,
			ethernet: 0,
			ethSpeed: 0,
			ethIp: [0, 0, 0, 0],
		},
		settings: {
			wifiDhcp: 1,
			wifiMode: 1,
			authMode: 0,
			version: 1,
			device: 0,
			discovery: 0,
			discoveryInterval: 5,
			discoveryPort: 0,
			wifiIp: [192, 168, 1, 100],
			wifiSubnet: [255, 255, 255, 0],
			wifiGateway: [192, 168, 1, 1],
			wifiDns: [192, 168, 1, 1],
			wifiSsid: 'Vuesp Demo',
			wifiPass: '',
			authLogin: 'admin',
			authPass: '',
			ethEnabled: 0,
			ethDhcp: 1,
			ethIp: [192, 168, 1, 13],
			ethSubnet: [255, 255, 255, 0],
			ethGateway: [192, 168, 1, 1],
			ethDns: [8, 8, 8, 8],
		},
		device: {
			key: 0,
			command: 0,
			analog: 512,
			now,
			list: 2,
			message: 'text',
			...(names.has('pwm') ? { pwm: 128 } : {}),
		} as Record<string, unknown>,
		buffer: {
			empty: 0,
			head: 0,
			tail: 0,
			count: 128,
			data: Array.from({ length: 256 }, (_, index) => Math.round(24 + 4 * Math.sin(index / 9))),
		},
		dallas: [
			{ command: 0, index: 0, gpio: 32, address: [0x28, 0xaa, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66], temp: 23.4 },
			{ command: 1, index: 1, gpio: 32, address: [0x28, 0xbb, 0x11, 0x22, 0x33, 0x44, 0x55, 0x77], temp: 18.7 },
		],
		ports: new Map<number, Record<string, unknown>>([
			[2, buildPort(2, { mode: PORT.INPUT_PULLUP, value: 1, interrupt: 2, isButton: 1 })],
			[4, buildPort(4, { value: 1 })],
			[5, buildPort(5, { value: 1 })],
			[12, buildPort(12, { value: 0 })],
			[13, buildPort(13, { value: 0 })],
			[14, buildPort(14, { mode: PORT.PWM, value: 128 })],
			[15, buildPort(15, { mode: PORT.INPUT, value: 1, interrupt: 3, isButton: 1 })],
			[16, buildPort(16, { mode: PORT.ADC, value: 512 })],
			[17, buildPort(17, { mode: PORT.ADC, value: 23 })],
			[18, buildPort(18, { mode: PORT.DAC, value: 128 })],
			[19, buildPort(19, { mode: PORT.ONEWIRE, value: 0 })],
		]),
		scanList: [
			{ id: 0, isHidden: 0, encryptionType: 4, channel: 1, rssi: -42, ssid: 'Vuesp Demo' },
			{ id: 1, isHidden: 0, encryptionType: 4, channel: 6, rssi: -61, ssid: 'Home-2.4G' },
			{ id: 2, isHidden: 1, encryptionType: 0, channel: 11, rssi: -78, ssid: '' },
		],
	};

	const encode = (key: string, payload?: Record<string, unknown>) => {
		try {
			const buffer = payload ? struct.set(key, payload as never) : struct.set(key);
			return buffer ? new Uint8Array(buffer as ArrayBuffer) : null;
		} catch {
			return null;
		}
	};

	const send = (socket: DemoWebSocket, key: string, payload?: Record<string, unknown>) => {
		const bytes = encode(key, payload);
		if (!bytes || socket.readyState !== DemoWebSocket.OPEN) return;
		try {
			socket.onmessage?.(new MessageEvent('message', { data: bytes.buffer }));
		} catch {
			/* keep the demo session alive on malformed payloads */
		}
	};

	const sendPorts = (socket: DemoWebSocket, ports: Array<Record<string, unknown>>) => {
		for (const port of ports) send(socket, 'PORT', port);
	};

	const updateFilesInfo = (): void => {
		deviceState.info.usedBytes = filesystem.usedBytes();
		deviceState.info.totalBytes = filesystem.totalBytes;
		for (const socket of sockets) send(socket, 'INFO', deviceState.info);
	};

	const startSession = (socket: DemoWebSocket) => {
		send(socket, 'INFO', deviceState.info);
		send(socket, 'SETTINGS', deviceState.settings);
		deviceState.device.now = Math.floor(Date.now() / 1000);
		send(socket, 'DEVICE', deviceState.device);
		send(socket, 'BUFFER', deviceState.buffer);
		sendPorts(socket, [...deviceState.ports.values()]);
		for (const sensor of deviceState.dallas) send(socket, 'DALLAS', sensor);
		if (socket.keepAlive) clearInterval(socket.keepAlive);
		socket.keepAlive = setInterval(() => send(socket, 'PING'), 2000);
	};

	const scheduleTimeout = (name: string, fn: () => void, ms: number): void => {
		const timer = setTimeout(fn, ms);
		const timers = scriptTimers.get(name) ?? [];
		timers.push(timer);
		scriptTimers.set(name, timers);
	};

	const scheduleInterval = (name: string, fn: () => void, ms: number): void => {
		const timer = setInterval(fn, ms);
		const timers = scriptTimers.get(name) ?? [];
		timers.push(timer);
		scriptTimers.set(name, timers);
	};

	const clearScriptTimers = (name: string): void => {
		const timers = scriptTimers.get(name);
		if (!timers) return;
		for (const timer of timers) {
			clearTimeout(timer);
			clearInterval(timer);
		}
		scriptTimers.delete(name);
	};

	const stopAllScripts = (): void => {
		for (const name of [...scriptTimers.keys()]) clearScriptTimers(name);
		for (const [name, script] of scripts) {
			script.state = SCRIPT.STATE_LOADED | (name === 'boot' ? SCRIPT.STATE_BOOT : 0);
		}
	};

	const emitScriptStatus = (socket: DemoWebSocket, result: number, state: number, requestId: number, name: string): void => {
		send(socket, 'SCRIPTSTATUS', {
			result,
			state,
			packError: 0,
			requestId,
			error: 0,
			errorPc: 0,
			name: truncateUtf8(name, 15),
		});
	};

	const broadcastScriptStatus = (result: number, state: number, requestId: number, name: string): void => {
		for (const socket of sockets) emitScriptStatus(socket, result, state, requestId, name);
	};

	const updateScriptInfo = (): void => {
		deviceState.info.scripts = scripts.size;
		for (const socket of sockets) send(socket, 'INFO', deviceState.info);
	};

	const emitLog = (socket: DemoWebSocket, text: string): void => {
		const clamped = truncateUtf8(text, 255);
		send(socket, 'MESSAGE', {
			type: 0,
			id: 0,
			active: 1,
			handler: 0,
			index: 0,
			len: encoder.encode(clamped).byteLength,
			date: Math.floor(Date.now() / 1000),
			text: clamped,
		});
	};

	const setPortValue = (socket: DemoWebSocket, gpio: number, value: number): void => {
		const port = deviceState.ports.get(gpio);
		if (!port) return;
		port.value = value;
		port.valueOld = value;
		send(socket, 'PORT', port);
	};

	const finishScript = (socket: DemoWebSocket, name: string): void => {
		clearScriptTimers(name);
		const script = scripts.get(name);
		if (!script) return;
		script.state = SCRIPT.STATE_LOADED;
		updateScriptInfo();
		emitScriptStatus(socket, SCRIPTRES.OK, script.state, 0, name);
	};

	const pulseButton = (socket: DemoWebSocket, name: string): void => {
		setPortValue(socket, 2, 1);
		scheduleTimeout(name, () => setPortValue(socket, 2, 0), 120);
	};

	const runInfoBehavior = (socket: DemoWebSocket): void => {
		emitLog(socket, `info ${firmwareVersion.join('.')} ${Math.floor(Date.now() / 1000)}`);
	};

	const runBlink = (socket: DemoWebSocket, name: string): void => {
		let phase = 0;
		let cycles = 0;
		scheduleInterval(name, () => {
			if (phase === 0) {
				setPortValue(socket, 13, 255);
				emitLog(socket, 'blink 13 255');
				phase = 1;
				return;
			}
			setPortValue(socket, 13, 0);
			emitLog(socket, 'blink 13 0');
			phase = 0;
			cycles += 1;
			if (cycles >= 5) finishScript(socket, name);
		}, 500);
	};

	const startScript = (socket: DemoWebSocket, name: string): void => {
		clearScriptTimers(name);
		switch (name) {
			case 'blink':
				runBlink(socket, name);
				break;
			case 'heartbeat': {
				let beat = 0;
				let value = 0;
				scheduleInterval(name, () => {
					beat += 1;
					value = value ? 0 : 255;
					setPortValue(socket, 14, value);
					emitLog(socket, `beat ${beat}`);
				}, 1000);
				break;
			}
			case 'counter': {
				let count = 1;
				scheduleInterval(name, () => {
					if (count <= 5) {
						emitLog(socket, `counter ${count}`);
						count += 1;
						return;
					}
					emitLog(socket, 'done');
					finishScript(socket, name);
				}, 1000);
				break;
			}
			case 'thermo_fan': {
				const adcValues = [600, 700, 800, 900, 950, 850, 700, 620];
				let index = 0;
				let p13 = 0;
				scheduleInterval(name, () => {
					const adc = adcValues[index % adcValues.length] ?? 600;
					index += 1;
					const temp = (adc * 330) / 1023;
					if (temp > 30) p13 = 255;
					if (temp < 27) p13 = 0;
					setPortValue(socket, 17, adc);
					setPortValue(socket, 13, p13);
					emitLog(socket, `temp ${temp.toFixed(1)} ${adc} ${p13}`);
				}, 2000);
				break;
			}
			case 'adc_alarm': {
				const adcValues = [450, 550, 650, 720, 760, 690, 520, 470];
				let index = 0;
				let p12 = 0;
				scheduleInterval(name, () => {
					const adc = adcValues[index % adcValues.length] ?? 450;
					index += 1;
					if (adc > 700) p12 = 1;
					if (adc < 500) p12 = 0;
					setPortValue(socket, 17, adc);
					setPortValue(socket, 12, p12);
					emitLog(socket, `adc ${adc} ${p12}`);
				}, 500);
				break;
			}
			case 'button_toggle': {
				let value = 0;
				scheduleInterval(name, () => {
					pulseButton(socket, name);
					value = value ? 0 : 1;
					setPortValue(socket, 12, value);
					emitLog(socket, `relay 2 ${value}`);
				}, 5000);
				break;
			}
			case 'button_long': {
				let count = 0;
				let value = 0;
				scheduleInterval(name, () => {
					count += 1;
					pulseButton(socket, name);
					value = value ? 0 : 255;
					setPortValue(socket, 13, value);
					emitLog(socket, `click 2 ${count} ${value}`);
				}, 5000);
				break;
			}
			case 'pwm_dimmer': {
				let value = 64;
				scheduleInterval(name, () => {
					value = (value + 64) % 256;
					pulseButton(socket, name);
					setPortValue(socket, 13, value);
					emitLog(socket, `brightness 2 ${value}`);
				}, 5000);
				break;
			}
			case 'boot':
				emitLog(socket, `boot ${firmwareVersion.join('.')}`);
				setPortValue(socket, 13, 128);
				scheduleTimeout(name, () => {
					setPortValue(socket, 13, 0);
					finishScript(socket, name);
				}, 500);
				break;
			case 'time': {
				const emitTime = () => {
					const date = new Date();
					emitLog(socket, `time ${date.getHours()} ${date.getMinutes()}`);
				};
				emitTime();
				scheduleInterval(name, emitTime, 30000);
				break;
			}
			case 'expressions':
				emitLog(socket, 'sum 10 mul 21 mod 1');
				emitLog(socket, 'text Vuesp len 5');
				finishScript(socket, name);
				break;
			case 'array':
				emitLog(socket, 'len 3 first 1');
				emitLog(socket, 'new 10');
				finishScript(socket, name);
				break;
			case 'info':
				runInfoBehavior(socket);
				finishScript(socket, name);
				break;
			case 'chain':
				emitLog(socket, 'call info');
				runInfoBehavior(socket);
				emitLog(socket, 'call blink');
				runBlink(socket, name);
				break;
			default:
				emitLog(socket, `script ${name} started`);
				break;
		}
	};

	const decodeFrame = (bytes: Uint8Array): { key?: number; object?: Record<string, unknown> } | null => {
		try {
			return struct.get(bytes.buffer as ArrayBuffer) as { key?: number; object?: Record<string, unknown> } | null;
		} catch {
			return typeof bytes[0] === 'number' ? { key: bytes[0], object: {} } : null;
		}
	};

	const handleFrame = (socket: DemoWebSocket, bytes: Uint8Array) => {
		const message = decodeFrame(bytes);
		if (!message || typeof message.key !== 'number') return;

		switch (message.key) {
			case KEY.INFO:
				deviceState.info.diagnostics = (message.object as { diagnostics?: number } | undefined)?.diagnostics ? 1 : 0;
				send(socket, 'INFO', deviceState.info);
				break;
			case KEY.SETTINGS:
				send(socket, 'SETTINGS', deviceState.settings);
				break;
			case KEY.DEVICE:
				deviceState.device.now = Math.floor(Date.now() / 1000);
				send(socket, 'DEVICE', deviceState.device);
				break;
			case KEY.PORT: {
				const object = (message.object ?? {}) as { command?: number; gpio?: number; value?: number; mode?: number; interrupt?: number; isButton?: number };
				const command = object.command ?? 0;
				if (command === CMD.GET_ALL) {
					sendPorts(socket, [...deviceState.ports.values()]);
					break;
				}
				const port = deviceState.ports.get(object.gpio ?? -1);
				if (!port) break;
				if (command === CMD.SET || command === CMD.CHANGE) {
					Object.assign(port, {
						value: object.value ?? port.value,
						mode: object.mode ?? port.mode,
						interrupt: object.interrupt ?? port.interrupt,
						isButton: object.isButton ?? port.isButton,
					});
				}
				if (command !== CMD.SAVE) send(socket, 'PORT', port);
				break;
			}
			case KEY.SCRIPTCMD: {
				const object = (message.object ?? {}) as { action?: number; requestId?: number; name?: string };
				const action = object.action ?? SCRIPTACT.STATUS;
				const requestId = object.requestId ?? 0;
				const requestName = truncateUtf8(object.name ?? '', 15);
				switch (action) {
					case SCRIPTACT.STATUS: {
						const script = requestName ? scripts.get(requestName) : undefined;
						emitScriptStatus(socket, SCRIPTRES.OK, script?.state ?? 0, requestId, script ? requestName : '');
						break;
					}
					case SCRIPTACT.RUN: {
						const script = scripts.get(requestName);
						if (!script) {
							emitScriptStatus(socket, SCRIPTRES.NOT_FOUND, 0, requestId, requestName);
							break;
						}
						clearScriptTimers(requestName);
						script.state = SCRIPT.STATE_LOADED | SCRIPT.STATE_ACTIVE;
						emitScriptStatus(socket, SCRIPTRES.OK, script.state, requestId, requestName);
						startScript(socket, requestName);
						updateScriptInfo();
						break;
					}
					case SCRIPTACT.STOP: {
						const script = scripts.get(requestName);
						if (!script) {
							emitScriptStatus(socket, SCRIPTRES.NOT_FOUND, 0, requestId, requestName);
							break;
						}
						clearScriptTimers(requestName);
						script.state = SCRIPT.STATE_LOADED;
						emitScriptStatus(socket, SCRIPTRES.OK, script.state, requestId, requestName);
						updateScriptInfo();
						break;
					}
					case SCRIPTACT.STOP_ALL:
						stopAllScripts();
						emitScriptStatus(socket, SCRIPTRES.OK, 0, requestId, '');
						updateScriptInfo();
						break;
					case SCRIPTACT.REMOVE: {
						const script = scripts.get(requestName);
						if (!script) {
							emitScriptStatus(socket, SCRIPTRES.NOT_FOUND, 0, requestId, requestName);
							break;
						}
						clearScriptTimers(requestName);
						scripts.delete(requestName);
						emitScriptStatus(socket, SCRIPTRES.OK, 0, requestId, requestName);
						updateScriptInfo();
						break;
					}
					case SCRIPTACT.SAVE: {
						const script = scripts.get(requestName);
						if (!script) {
							emitScriptStatus(socket, SCRIPTRES.NOT_FOUND, 0, requestId, requestName);
							break;
						}
						script.state = SCRIPT.STATE_LOADED;
						emitScriptStatus(socket, SCRIPTRES.OK, script.state, requestId, requestName);
						break;
					}
					default:
						emitScriptStatus(socket, SCRIPTRES.INVALID, 0, requestId, requestName);
						break;
				}
				break;
			}
			case KEY.BUFFER:
				send(socket, 'BUFFER', deviceState.buffer);
				break;
			case KEY.DALLAS:
				for (const sensor of deviceState.dallas) send(socket, 'DALLAS', sensor);
				break;
			case KEY.DISCOVERY:
				break;
			case KEY.FILES: {
				const object = (message.object ?? {}) as { command?: number; name?: string };
				const command = object.command ?? CMD.NONE;
				if (command !== CMD.GET && command !== CMD.NONE) break;
				const path = filesystem.normalize(object.name ?? '/');
				for (const entry of filesystem.list(path)) send(socket, 'FILES', { command: CMD.NONE, ...entry });
				break;
			}
			case KEY.SCAN:
				for (const network of deviceState.scanList) send(socket, 'SCAN', network);
				break;
			case KEY.REBOOT:
				break;
			case KEY.PING:
				send(socket, 'PING');
				break;
			default:
				break;
		}
	};

	const nativeFetch = window.fetch.bind(window);
	window.fetch = async (input: RequestInfo | URL, init?: RequestInit): Promise<Response> => {
		const raw = typeof input === 'string' ? input : input instanceof URL ? input.toString() : input.url;
		const url = new URL(raw, window.location.href);
		const path = url.pathname;

		if (path.endsWith('/vm/capabilities')) return jsonResponse(DEFAULT_MANIFEST);
		if (path.endsWith('/vm/list')) {
			return jsonResponse([...scripts].map(([name, script]) => ({ name, state: script.state })));
		}
		if (path.endsWith('/vm/bytecode')) {
			const method = (init?.method ?? 'GET').toUpperCase();
			const name = url.searchParams.get('name') ?? '';
			if (method !== 'POST') {
				const script = scripts.get(name);
				if (!script) return new Response('Not found', { status: 404 });
				const bytes = new Uint8Array(script.bytes);
				return new Response(bytes.buffer, {
					status: 200,
					headers: { 'Content-Type': 'application/octet-stream' },
				});
			}
			const request = Number(url.searchParams.get('request') ?? '0');
			const requestId = Number.isFinite(request) ? request : 0;
			const run = url.searchParams.get('run') === '1';
			const scriptName = name.trim();
			if (!/^[a-z_][a-z0-9_-]{0,14}$/.test(scriptName)) {
				return jsonResponse({ state: false, request: requestId });
			}
			const existing = scripts.get(scriptName);
			if (!existing && scripts.size >= (DEFAULT_MANIFEST.maxScripts ?? 15)) {
				setTimeout(() => broadcastScriptStatus(SCRIPTRES.NO_SPACE, 0, requestId, scriptName), 0);
				return jsonResponse({ state: false, request: requestId });
			}
			const bytes = new Uint8Array(await readRequestBody(init?.body));
			clearScriptTimers(scriptName);
			const state = SCRIPT.STATE_LOADED | (run ? SCRIPT.STATE_ACTIVE : 0);
			scripts.set(scriptName, {
				source: existing?.source ?? '',
				bytes,
				state,
			});
			updateScriptInfo();
			if (run) {
				const target = [...sockets].find((socket) => socket.readyState === DemoWebSocket.OPEN);
				if (target) startScript(target, scriptName);
			}
			setTimeout(() => broadcastScriptStatus(SCRIPTRES.OK, state, requestId, scriptName), 0);
			return jsonResponse({ state: true, request: requestId });
		}
		if (path.endsWith('/default.json')) return textResponse(data.defaultJson, 'application/json; charset=utf-8');
		if (path.endsWith('/fs')) {
			const method = (init?.method ?? 'GET').toUpperCase();
			const file = url.searchParams.get('file') ?? '';
			if (method === 'GET') {
				const content = filesystem.read(file);
				if (content === null) return new Response('Not found', { status: 404 });
				const body: BodyInit = typeof content === 'string' ? content : new Uint8Array(content).buffer;
				return new Response(body, {
					status: 200,
					headers: { 'Content-Type': filesystem.contentType(file) },
				});
			}
			if (method === 'POST' && url.searchParams.get('format') === 'true') {
				filesystem.format();
				const restored = filesystem.read('/tmp/blocks.json');
				blocksJson = typeof restored === 'string' ? restored : `${JSON.stringify({ v: 1, b: [] }, null, 2)}\n`;
				sessionStorage.setItem('vuesp.demo.blocks', blocksJson);
				updateFilesInfo();
				return jsonResponse({ state: 1 });
			}
			if (method === 'DELETE') {
				const result = filesystem.remove(file);
				if (result === 'ok') updateFilesInfo();
				return jsonResponse({ state: result === 'ok' ? 1 : 0 });
			}
			const body = init?.body;
			if (body instanceof FormData) {
				for (const value of body.values()) {
					if (!(value instanceof File)) continue;
					const data = TEXT_UPLOAD_PATTERN.test(value.name)
						? await value.text()
						: new Uint8Array(await value.arrayBuffer());
					if (!filesystem.write(value.name, data, value.size)) {
						return jsonResponse({ state: 0 });
					}
					if (value.name === '/tmp/blocks.json') {
						blocksJson = typeof data === 'string' ? data : decoder.decode(data);
						sessionStorage.setItem('vuesp.demo.blocks', blocksJson);
					}
				}
				updateFilesInfo();
				return jsonResponse({ state: 1 });
			}
			return jsonResponse({ state: 1 });
		}
		if (path.endsWith('/update')) return jsonResponse({ state: 1 });
		return nativeFetch(input, init);
	};

	const NativeWebSocket = window.WebSocket;
	window.WebSocket = new Proxy(NativeWebSocket, {
		construct(target, args) {
			if (String(args[0]).includes('/esp')) return new DemoWebSocket(args[0] as string | URL);
			return Reflect.construct(target, args);
		},
	}) as typeof WebSocket;

	installBadge(versionLabel);
};

export {};
