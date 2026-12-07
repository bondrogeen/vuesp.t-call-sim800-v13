export interface IDemoFileEntry {
	isDir: number;
	isFile: number;
	size: number;
	name: string;
}

export interface IDemoFileSystem {
	files: Record<string, IDemoFileEntry[]>;
	totalBytes: number;
	usedBytes(): number;
	normalize(path: string): string;
	list(path: string): IDemoFileEntry[];
	read(path: string): string | Uint8Array | null;
	contentType(path: string): string;
	write(path: string, data: string | Uint8Array, size?: number): boolean;
	remove(path: string): 'ok' | 'not-found' | 'not-empty';
	format(): void;
}

const TOTAL_BYTES = 1024 * 1024;
const FS_OVERHEAD_BYTES = 8 * 1024;
const MAX_FILE_NAME_BYTES = 31;
const encoder = new TextEncoder();

const normalize = (path: string): string => {
	const value = (path ?? '').trim().replace(/\\/g, '/');
	if (!value) return '/';
	const parts = value.split('/').filter((part) => part.length > 0 && part !== '.');
	return parts.length ? `/${parts.join('/')}` : '/';
};

const parentOf = (path: string): string => {
	const target = normalize(path);
	if (target === '/') return '/';
	const index = target.lastIndexOf('/');
	return index <= 0 ? '/' : target.slice(0, index);
};

const nameOf = (path: string): string => {
	const target = normalize(path);
	if (target === '/') return '';
	return target.slice(target.lastIndexOf('/') + 1);
};

const byteLength = (value: string): number => encoder.encode(value).byteLength;

const byteLengthOf = (value: string | Uint8Array): number =>
	typeof value === 'string' ? byteLength(value) : value.byteLength;

const extensionOf = (path: string): string => {
	const name = nameOf(path).toLowerCase();
	const index = name.lastIndexOf('.');
	return index >= 0 ? name.slice(index + 1) : '';
};

const dir = (name: string): IDemoFileEntry => ({ isDir: 1, isFile: 0, size: 0, name });

const file = (name: string, size: number): IDemoFileEntry => ({ isDir: 0, isFile: 1, size, name });

const createInitialTree = (): Record<string, IDemoFileEntry[]> => ({
	'/': [
		dir('www'),
		dir('scripts'),
		dir('logs'),
		dir('backup'),
		dir('tmp'),
		dir('docs'),
		file('config.json', 2048),
		file('device.json', 1536),
	],
	'/www': [
		dir('assets'),
		file('index.html.gz', 1352),
		file('default.json.gz', 5383),
		file('favicon.ico', 1150),
	],
	'/www/assets': [
		file('index.a1b2c3.js.gz', 286720),
		file('style.d4e5f6.css.gz', 42118),
	],
	'/scripts': [
		file('boot.vsp', 512),
		file('blink.vsp', 384),
		file('gpio_demo.vsp', 640),
		file('thermo_fan.vsp', 768),
	],
	'/logs': [
		file('boot.log', 4096),
		file('script.log', 8192),
	],
	'/backup': [
		file('settings-2026-12-05.json', 3072),
	],
	'/tmp': [
		file('dashboard.json', 2196),
		file('blocks.json', 512),
		file('gpio.bin', 128),
	],
	'/docs': [
		file('README.md', 3072),
		file('api.md', 6144),
		dir('scriptrunner'),
	],
	'/docs/scriptrunner': [
		file('ru.md', 9216),
		file('en.md', 8704),
	],
});

const createConfigJson = (): string =>
	`${JSON.stringify(
		{
			project: { name: 'VUESP-DEMO', board: 'esp32', firmware: '6.8.1' },
			wifi: { mode: 'station', ssid: 'Vuesp Demo', dhcp: true, ip: '192.168.1.100' },
			services: { web: true, websocket: true, discovery: false, modbus: false },
			scripts: { enabled: true, maxScripts: 15, boot: 'boot' },
			filesystem: { totalBytes: TOTAL_BYTES, format: 'littlefs' },
		},
		null,
		2,
	)}\n`;

const createDeviceJson = (): string =>
	`${JSON.stringify(
		{
			id: '0xda129b',
			name: 'VUESP-DEMO',
			firmware: '6.8.1',
			chip: 'ESP32-D0WD-V3',
			mac: '24:6F:28:DA:12:9B',
			flash: { size: 4194304, speed: 40000000 },
			heap: { free: 151552, min: 98304 },
			uptime: 17119,
		},
		null,
		2,
	)}\n`;

const createBackupJson = (): string =>
	`${JSON.stringify(
		{
			created: '2026-12-05T18:24:00Z',
			settings: {
				wifiSsid: 'Vuesp Demo',
				wifiDhcp: true,
				authLogin: 'admin',
				discovery: false,
				ethEnabled: false,
			},
			scripts: ['boot', 'blink', 'gpio_demo', 'thermo_fan'],
		},
		null,
		2,
	)}\n`;

const createBootLog = (): string =>
	[
		'[00:00:00.000] I (31) boot: ESP-IDF v5.3.1 2nd stage bootloader',
		'[00:00:00.014] I (31) boot: compile time Dec  5 2026 12:00:00',
		'[00:00:00.021] I (34) boot: chip revision v3.0',
		'[00:00:00.087] I (98) esp_image: segment 0: paddr=00010020 vaddr=3f400020 size=2f8f4h',
		'[00:00:00.113] I (124) esp_image: segment 1: paddr=0003f91c vaddr=3ffb0000 size=057f0h',
		'[00:00:00.148] I (159) boot: Loaded app from partition at offset 0x10000',
		'[00:00:00.209] I (220) cpu_start: Pro cpu up.',
		'[00:00:00.214] I (225) cpu_start: Starting app cpu, entry point 0x400834f4',
		'[00:00:00.331] I (342) heap_init: Initializing. RAM available for dynamic allocation:',
		'[00:00:00.338] I (349) heap_init: At 3FFAE6E0 len 00001920 (6 KiB): DRAM',
		'[00:00:00.345] I (356) heap_init: At 3FFB6388 len 00029C78 (167 KiB): DRAM',
		'[00:00:00.402] I (413) wifi: wifi driver task: 3ffc1e5c, prio:23, stack:6656, core=0',
		'[00:00:00.579] I (590) system_api: Base MAC address from BLK0 of EFUSE',
		'[00:00:00.731] I (742) vuesp: Vuesp firmware 6.8.1 started',
		'[00:00:00.739] I (750) vuesp: filesystem mounted, total=1048576 used=372736',
		'[00:00:00.846] I (857) vuesp: http server started on port 80',
		'[00:00:00.852] I (863) vuesp: websocket server started on /esp',
		'[00:00:00.913] I (924) vuesp: script vm ready, cache slots=8',
		'[00:00:01.002] I (1013) vuesp: boot script "boot" loaded',
		'[00:00:01.144] I (1155) vuesp: wifi connected, ip=192.168.1.100',
		'[00:00:01.201] I (1212) vuesp: discovery disabled',
	].join('\n') + '\n';

const createScriptLog = (): string =>
	[
		'[18:24:01.114] script boot: info 6.8.1 1764998641',
		'[18:24:01.420] script boot: GPIO13 = 128',
		'[18:24:01.921] script boot: GPIO13 = 0',
		'[18:24:01.924] script boot: boot done',
		'[18:24:02.001] script blink: GPIO13 = 255',
		'[18:24:02.502] script blink: GPIO13 = 0',
		'[18:24:03.003] script blink: GPIO13 = 255',
		'[18:24:03.504] script blink: GPIO13 = 0',
		'[18:24:04.005] script blink: GPIO13 = 255',
		'[18:24:04.506] script blink: GPIO13 = 0',
		'[18:24:04.510] script blink: finished, state=loaded',
		'[18:24:05.012] script thermo_fan: temp 23.4 726 0',
		'[18:24:07.014] script thermo_fan: temp 27.8 862 255',
		'[18:24:09.016] script thermo_fan: temp 30.6 949 255',
		'[18:24:11.018] script thermo_fan: temp 25.9 803 0',
		'[18:24:13.020] script gpio_demo: GPIO13 = 255',
		'[18:24:13.521] script gpio_demo: GPIO13 = 0',
	].join('\n') + '\n';

const createDocsReadme = (): string =>
	[
		'# Vuesp Script Studio',
		'',
		'Это демонстрационное устройство Vuesp. Здесь собраны примеры скриптов,',
		'которые можно открыть в Script Studio, скомпилировать и запустить.',
		'',
		'## Возможности демо',
		'',
		'- 15 готовых примеров байткода: blink, heartbeat, thermo_fan, adc_alarm и другие.',
		'- Эмуляция GPIO, ADC, кнопок и логов без реального устройства.',
		'- Файловая система LittleFS с каталогами www, scripts, logs, backup и docs.',
		'- Загрузка, скачивание и удаление файлов через service storage.',
		'',
		'## Быстрый старт',
		'',
		'1. Откройте раздел Scripts.',
		'2. Выберите пример в списке скриптов.',
		'3. Нажмите Run, чтобы увидеть логи и переключения GPIO.',
		'4. Остановите скрипт кнопкой Stop или Stop all.',
		'',
		'Демо не отправляет данные на реальные устройства. Все изменения хранятся',
		'только в памяти вкладки и сбрасываются после перезагрузки страницы.',
	].join('\n') + '\n';

const createDocsApi = (): string =>
	[
		'# Script API',
		'',
		'Скрипты выполняются в изолированной виртуальной машине Vuesp.',
		'Доступны функции GPIO, работы со строками, массивами и системными данными.',
		'',
		'## GPIO',
		'',
		'```js',
		'$p12 = 1;        // записать значение в порт GPIO12',
		'$p13 = 255;      // ШИМ на GPIO13',
		'$u0 = $p17;      // прочитать ADC на GPIO17',
		'```',
		'',
		'## Время',
		'',
		'```js',
		'wait(500ms);',
		'wait(2s);',
		'```',
		'',
		'## События',
		'',
		'```js',
		"on('btn_c', (gpio, value, count) => { log('click', gpio, value, count); });",
		"on('time', (hours, minutes) => { log('time', hours, minutes); });",
		'```',
		'',
		'## Функции',
		'',
		'- `log(...)` — вывести сообщение в лог устройства.',
		'- `call(name)` — запустить другой сохранённый скрипт.',
		'- `len(value)` — длина строки или массива.',
		'- `get(array, index)` и `set(array, index, value)` — доступ к элементам.',
	].join('\n') + '\n';

const createDocsRu = (): string =>
	[
		'# Script Runner',
		'',
		'Script Runner — это лёгкая виртуальная машина для микроконтроллеров ESP32.',
		'Она выполняет байткод, сохранённый в файловой системе, и предоставляет',
		'скриптам доступ к портам ввода-вывода, таймерам и системным данным.',
		'',
		'## Ограничения',
		'',
		'- До 15 сохранённых скриптов.',
		'- До 64 значений в стеке.',
		'- До 255 байт в строковом литерале.',
		'- Бюджет выполнения: не более 2000 мкс на тик.',
		'',
		'## Обработчики событий',
		'',
		'Скрипт может подписаться на события кнопок и времени. Обработчик не должен',
		'блокировать выполнение: используйте `wait()` для паузы между действиями.',
		'',
		'## Отладка',
		'',
		'Все сообщения `log()` попадают в Script Studio Logs. Ошибки компиляции и',
		'выполнения отображаются в панели метрик.',
	].join('\n') + '\n';

const createDocsEn = (): string =>
	[
		'# Script Runner',
		'',
		'Script Runner is a small virtual machine for ESP32 microcontrollers.',
		'It executes bytecode stored on the device filesystem and exposes GPIO,',
		'timers and system data to scripts.',
		'',
		'## Limits',
		'',
		'- Up to 15 saved scripts.',
		'- Up to 64 stack values.',
		'- Up to 255 bytes per string literal.',
		'- Execution budget: 2000 us per tick.',
		'',
		'## Event handlers',
		'',
		'A script can subscribe to button and time events. Handlers must not block:',
		'use `wait()` to pause between actions.',
		'',
		'## Debugging',
		'',
		'Every `log()` message appears in Script Studio Logs. Compile and runtime',
		'errors are shown in the metrics panel.',
	].join('\n') + '\n';

const createDashboardJson = (): string =>
	`${JSON.stringify({ title: 'Vuesp demo', columns: 12, blocks: [] }, null, 2)}\n`;

const createBlocksJson = (): string => `${JSON.stringify({ v: 1, b: [] }, null, 2)}\n`;

const createInitialContents = (
	overrides: Record<string, string>,
): Map<string, string | Uint8Array> => {
	const contents = new Map<string, string | Uint8Array>([
		['/config.json', createConfigJson()],
		['/device.json', createDeviceJson()],
		['/logs/boot.log', createBootLog()],
		['/logs/script.log', createScriptLog()],
		['/backup/settings-2026-12-05.json', createBackupJson()],
		['/docs/README.md', createDocsReadme()],
		['/docs/api.md', createDocsApi()],
		['/docs/scriptrunner/ru.md', createDocsRu()],
		['/docs/scriptrunner/en.md', createDocsEn()],
		['/tmp/dashboard.json', createDashboardJson()],
		['/tmp/blocks.json', createBlocksJson()],
	]);
	for (const [path, data] of Object.entries(overrides)) contents.set(normalize(path), data);
	return contents;
};

const createPlaceholder = (path: string): string | Uint8Array => {
	const extension = extensionOf(path);
	if (extension === 'json') return '{}';
	if (extension === 'md' || extension === 'log' || extension === 'txt' || extension === 'vsp' || extension === 'html' || extension === 'js' || extension === 'css') {
		return `Demo placeholder: ${path}\n`;
	}
	return new Uint8Array(0);
};

const contentType = (path: string): string => {
	const extension = extensionOf(path);
	if (extension === 'json') return 'application/json';
	if (extension === 'md') return 'text/markdown';
	if (extension === 'log' || extension === 'txt' || extension === 'vsp' || extension === 'html' || extension === 'js' || extension === 'css') {
		return 'text/plain';
	}
	return 'application/octet-stream';
};

export const createDemoFileSystem = (initialContents: Record<string, string> = {}): IDemoFileSystem => {
	const files = createInitialTree();
	const contents = createInitialContents(initialContents);

	const usedBytes = (): number => {
		let total = 0;
		for (const entries of Object.values(files)) {
			for (const entry of entries) {
				if (entry.isFile) total += entry.size;
			}
		}
		return total + FS_OVERHEAD_BYTES;
	};

	const findEntry = (path: string): IDemoFileEntry | null => {
		const target = normalize(path);
		const parent = parentOf(target);
		const name = nameOf(target);
		return files[parent]?.find((entry) => entry.name === name) ?? null;
	};

	const ensureDirectory = (path: string): boolean => {
		const target = normalize(path);
		if (target === '/') return true;
		if (files[target]) return true;
		const parent = parentOf(target);
		if (!ensureDirectory(parent)) return false;
		const name = nameOf(target);
		if (byteLength(name) > MAX_FILE_NAME_BYTES) return false;
		const parentList = files[parent] ?? [];
		const existing = parentList.find((entry) => entry.name === name);
		if (existing) {
			if (!existing.isDir) return false;
			files[target] = files[target] ?? [];
			return true;
		}
		files[target] = [];
		parentList.push(dir(name));
		files[parent] = parentList;
		return true;
	};

	const list = (path: string): IDemoFileEntry[] => files[normalize(path)] ?? [];

	const read = (path: string): string | Uint8Array | null => {
		const target = normalize(path);
		const entry = findEntry(target);
		if (!entry || entry.isDir) return null;
		return contents.get(target) ?? createPlaceholder(target);
	};

	const write = (path: string, data: string | Uint8Array, size?: number): boolean => {
		const target = normalize(path);
		if (target === '/') return false;
		const name = nameOf(target);
		if (byteLength(name) > MAX_FILE_NAME_BYTES) return false;
		const parent = parentOf(target);
		if (!ensureDirectory(parent)) return false;
		const parentList = files[parent] ?? [];
		const existing = parentList.find((entry) => entry.name === name);
		if (existing?.isDir) return false;
		const nextSize = size ?? byteLengthOf(data);
		const delta = nextSize - (existing?.size ?? 0);
		if (usedBytes() + delta > TOTAL_BYTES) return false;
		if (existing) existing.size = nextSize;
		else parentList.push(file(name, nextSize));
		files[parent] = parentList;
		contents.set(target, data);
		return true;
	};

	const remove = (path: string): 'ok' | 'not-found' | 'not-empty' => {
		const target = normalize(path);
		if (target === '/') return 'not-empty';
		const parent = parentOf(target);
		const name = nameOf(target);
		const parentList = files[parent];
		const index = parentList?.findIndex((entry) => entry.name === name) ?? -1;
		if (!parentList || index < 0) return 'not-found';
		const entry = parentList[index];
		if (!entry) return 'not-found';
		if (entry.isDir) {
			if ((files[target] ?? []).length > 0) return 'not-empty';
			delete files[target];
			parentList.splice(index, 1);
			return 'ok';
		}
		contents.delete(target);
		parentList.splice(index, 1);
		return 'ok';
	};

	const format = (): void => {
		for (const path of Object.keys(files)) delete files[path];
		Object.assign(files, createInitialTree());
		contents.clear();
		for (const [path, data] of createInitialContents(initialContents)) contents.set(path, data);
	};

	return {
		files,
		totalBytes: TOTAL_BYTES,
		usedBytes,
		normalize,
		list,
		read,
		contentType,
		write,
		remove,
		format,
	};
};
