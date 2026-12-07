<script setup lang="ts">
import { computed } from 'vue';
import { useFetch } from '@vueuse/core';

import { ServiceGPIO } from 'vuesp-components/device';
import type { IDeviceServiceContext, IDeviceServiceState } from 'vuesp-components/device';

import { CMD, KEY, PORT } from '@/generated/protocol';
import { useConnection } from '@/composables/useConnection';
import { useLocale } from '@/composables/useLocale';
import { PATH_FS } from '@/utils/const';

const { main, onSend, onDialog } = useConnection((send) => {
  send(KEY.PORT, { gpio: 0, command: CMD.GET_ALL });
});

const { $t } = useLocale();

const context = computed<IDeviceServiceContext>(() => ({
  main: main.value as unknown as IDeviceServiceState,
  enums: { KEY, CMD, PORT },
  send: (key, data) => onSend(KEY[key as keyof typeof KEY], data),
  t: $t,
  onDialog,
  onRestore: async (path) => {
    const { data } = await useFetch(`${PATH_FS}?file=${path}`).delete().json();
    return data.value;
  },
}));
</script>

<template>
  <ServiceGPIO :context="context" />
</template>
