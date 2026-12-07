<script setup lang="ts">
defineOptions({ name: 'DeviceGsm' });

import { computed, ref } from 'vue';

import { VButton, VCard, VIcon, VTextField } from 'vuesp-components/components';

import PageHeader from '@/components/ui/PageHeader.vue';
import { useConnection } from '@/composables/useConnection';
import { useLocale } from '@/composables/useLocale';
import { useWebSocketStore } from '@/stores/WebSocketStore';
import { KEY } from '@/utils/const';
import { GSM, MODEM } from '@/generated/protocol';

const { $t } = useLocale();
const store = useWebSocketStore();

const { main, onSend } = useConnection((send) => {
  send(KEY.GSM);
  send(KEY.GSMSMS, { command: GSM.CMD_GET_ALL });
});

const gsm = computed(() => main.value.gsm);
const sms = computed(() => main.value.sms);

const number = ref('');
const text = ref('');
const error = ref('');

const STATE_KEYS: Record<number, string> = {
  [MODEM.STATE_OFF]: 'gsm.stateOff',
  [MODEM.STATE_POWERING]: 'gsm.statePowering',
  [MODEM.STATE_BOOT]: 'gsm.stateBoot',
  [MODEM.STATE_SIM]: 'gsm.stateSim',
  [MODEM.STATE_NETWORK]: 'gsm.stateNetwork',
  [MODEM.STATE_READY]: 'gsm.stateReady',
  [MODEM.STATE_ERROR]: 'gsm.stateError',
};

const stateLabel = computed(() => $t(STATE_KEYS[gsm.value.state] ?? 'gsm.stateError'));
const canSend = computed(() => Boolean(gsm.value.powered && gsm.value.state === MODEM.STATE_READY));

const refreshInbox = () => {
  store.CLEAR_GSM_SMS();
  onSend(KEY.GSMSMS, { command: GSM.CMD_GET_ALL });
};

const onPower = () => {
  onSend(KEY.GSM, { ...gsm.value, command: GSM.CMD_POWER, powered: gsm.value.powered ? 0 : 1 });
};

const onSendSms = () => {
  error.value = '';
  if (!number.value.trim() || !text.value.trim()) {
    error.value = $t('gsm.needNumber');
    return;
  }
  if (!canSend.value) {
    error.value = $t('gsm.offline');
    return;
  }
  onSend(KEY.GSMSMS, {
    command: GSM.CMD_SEND,
    index: 0,
    read: 0,
    total: 0,
    reserved: 0,
    number: number.value.trim(),
    text: text.value.slice(0, 160),
  });
  text.value = '';
};

const onDelete = (index: number) => {
  onSend(KEY.GSMSMS, { command: GSM.CMD_DELETE, index, read: 0, total: 0, reserved: 0, number: '', text: '' });
};

const onClear = () => {
  onSend(KEY.GSMSMS, { command: GSM.CMD_CLEAR, index: 0, read: 0, total: 0, reserved: 0, number: '', text: '' });
};
</script>

<template>
  <div class="space-y-6 pb-10">
    <PageHeader :title="$t('gsm.title')" />

    <VCard :title="$t('gsm.modem')">
      <div class="grid gap-4 sm:grid-cols-2 xl:grid-cols-4">
        <div>
          <div class="text-xs uppercase tracking-wider text-gray-dark-25 dark:text-gray-main">{{ $t('gsm.state') }}</div>
          <div class="mt-1 text-sm font-medium">{{ stateLabel }}</div>
        </div>
        <div>
          <div class="text-xs uppercase tracking-wider text-gray-dark-25 dark:text-gray-main">{{ $t('gsm.power') }}</div>
          <div class="mt-1 text-sm font-medium">{{ gsm.powered ? $t('gsm.on') : $t('gsm.off') }}</div>
        </div>
        <div>
          <div class="text-xs uppercase tracking-wider text-gray-dark-25 dark:text-gray-main">{{ $t('gsm.signal') }}</div>
          <div class="mt-1 text-sm font-medium">{{ gsm.csq >= 0 ? gsm.csq : '—' }}</div>
        </div>
        <div>
          <div class="text-xs uppercase tracking-wider text-gray-dark-25 dark:text-gray-main">{{ $t('gsm.operator') }}</div>
          <div class="mt-1 text-sm font-medium">{{ gsm.operatorName || '—' }}</div>
        </div>
        <div>
          <div class="text-xs uppercase tracking-wider text-gray-dark-25 dark:text-gray-main">{{ $t('gsm.sim') }}</div>
          <div class="mt-1 text-sm font-medium">{{ gsm.sim ? $t('gsm.simReady') : $t('gsm.simMissing') }}</div>
        </div>
        <div>
          <div class="text-xs uppercase tracking-wider text-gray-dark-25 dark:text-gray-main">{{ $t('gsm.unread') }}</div>
          <div class="mt-1 text-sm font-medium">{{ gsm.unread }}</div>
        </div>
      </div>

      <div class="mt-4">
        <VButton :color="gsm.powered ? 'red' : 'green'" variant="soft" @click="onPower">
          <VIcon name="plug" :size="14" />
          {{ gsm.powered ? $t('gsm.powerOff') : $t('gsm.powerOn') }}
        </VButton>
      </div>
    </VCard>

    <VCard :title="$t('gsm.send')">
      <div class="grid gap-4 lg:grid-cols-[minmax(0,220px)_minmax(0,1fr)]">
        <VTextField v-model="number" :label="$t('gsm.number')" placeholder="+7..." />
        <VTextField v-model="text" :label="$t('gsm.text')" component="textarea" :rows="3" />
      </div>

      <div class="mt-4 flex flex-wrap items-center gap-3">
        <VButton color="blue" variant="solid" :disabled="!canSend" @click="onSendSms">
          <VIcon name="noti" :size="14" />
          {{ $t('gsm.send') }}
        </VButton>
        <span class="text-xs text-gray-dark-25 dark:text-gray-main">{{ text.length }}/160</span>
        <span v-if="error" class="text-xs text-red-main">{{ error }}</span>
      </div>
    </VCard>

    <VCard :title="$t('gsm.inbox')">
      <template #header>
        <div class="flex items-center gap-2">
          <VButton type="icon" size="sm" variant="ghost" color="gray" :title="$t('refresh')" :aria-label="$t('refresh')" @click="refreshInbox">
            <VIcon name="refresh" :size="16" />
          </VButton>
          <VButton v-if="sms.length" type="icon" size="sm" variant="ghost" color="red" :title="$t('gsm.clear')" :aria-label="$t('gsm.clear')" @click="onClear">
            <VIcon name="trash" :size="16" />
          </VButton>
        </div>
      </template>

      <p v-if="!sms.length" class="text-sm text-gray-dark-25 dark:text-gray-main">{{ $t('gsm.empty') }}</p>

      <div v-else class="space-y-3">
        <div v-for="item in sms" :key="item.index" class="flex items-start gap-3 rounded-md bg-white/5 p-3">
          <div class="min-w-0 flex-1">
            <div class="flex flex-wrap items-center gap-2">
              <span class="text-sm font-medium">{{ item.number || '—' }}</span>
              <span class="text-xs text-gray-dark-25 dark:text-gray-main">#{{ item.index }}</span>
            </div>
            <p class="mt-1 whitespace-pre-wrap break-words text-sm text-gray-dark-25 dark:text-gray-main">{{ item.text }}</p>
          </div>
          <VButton type="icon" size="sm" variant="ghost" color="red" :title="$t('gsm.delete')" :aria-label="$t('gsm.delete')" @click="onDelete(item.index)">
            <VIcon name="trash" :size="14" />
          </VButton>
        </div>
      </div>
    </VCard>
  </div>
</template>
