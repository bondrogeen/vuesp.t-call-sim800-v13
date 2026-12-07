<script setup lang="ts">
import { reactive, watch } from 'vue';
import { useFetch } from '@vueuse/core';

import { ServiceSettings } from 'vuesp-components/device';
import type { IDeviceServiceContext, ISettings, IServiceSettingsProps } from 'vuesp-components/device';

import { KEY } from '@/generated/protocol';
import { useConnection } from '@/composables/useConnection';
import { useLocale } from '@/composables/useLocale';
import { useProjectConfig } from '@/composables/useProjectConfig';

const listeners = new Set<(key: string, data?: unknown) => void>();

const { settings, main, dialogInfo, onSend, onDialog } = useConnection(undefined, (message) => {
  for (const listener of listeners) listener(String(message.key), message.object);
});

const { features } = useProjectConfig();
const { $t, getLocale, setLocale, list } = useLocale();

const settingsState = reactive<ISettings>({
  wifiDhcp: 1,
  wifiMode: 0,
  authMode: 0,
  version: 0,
  device: 0,
  discovery: 0,
  discoveryInterval: 5,
  discoveryPort: 12345,
  wifiIp: [0, 0, 0, 0],
  wifiSubnet: [0, 0, 0, 0],
  wifiGateway: [0, 0, 0, 0],
  wifiDns: [0, 0, 0, 0],
  wifiSsid: '',
  wifiPass: '',
  authLogin: '',
  authPass: '',
  ethEnabled: 0,
  ethDhcp: 1,
  ethIp: [0, 0, 0, 0],
  ethSubnet: [0, 0, 0, 0],
  ethGateway: [0, 0, 0, 0],
  ethDns: [0, 0, 0, 0],
});

watch(() => settings.value, value => Object.assign(settingsState, value), { immediate: true, deep: true });

const onMessages = (listener: (key: string, data?: unknown) => void): (() => void) => {
  listeners.add(listener);
  return () => listeners.delete(listener);
};

const onFlash = async (body: FormData): Promise<unknown> => {
  const { data } = await useFetch('/update', { body }).post().json();
  return data.value;
};

const context: IServiceSettingsProps['context'] = {
  main: main.value as unknown as IDeviceServiceContext['main'],
  enums: { KEY, CMD: {}, PORT: {} },
  send: (key, data) => onSend(KEY[key as keyof typeof KEY], data),
  t: $t,
  settings: settingsState,
  features: features as unknown as IDeviceServiceContext['features'] ?? {},
  locales: list,
  locale: getLocale() === 'ru' ? 'ru' : 'en',
  setLocale,
  onDialog: request => onDialog({ ...request }),
  onMessages,
  onFlash,
  onShowInfo: () => { dialogInfo.value = true; },
};
</script>

<template>
  <ServiceSettings :context="context" />
</template>
