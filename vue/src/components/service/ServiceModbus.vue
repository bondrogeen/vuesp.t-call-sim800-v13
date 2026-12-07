<script setup lang="ts">
import { computed } from 'vue';

import { ServiceModbus } from 'vuesp-components/device';
import type { IModbusServiceContext } from 'vuesp-components/device';

import { CMD, MODBUS } from '@/generated/protocol';
import { KEY } from '@/utils/const';
import { struct } from '@/assets/js/';
import { useConnection } from '@/composables/useConnection';
import { useLocale } from '@/composables/useLocale';

const listeners = new Set<(key: string, data?: unknown) => void>();

const { modbusMap, main, onSend, onDialog } = useConnection(undefined, (message) => {
  for (const listener of listeners) listener(String(message.key), message.object);
});

const { $t } = useLocale();

const onMessages = (listener: (key: string, data?: unknown) => void): (() => void) => {
  listeners.add(listener);
  return () => listeners.delete(listener);
};

const context = computed<IModbusServiceContext | null>(() => {
  if (!modbusMap.value) return null;

  return {
    map: modbusMap.value,
    struct,
    main: main.value as unknown as Record<string, unknown>,
    enums: { KEY, CMD, MODBUS },
    send: (key, data) => onSend(KEY[key as keyof typeof KEY], data),
    t: $t,
    onMessages,
    onDialog: request => onDialog({ ...request }),
  };
});
</script>

<template>
  <ServiceModbus v-if="context" :context="context" />
</template>
