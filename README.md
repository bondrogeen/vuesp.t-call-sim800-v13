# vuesp.t-call-sim800-v13

Прошивка Vuesp для **LilyGo / TTGO T-Call SIM800 V1.3**: ESP32-WROVER, SIM800L (2G), IP5306, Wi-Fi и локальный web UI.

- Прошивка: `6.8.1`
- Web: `6.8.2`
- PlatformIO env: `esp32`
- `vuesp-components@6.4.2`

## Возможности

- локальный web UI без облака;
- Wi-Fi AP+STA и скан сетей;
- SIM800L: включение/выключение, статус, CSQ, оператор, SIM;
- отправка SMS из UI и скриптов;
- приём SMS в RAM, событие `sms`;
- dashboard с модемом, сигналом и непрочитанными;
- OTA и LittleFS;
- модем по умолчанию выключен.

## Быстрый старт

1. Прошить:
   ```bash
   cd vue
   npm ci
   npm run build
   cd ..
   ~/.platformio/penv/bin/pio run -e esp32
   ~/.platformio/penv/bin/pio run -e esp32 -t upload
   ~/.platformio/penv/bin/pio run -e esp32 -t uploadfs
   ```
2. Подключиться к AP `vuesp.t-call-<ID>` (например, `vuesp.t-call-50021`).
3. Открыть `http://192.168.4.1`.
4. Перейти в `/device/gsm/`, включить модем.
5. Вставить SIM без PIN и проверить сеть/CSQ.

Если DHCP не выдаёт адрес, временно поставить на клиенте `192.168.4.2/24` и открыть `http://192.168.4.1`.

## Пины SIM800 (V1.3)

| Сигнал | GPIO |
| --- | --- |
| MODEM TX | 26 |
| MODEM RX | 27 |
| MODEM PWRKEY | 4 |
| MODEM RST | 5 |
| MODEM POWER | 23 |
| PMU SDA | 21 |
| PMU SCL | 22 |

У V1.3 нет DTR, RI и LED — они появились в V1.4.

## Скрипты

```js
smsSend('+70000000000', 'Hello from Vuesp');

on('sms', (index) => {
  log('sms', index, smsRead(index));
});

log('csq', gsmCsq(), 'reg', gsmReg());
```

Функции: `smsSend`, `smsCount`, `smsRead`, `gsmCsq`, `gsmReg`, `gsmPower`.
Событие: `sms(index)`.

## Ограничения

- SIM800L работает только в **2G**.
- Пики модема до 2 А: нужен аккумулятор/нормальное питание.
- Без DTR/RI нельзя будить ESP32 по SMS/звонку.
- SMS только латиницей, до 160 символов.
- Входящие хранятся в RAM и очищаются после перезагрузки.
- GPRS/PPP не поддерживается.
- SIM PIN не поддерживается.

Подробнее: [DOCS.md](./DOCS.md).
