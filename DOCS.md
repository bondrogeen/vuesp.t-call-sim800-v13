# T-Call SIM800 V1.3 — документация

## Что это

Прошивка Vuesp для платы **LilyGo / TTGO T-Call SIM800 V1.3** на ESP32-WROVER с модемом SIM800L.

Устройство работает локально, без облака:

- Wi-Fi AP+STA и локальный web UI;
- SIM800L: статус, питание, SMS;
- OTA и LittleFS;
- скрипты на bytecode;
- модем по умолчанию выключен.

## Версии

| Компонент | Версия |
| --- | --- |
| Прошивка | `6.8.1` |
| Web | `6.8.2` |
| `vuesp-components` | `6.4.2` |
| PlatformIO env | `esp32` |

## Плата

### V1.3 и V1.4

| Сигнал | V1.3 | V1.4 |
| --- | --- | --- |
| MODEM TX | GPIO26 | GPIO26 |
| MODEM RX | GPIO27 | GPIO27 |
| MODEM PWRKEY | GPIO4 | GPIO4 |
| MODEM RST | GPIO5 | GPIO5 |
| MODEM POWER | GPIO23 | GPIO23 |
| MODEM DTR | — | GPIO32 |
| MODEM RI | — | GPIO33 |
| LED | — | GPIO13 |

Этот проект рассчитан на **V1.3**. У неё нет DTR/RI, поэтому нельзя будить ESP32 по SMS или звонку — используется периодический опрос модема.

### Характеристики

| Параметр | Значение |
| --- | --- |
| МК | ESP32-WROVER, 240 МГц |
| Flash | 8 МБ у проверенного экземпляра; разметка проекта использует первые 4 МБ |
| PSRAM | есть |
| Модем | SIM800L, 2G GSM/GPRS |
| Питание | IP5306 + 18650 + USB |
| USB-UART | CP2104 |
| Дисплей | нет |
| Реле/входы | нет |

## Пины

### Служебные

| Сигнал | GPIO | Режим |
| --- | --- | --- |
| SIM800 TX | 26 | UART2 RX ESP32 |
| SIM800 RX | 27 | UART2 TX ESP32 |
| PWRKEY | 4 | выход |
| RST | 5 | выход, активный низкий |
| POWER | 23 | выход |
| IP5306 SDA | 21 | I2C |
| IP5306 SCL | 22 | I2C |

Все они вынесены в раздел «Служебные» и не участвуют в обычном GPIO.

### Пользовательские

| GPIO | Режим | Примечание |
| --- | --- | --- |
| 2 | выход | свободный |
| 15 | вход с подтяжкой | кнопка по умолчанию |
| 32 | вход | |
| 33 | вход | |
| 34 | ADC | input-only |
| 35 | ADC | возможно, датчик батареи |
| 36 | ADC | input-only |
| 39 | ADC | input-only |

## Питание и модем

Порядок:

1. После старта модем **выключен**, `POWER` в низком уровне.
2. Включение: `POWER = 1`, импульс `PWRKEY` ~1.2 с, ожидание загрузки ~5 с.
3. AT-инициализация: `AT`, `ATE0`, `CPIN`, `CSQ`, `CREG`, `COPS`, `CMGF=1`, `CSCS="GSM"`, `CNMI`.
4. Состояние `READY` — можно отправлять SMS.
5. Выключение: `PWRKEY` ~1.5 с, затем `POWER = 0`.

Состояния модема:

| Код | Состояние |
| --- | --- |
| 0 | OFF |
| 1 | POWERING |
| 2 | BOOT |
| 3 | SIM |
| 4 | NETWORK |
| 5 | READY |
| 6 | ERROR |

Модем потребляет до ~2 А в импульсе. Для стабильной работы нужен аккумулятор и исправная антенна; одного USB может не хватить.

## Web UI

- `/` — обзор;
- `/dashboard/` — модем, CSQ, непрочитанные SMS, ADC 35, время;
- `/device/gsm/` — питание модема, статус, отправка SMS, входящие;
- `/device/gpio/` — пользовательские порты и служебные;
- `/device/settings/` — Wi-Fi, безопасность, сеть;
- `/device/storage/` — файлы;
- `/script/` — Script Studio.

### AP

Имя точки доступа: `vuesp.t-call-<ID>`, например `vuesp.t-call-50021`.

Если DHCP не выдаёт адрес, можно временно поставить на клиенте статический `192.168.4.2/24` и открыть `http://192.168.4.1`.

## Скрипты

### Функции

| Функция | Возврат | Описание |
| --- | --- | --- |
| `smsSend(number, text)` | int | `0` — принято в очередь; `-1` — модем не готов; `-2` — уже есть отправка; `-3` — неверные аргументы |
| `smsCount()` | uint | сколько SMS хранится в RAM |
| `smsRead(index)` | string | текст SMS по слоту `0..15` |
| `gsmCsq()` | int | уровень сигнала, `-1` если модем выключен |
| `gsmReg()` | int | состояние регистрации |
| `gsmPower(on)` | int | `1`/`0` — текущее состояние |

### Событие

`sms(index)` — пришло новое SMS, текст доступен через `smsRead(index)`.

### Примеры

Отправка:

```js
gsmPower(1);
wait(8s);
if (gsmReg() == 1) {
  smsSend('+70000000000', 'Hello from Vuesp');
}
```

Приём:

```js
on('sms', (index) => {
  log('sms', index, smsRead(index));
});
```

Статус:

```js
log('csq', gsmCsq(), 'reg', gsmReg());
```

Строки — только латиница, до 160 символов. `script.maxStringLen` в проекте поднят до 160.

## SMS

- GSM 7-bit, латиница, до 160 символов;
- отправка: `AT+CMGS` в текстовом режиме;
- приём: `+CMTI` → `AT+CMGR` → RAM → `AT+CMGD`;
- в RAM до 16 сообщений, при переполнении вытесняется самое старое;
- после перезагрузки inbox пуст;
- SIM PIN не поддерживается: используйте SIM без PIN или отключите PIN на телефоне.

## Протокол

Добавлены два ключа WebSocket:

| Ключ | Структура | Назначение |
| --- | --- | --- |
| `GSM` | `Gsm` | статус и команда питания |
| `GSMSMS` | `GsmSms` | отправка, список, удаление SMS |

`Gsm.command`: `POWER`, `GET_ALL`.
`GsmSms.command`: `SEND`, `GET_ALL`, `DELETE`, `CLEAR`, `NONE` (входящее сообщение).

## Сборка и прошивка

```bash
cd vue
npm ci
npm run build

cd ..
~/.platformio/penv/bin/pio run -e esp32
~/.platformio/penv/bin/pio run -e esp32 -t upload
~/.platformio/penv/bin/pio run -e esp32 -t uploadfs
```

### Разделы flash

`partitions_tcall.csv`:

| Раздел | Смещение | Размер |
| --- | --- | --- |
| nvs | `0x9000` | `0x5000` |
| otadata | `0xE000` | `0x2000` |
| app0 | `0x10000` | `0x160000` |
| app1 | `0x170000` | `0x160000` |
| spiffs (LittleFS) | `0x2D0000` | `0x120000` |
| coredump | `0x3F0000` | `0x10000` |

Прошивка занимает ~1.01 МБ при размере app 1.375 МБ; остаётся запас под OTA.

## Ограничения

- **2G**: SIM800L не работает там, где 2G отключён.
- **Питание**: без аккумулятора возможны просадки и brownout.
- **Антенна**: при слабом сигнале проверьте подключение антенны.
- **V1.3**: нет DTR/RI, нет пробуждения по SMS/звонку.
- **SMS**: только латиница; кириллица потребует UCS2.
- **GPRS/PPP** не поддерживается: только Wi-Fi и SMS.
- **SIM PIN** не поддерживается.

## Известные проблемы

- На старте возможен `flash read err, 1000` и один watchdog-сброс перед нормальной загрузкой. Прошивка после сброса запускается; причина уточняется (flash-режим/размер, питание).
- При слабом сигнале AP может не выдавать DHCP; проверьте антенну/питание или используйте статический IP.

## Источники

- [LilyGo T-Call SIM800](https://github.com/Xinyuan-LilyGO/LilyGo-T-Call-SIM800)
- [T-Call Product Page](https://lilygo.cc/products/t-call-v1-4)
- [SIM800 AT Command Manual](https://github.com/Xinyuan-LilyGO/LilyGo-T-Call-SIM800/blob/master/datasheet/sim800_series_at_command_manual_v1.01.pdf)
- [TinyGSM](https://github.com/vshymanskyy/TinyGSM)
- [Vuesp documentation](https://docs.vuesp.ru)
