<template>
  <div>
    <div class="mb-6 flex items-center justify-between">
      <h1>{{ $t('menu.dashboard') }}</h1>

      <v-select :items="listMenu" @change="onMenu">
        <template #activator="{ on }">
          <v-button type="icon" @click="on.click">
            <VIcon name="more" :size="18" class="rotate-90" />
          </v-button>
        </template>
      </v-select>
    </div>

    <VDragDrop :items="dashboard" class="grid grid-cols-[repeat(auto-fill,_minmax(130px,_1fr))] gap-4" @update:items="dashboard = $event">
      <template #default="{ item }">
        <component v-if="getComponent(item)" :is="getComponent(item)" v-bind="getState(item)" @setState="setState(item, $event)" @edit="onDialog(getState(item))" @clone="onClone(item)" @update="onUpdate">
          <template #icon="{ icon, value }">
            <div class="size-full" :class="value ? 'animate-shake' : ''">
              <VIcons :name="icon" />
            </div>
          </template>
        </component>
      </template>
    </VDragDrop>

    <v-dialog v-if="dialogItem" size="md" :title="item?.id ? 'Edit' : $t('add')" @close="dialogItem = false">
      <ItemEdit class="min-h-[330px]" :items="dashboard" :item="item" :object="main" :listDashboard="listDashboard" :listIcons="listIcons" @button="onButton">
        <template #icon="{ icon }">
          <div class="size-full">
            <VIcons :name="icon" />
          </div>
        </template>

        <template #default="{ item }">
          <component v-if="getComponent(item)" :is="getComponent(item)" v-bind="getState(item)" @setState="setState(item, $event)">
            <template #icon="{ icon, value }">
              <div class="size-full" :class="value ? 'animate-shake' : ''">
                <VIcons :name="icon" />
              </div>
            </template>
          </component>
        </template>
      </ItemEdit>
    </v-dialog>
  </div>
</template>

<script setup lang="ts">
import type { IListItem, IDashboardItem, TMessage } from '@/types';
import type { Ref } from 'vue';

import { ref } from 'vue';
import { setStateItem, getStateItem } from 'vuesp-components/dashboard';
import { clone, randomString } from 'vuesp-components/helpers';
import { useFetch } from '@vueuse/core';

import { KEY } from '@/utils/const';
import { CMD, PORT } from '@/generated/protocol';

import { useConnection } from '@/composables/useConnection';
import { pathListDef } from '@/utils/const';

import { ICON_NAMES, ItemEdit, VIcon, VDragDrop } from 'vuesp-components/components';

import { useLocale } from '@/composables/useLocale';

import VIcons from '@/components/ui/icons/VIcons.vue';
import { DASHBOARD_CARDS, DASHBOARD_CARD_TYPES } from '@/generated/dashboardCards';
import { localIconNames } from '@/icons';

const { $t } = useLocale();

const { dashboard, main, onSend } = useConnection((send) => {
  send(KEY.PORT, { gpio: 0, command: CMD.GET_ALL });
  send(KEY.DEVICE);
  send(KEY.BUFFER);
  send(KEY.DISCOVERY, { command: CMD.GET });
});

const dialogItem = ref(false);
const item: Ref<IDashboardItem | null> = ref(null);
const editingId = ref<string | null>(null);

const getComponent = ({ type = 'info' }: IDashboardItem) =>
  DASHBOARD_CARDS[type as keyof typeof DASHBOARD_CARDS] ?? null;

const onUpdate = () => {
  onSend(KEY.BUFFER);
};

const onButton = (key: string, nextItem: IDashboardItem) => {
  const targetId = editingId.value ?? nextItem.id;
  if (key === 'add') dashboard.value.push(nextItem);
  if (key === 'save') dashboard.value = dashboard.value.map((i) => (i.id === targetId ? nextItem : i));
  if (key === 'remove') dashboard.value = dashboard.value.filter((i) => i.id !== targetId);
  editingId.value = null;
  dialogItem.value = false;
};

const onClone = (item: IDashboardItem) => {
  const copy = clone(item) as IDashboardItem;
  copy.id = `${item.id}.${randomString()}`;
  dashboard.value.push(copy);
  dialogItem.value = false;
};

const listMenu: IListItem<number>[] = [
  { name: $t('add'), value: 1 },
  { name: $t('save'), value: 2 },
  { name: $t('restore'), value: 3 },
  { name: $t('default'), value: 4 },
];

const onCreate = () => {
  item.value = null;
  editingId.value = null;
  dialogItem.value = true;
};
const onRestore = async () => {
  const { data } = await useFetch(pathListDef).json();
  dashboard.value = data.value.dashboard;
};

const onSave = async () => {
  const body = new FormData();
  body.append('file[0]', new Blob([JSON.stringify(dashboard.value)], { type: 'application/json' }), '/tmp/dashboard.json');
  return await useFetch('/fs', { body }).post();
};

const onDefault = () => {
  onSend(KEY.PORT, { gpio: 0, command: CMD.SAVE });
  onSend(KEY.DEVICE, { command: CMD.SAVE });
};

const onMenu = ({ value }: IListItem<number>) => {
  if (value === 1) onCreate();
  if (value === 2) onSave();
  if (value === 3) onRestore();
  if (value === 4) onDefault();
};

const onDialog = (data: IDashboardItem) => {
  item.value = data;
  editingId.value = data.id;
  dialogItem.value = true;
};

const scope = { CMD, KEY, PORT };

const getState = (item: IDashboardItem) => getStateItem(item, main.value, scope);

const isDeviceCommand = (value: unknown): value is { key: TMessage['key'] | number } & Record<string, unknown> => {
  if (typeof value !== 'object' || value === null || Array.isArray(value)) return false;
  const key = (value as Record<string, unknown>).key;
  if (typeof key === 'string') return key in KEY;
  if (typeof key === 'number') return (Object.values(KEY) as number[]).includes(key);
  return false;
};

const setState = (item: IDashboardItem, value: unknown) => {
  const data = setStateItem(item, value, main.value, scope);
  const commands = Array.isArray(data) ? data : [data];

  for (const command of commands) {
    if (!isDeviceCommand(command)) continue;
    onSend(command.key, command as unknown as TMessage['object']);
  }
};

const icons = [...ICON_NAMES, ...localIconNames];

const cards = DASHBOARD_CARD_TYPES;

const listIcons: IListItem<string>[] = icons.map((item, i) => ({ id: ++i, name: item, value: item }));
const listDashboard: IListItem<string>[] = cards.map((item, i) => ({ id: ++i, name: item, value: item }));
</script>
