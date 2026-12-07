# Генераторы

Здесь собраны генераторы, которые создают общие для прошивки и веба файлы.
Запускать их вручную не нужно: они вызываются из `npm run build-web`,
`npm run scripts` и CI.

| Файл | Вход | Выход |
|---|---|---|
| `config.mjs` | `vuesp.config.yaml` | `src/generated/vuespConfig.h`, `src/generated/scriptManifest.h`, веб-конфиг, меню, локали |
| `script-manifest.mjs` + `script_manifest_gen.cpp` | `src/generated/scriptManifest.h` | `vue/src/generated/scriptManifest.ts` |
| `data-schema.mjs` + `data_schema_gen.cpp` | `src/data/DataSchema.h` | `vue/src/generated/scriptData.ts` |
| `opcodes.mjs` | `src/runner/bytecode/opcodes.yaml` | `src/runner/bytecode/Opcode.h`, `vue/src/lib/script/opcodes.ts` |
| `bytecode-vectors.mjs` | компилятор скриптов | `src/tests/fixtures/bytecode_vectors.h` |
| `default-scripts.mjs` | `scripts/defaults/*.js` | `src/generated/defaultScripts.h` |

Каждый генератор поддерживает `--check`: он не пишет файл, а проверяет, что
сгенерированный артефакт актуален. Это используется в CI.

## Где что запускается

```bash
cd vue
npm run config            # config.mjs
npm run manifest          # script-manifest.mjs
npm run data-schema       # data-schema.mjs
npm run default-scripts   # default-scripts.mjs
```

```bash
node scripts/generators/opcodes.mjs
node scripts/generators/bytecode-vectors.mjs
```

## Что осталось в других местах

Веб-специфичные генераторы живут в `vue/scripts/`, потому что зависят от
`vuesp-struct` и структуры веб-проекта:

- `protocol-and-json.js` — `protocol.h` → `protocol.ts`, `protocol.generated.h`, JSON;
- `increment.js` — версия сборки;
- `recovery.js` — встроенная страница восстановления.

`scripts/compile-script.mjs` — утилита компиляции одного скрипта, не генератор.
