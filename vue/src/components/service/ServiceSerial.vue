<script setup lang="ts">
import { computed } from 'vue';

import { ServiceSerial } from 'vuesp-components/device';
import type { IDeviceServiceContext } from 'vuesp-components/device';

import { CMD, KEY } from '@/generated/protocol';
import { useConnection } from '@/composables/useConnection';
import { useLocale } from '@/composables/useLocale';

const { main, onSend } = useConnection();
const { $t, i18n } = useLocale();

const context = computed<IDeviceServiceContext>(() => ({
  main: main.value as unknown as IDeviceServiceContext['main'],
  enums: { KEY, CMD, PORT: {} },
  send: (key, data) => onSend(KEY[key as keyof typeof KEY], data),
  t: $t,
  locale: i18n.state.locale === 'ru' ? 'ru' : 'en',
  storageKey: 'vuesp:serial',
}));
</script>

<template>
  <ServiceSerial :context="context" />
</template>
