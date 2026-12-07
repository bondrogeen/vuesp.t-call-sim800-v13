<script setup lang="ts">
import { useDebounceFn } from '@vueuse/core';
import { computed, nextTick, onBeforeUnmount, onMounted, ref, useTemplateRef, watch } from 'vue';
import {
  ScriptDeleteDialog,
  ScriptDetailsDialog,
  ScriptDiscardDialog,
  ScriptRenameDialog,
  ScriptStudioLogs,
  ScriptStudioMetrics,
  ScriptStudioTabs,
  ScriptStudioToolbar,
  VButton,
  VCard,
  VIcon,
} from 'vuesp-components/components';

import { BytecodeEditor } from 'vuesp-components/script';

import { configureScriptCore } from 'vuesp-components/script/core';
import { EVENT_ARG_NAMES } from '@/scriptProfile';
import { useLocale } from '@/composables/useLocale';
import { CMD, KEY } from '@/generated/protocol';
import { useStore } from '@/composables/useStore';
import { useBytecodeCompile } from '@/composables/script/useBytecodeCompile';
import { useBytecodeScripts } from '@/composables/script/useBytecodeScripts';
import { useLogs } from '@/composables/script/useLogs';
import { useProjectConfig } from '@/composables/useProjectConfig';
import type { IRuntimeMetric, IScriptListItem } from '@/types';
import type { IArgumentCompletion, IArgumentValue } from 'vuesp-components/script/core';
import {
  SCRIPT_STATE,
  downloadBlob,
  getMessageText,
  getPackErrorName,
  getVmErrorName,
  isScriptActive,
  isScriptError,
  isValidScriptName,
  SCRIPT_NAME_MAX_LENGTH,
} from '@/utils/scriptStudio';


const { $t } = useLocale();
const { main, suggestions, constants, message: wsMessage, wsSend, isInit } = useStore();
const { logs } = useLogs(wsMessage);
const projectConfig = useProjectConfig();

const { manifest, result, isVmAvailable, diagnostics, hex, stackMax, byteCount, loadCapabilities, compileSource, resetResult, getSourceLines } = useBytecodeCompile(constants);

watch(manifest, value => configureScriptCore({ manifest: value, eventArgNames: EVENT_ARG_NAMES }), { immediate: true });

const { scripts, runtime, isBusy, onRefresh, onSave, onRemove, onRun, onStop, onStopAll, onLoad } = useBytecodeScripts(manifest);

const source = ref('');
const name = ref('');
const savedSource = ref('');
const savedName = ref('');
const message = ref('');
const isSettingsOpen = ref(false);
const isRenameOpen = ref(false);
const isDetailsOpen = ref(false);
const deleteTarget = ref<string | null>(null);
const discardAction = ref<TDiscardAction | null>(null);

type TDiscardAction =
  | { type: 'select'; name: string }
  | { type: 'run'; name: string }
  | { type: 'reload' }
  | { type: 'new' }
  | { type: 'import'; fileName: string; source: string };

const importInput = useTemplateRef<HTMLInputElement>('importInput');
const editorRef = useTemplateRef<InstanceType<typeof BytecodeEditor>>('editor');

const currentEntry = computed(() => scripts.value.find((script) => script.name === name.value) ?? null);
const isDirty = computed(() => source.value !== savedSource.value || name.value !== savedName.value);
const draftName = computed(() => (currentEntry.value ? null : name.value));
const scriptNames = computed(() => scripts.value.map((script) => script.name));

const formatIp = (value: number): string =>
  [0, 8, 16, 24].map((shift) => (value >>> shift) & 0xff).join('.');

const peers = computed<IArgumentValue[]>(() => {
  if (!projectConfig.features.discovery) return [];
  const ownId = main.value.info.id;
  return Object.values(main.value.discovery)
    .filter((peer) => peer.id && peer.status === 1 && peer.id !== ownId)
    .sort((a, b) => a.id - b.id)
    .map((peer) => {
      const label = `0x${peer.id.toString(16).toUpperCase().padStart(8, '0')}`;
      return {
        label,
        insert: label,
        detail: `${formatIp(peer.ip)} · online`,
        match: `${peer.id} ${label}`,
        kind: 'peer' as const,
      };
    });
});

const hexByte = (value: number): string => value.toString(16).padStart(2, '0');

const dallasSensors = computed<IArgumentValue[]>(() =>
  Object.values(main.value.dallas)
    .slice()
    .sort((a, b) => a.index - b.index)
    .map((sensor) => {
      const address = sensor.address.map(hexByte).join('');
      return {
        label: `#${sensor.index} · GPIO${sensor.gpio} · ${address.toUpperCase()}`,
        insert: `'${address}'`,
        detail: `${sensor.temp.toFixed(1)} °C`,
        match: `${sensor.index} ${sensor.gpio} ${address}`,
        kind: 'sensor' as const,
      };
    }),
);

const argumentCompletions = computed<IArgumentCompletion[]>(() => [
  { functionName: 'udp', argIndex: 0, items: peers.value },
  { functionName: 'ds', argIndex: 0, items: dallasSensors.value },
]);

const requestPeers = () => {
  if (!projectConfig.features.discovery) return;
  wsSend(KEY.DISCOVERY, { command: CMD.GET });
  wsSend(KEY.INFO);
};

watch(isInit, (ready) => {
  if (ready) requestPeers();
}, { immediate: true });
const isDownloadAvailable = computed(() => Boolean(source.value.trim()));
const lineCount = computed(() => getSourceLines(source.value));
const maxScripts = computed(() => manifest.value.maxScripts ?? projectConfig.maxSavedScripts);

const ranName = ref<string | null>(null);
let ranTimer: ReturnType<typeof setTimeout> | null = null;

const flashRan = (scriptName: string) => {
  ranName.value = scriptName;
  if (ranTimer) clearTimeout(ranTimer);
  ranTimer = setTimeout(() => {
    ranName.value = null;
  }, 2500);
};

const loadedCount = computed(
  () => scripts.value.filter((script) => (script.state & SCRIPT_STATE.LOADED) !== 0).length,
);

const metrics = computed<IRuntimeMetric[]>(() => {
  const value = runtime.value;
  const packName = getPackErrorName(value?.packError ?? 0);
  const errorName = value?.error ? getVmErrorName(value.error) : $t('scriptStudio.noError');
  const errorScript = scripts.value.find((script) => isScriptError(script.state))?.name ?? '';
  const errorText = [errorName, errorScript].filter(Boolean).join(' · ');
  return [
    { key: 'scripts', label: $t('scriptStudio.savedCount'), value: `${scripts.value.length}/${maxScripts.value}` },
    { key: 'cacheSlots', label: $t('scriptStudio.cacheSlots'), value: String(manifest.value.cacheSlots ?? projectConfig.cacheSlots) },
    { key: 'vm', label: 'VM', value: `v${manifest.value.vm}` },
    { key: 'pack', label: 'Pack', value: packName, isError: Boolean(value?.packError) },
    {
      key: 'lastError',
      label: $t('scriptStudio.lastError'),
      value: errorText,
      isError: Boolean(value?.error),
      title: errorText,
    },
    { key: 'errorPc', label: 'Error PC', value: String(value?.errorPc ?? 0) },
    { key: 'vmScripts', label: $t('scriptStudio.vmScripts'), value: String(loadedCount.value) },
  ];
});

const onCompile = (isSilent = false) => {
  const compiled = compileSource(source.value);
  if (isSilent) return;
  message.value = compiled.ok ? `${$t('scriptStudio.compiled')}: ${compiled.bytecode?.length ?? 0} ${$t('scriptStudio.bytes')}, ${$t('scriptStudio.stack')} ${compiled.stats?.stackMax ?? '?'}` : '';
};

const debouncedCompile = useDebounceFn(() => onCompile(true), 350);

const onRefreshList = async () => {
  try {
    await onRefresh();
  } catch (error) {
    message.value = getMessageText(error);
  }
};

const onLoadScript = async (scriptName: string) => {
  try {
    const payload = await onLoad(scriptName);
    if (!payload) return;
    name.value = payload.name;
    source.value = payload.source;
    savedSource.value = payload.source;
    savedName.value = payload.name;
    result.value = {
      ok: true,
      errors: [],
      warnings: [],
      bytecode: payload.bytes,
      disassembly: payload.disassembly,
      source: payload.source,
    };
    message.value = $t('scriptStudio.decompiled');
    ranName.value = null;
  } catch (error) {
    message.value = getMessageText(error);
  }
};

const onSelectScript = async (script: IScriptListItem) => {
  if (script.name === name.value) return;
  if (isDirty.value) {
    discardAction.value = { type: 'select', name: script.name };
    return;
  }
  await onLoadScript(script.name);
};

const onReloadCurrent = async () => {
  if (!currentEntry.value) return;
  if (isDirty.value) {
    discardAction.value = { type: 'reload' };
    return;
  }
  await onLoadScript(name.value);
};

const onSaveScript = async (isRunAfterSave: boolean): Promise<boolean> => {
  onCompile(true);
  const compiled = result.value;
  if (!compiled?.ok || !compiled.bytecode) return false;
  const targetName = name.value;
  const targetSource = source.value;
  try {
    const isSaved = await onSave(targetName, compiled.bytecode, isRunAfterSave);
    if (!isSaved) return false;
    if (name.value === targetName) {
      savedName.value = targetName;
      savedSource.value = targetSource;
    }
    message.value = isRunAfterSave ? $t('scriptStudio.started') : $t('scriptStudio.saved');
    await onRefreshList();
    if (isRunAfterSave) {
      const entry = scripts.value.find((script) => script.name === targetName);
      if (!entry || !isScriptActive(entry.state)) flashRan(targetName);
    }
    return true;
  } catch (error) {
    message.value = getMessageText(error);
    return false;
  }
};

const onRunNamed = async (scriptName: string) => {
  try {
    if (!(await onRun(scriptName))) return;
    message.value = $t('scriptStudio.started');
    await onRefreshList();
    const entry = scripts.value.find((script) => script.name === scriptName);
    if (!entry || !isScriptActive(entry.state)) flashRan(scriptName);
  } catch (error) {
    message.value = getMessageText(error);
  }
};

const onRunShortcut = async () => {
  if (!name.value) return;
  if (isDirty.value) {
    await onSaveScript(true);
    return;
  }
  await onRunNamed(name.value);
};

const onStopNamed = async (scriptName: string) => {
  try {
    if (!(await onStop(scriptName))) return;
    message.value = $t('scriptStudio.stopped');
    if (ranName.value === scriptName) ranName.value = null;
    await onRefreshList();
  } catch (error) {
    message.value = getMessageText(error);
  }
};

const onToggleRun = async (script: IScriptListItem) => {
  if (isScriptActive(script.state)) {
    await onStopNamed(script.name);
    return;
  }
  if (script.name === name.value && isDirty.value) {
    await onSaveScript(true);
    return;
  }
  if (script.name !== name.value) {
    if (isDirty.value) {
      discardAction.value = { type: 'run', name: script.name };
      return;
    }
    await onLoadScript(script.name);
    if (name.value !== script.name) return;
  }
  await onRunNamed(script.name);
};

const onStopAllScripts = async () => {
  try {
    if (!(await onStopAll())) return;
    message.value = $t('scriptStudio.stopped');
    ranName.value = null;
    await onRefreshList();
  } catch (error) {
    message.value = getMessageText(error);
  }
};

const createNewScript = () => {
  let index = 1;
  while (scripts.value.some((script) => script.name === `script${index}`)) index += 1;
  name.value = `script${index}`;
  source.value = '';
  savedSource.value = '';
  savedName.value = '';
  resetResult();
  ranName.value = null;
  message.value = $t('scriptStudio.newScript');
  onCompile(true);
  void nextTick(() => editorRef.value?.focus());
};

const onNewScript = () => {
  if (isDirty.value) {
    discardAction.value = { type: 'new' };
    return;
  }
  createNewScript();
};

const onAskDelete = (scriptName: string) => {
  deleteTarget.value = scriptName;
};

const onConfirmDelete = async () => {
  const target = deleteTarget.value;
  if (!target || isBusy.value) return;
  try {
    if (!(await onRemove(target))) return;
    deleteTarget.value = null;
    message.value = $t('scriptStudio.deleted');
    if (name.value === target) {
      const next = scripts.value.find((script) => script.name !== target);
      if (next) await onLoadScript(next.name);
      else createNewScript();
    }
    await onRefreshList();
  } catch (error) {
    message.value = getMessageText(error);
  }
};

const scriptNameFromFile = (fileName: string): string => {
  const base = fileName.replace(/\.[^.]+$/, '').toLowerCase();
  let candidate = base
    .replace(/[^a-z0-9_-]/g, '_')
    .replace(/^[^a-z_]/, '_')
    .slice(0, SCRIPT_NAME_MAX_LENGTH);
  if (!isValidScriptName(candidate)) candidate = 'imported';
  if (scripts.value.some((script) => script.name === candidate)) {
    let index = 2;
    let next = candidate;
    while (scripts.value.some((script) => script.name === next)) {
      const suffix = String(index);
      next = `${candidate.slice(0, SCRIPT_NAME_MAX_LENGTH - suffix.length)}${suffix}`;
      index += 1;
    }
    candidate = next;
  }
  return candidate;
};

const applyImported = (importedName: string, text: string) => {
  name.value = importedName;
  source.value = text;
  savedSource.value = '';
  savedName.value = '';
  resetResult();
  ranName.value = null;
  message.value = $t('scriptStudio.imported');
  onCompile(true);
  void nextTick(() => editorRef.value?.focus());
};

const onImportClick = () => {
  importInput.value?.click();
};

const onImportFile = async (event: Event) => {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = '';
  if (!file) return;
  const text = await file.text();
  if (!text.trim()) {
    message.value = $t('scriptStudio.importEmpty');
    return;
  }
  if (isDirty.value) {
    discardAction.value = { type: 'import', fileName: file.name, source: text };
    return;
  }
  applyImported(scriptNameFromFile(file.name), text);
};

const runDiscardAction = async () => {
  const action = discardAction.value;
  discardAction.value = null;
  if (!action) return;
  if (action.type === 'select') await onLoadScript(action.name);
  else if (action.type === 'run') {
    await onLoadScript(action.name);
    if (name.value === action.name) await onRunNamed(action.name);
  } else if (action.type === 'reload') await onLoadScript(name.value);
  else if (action.type === 'new') createNewScript();
  else if (action.type === 'import') applyImported(scriptNameFromFile(action.fileName), action.source);
};

const onDiscardSave = async () => {
  if (!(await onSaveScript(false))) return;
  await runDiscardAction();
};

const onDiscardDiscard = async () => {
  await runDiscardAction();
};

const onDownload = () => {
  if (!source.value.trim()) return;
  downloadBlob(source.value, `${name.value || 'script'}.js`, 'text/javascript');
};

const onRenameSave = (nextName: string) => {
  if (scripts.value.some((script) => script.name === nextName)) {
    message.value = $t('scriptStudio.nameTaken');
    return;
  }
  isRenameOpen.value = false;
  if (nextName === name.value) return;
  name.value = nextName;
  message.value = $t('scriptStudio.newScript');
};

const onClearLogs = () => {
  logs.value = [];
};

watch(source, () => {
  ranName.value = null;
  void debouncedCompile();
});

onBeforeUnmount(() => {
  if (ranTimer) clearTimeout(ranTimer);
});

onMounted(async () => {
  requestPeers();
  const isAvailable = await loadCapabilities();
  if (!isAvailable) {
    message.value = $t('scriptStudio.vmUnavailableHint');
    return;
  }
  await onRefreshList();
  const initial = scripts.value[0];
  if (initial) await onLoadScript(initial.name);
});
</script>

<template>
  <VCard variant="glass" padding="none" class="flex min-w-0 flex-col">
    <ScriptStudioToolbar
      :name="name"
      :is-busy="isBusy"
      :is-vm-available="isVmAvailable"
      :is-settings-open="isSettingsOpen"
      :is-download-available="isDownloadAvailable"
      :is-dirty="isDirty"
      @save="onSaveScript(false)"
      @rename="isRenameOpen = true"
      @reload="onReloadCurrent"
      @import="onImportClick"
      @download="onDownload"
      @stop-all="onStopAllScripts"
      @toggle-settings="isSettingsOpen = !isSettingsOpen"
    />

    <ScriptStudioMetrics
      v-if="isSettingsOpen"
      :metrics="metrics"
    >
      <div class="flex flex-wrap items-center gap-2">
        <VButton size="sm" variant="soft" color="gray" @click="isDetailsOpen = true">
          <VIcon name="list-check" :size="14" />
          {{ $t('scriptStudio.details') }}
        </VButton>
        <VButton
          size="sm"
          variant="soft"
          color="gray"
          href="https://docs.vuesp.ru/vuesp/scripts/"
          target="_blank"
          rel="noreferrer"
          :title="$t('scriptStudio.scriptDocs')"
          :aria-label="$t('scriptStudio.scriptDocs')"
        >
          <VIcon name="book" :size="14" />
        </VButton>
      </div>
    </ScriptStudioMetrics>

    <ScriptStudioTabs
      :scripts="scripts"
      :active-name="name"
      :draft-name="draftName"
      :is-busy="isBusy"
      :is-dirty="isDirty"
      :max-scripts="maxScripts"
      :ran-name="ranName"
      @select="onSelectScript"
      @toggle-run="onToggleRun"
      @remove="onAskDelete"
      @create="onNewScript"
    />

    <BytecodeEditor
      ref="editor"
      v-model="source"
      :manifest="manifest"
      :script-names="scriptNames"
      :errors="diagnostics"
      :device-suggestions="suggestions"
      :argument-completions="argumentCompletions"
      :line-count="lineCount"
      :byte-count="byteCount"
      :stack-max="stackMax"
      :t="$t"
      @save="onSaveScript(false)"
      @run="onRunShortcut"
    />

    <ScriptStudioLogs :name="name" :logs="logs" @clear="onClearLogs" />
  </VCard>

  <ScriptDetailsDialog v-if="isDetailsOpen" :disassembly="result?.disassembly ?? ''" :hex="hex" @close="isDetailsOpen = false" />
  <ScriptDeleteDialog v-if="deleteTarget" :name="deleteTarget" :is-busy="isBusy" @confirm="onConfirmDelete" @close="deleteTarget = null" />
  <ScriptRenameDialog v-if="isRenameOpen" :name="name" :is-busy="isBusy" @save="onRenameSave" @close="isRenameOpen = false" />
  <ScriptDiscardDialog v-if="discardAction" @save="onDiscardSave" @discard="onDiscardDiscard" @cancel="discardAction = null" />
  <input ref="importInput" type="file" accept=".js,.txt,.vjs" class="hidden" @change="onImportFile" />
</template>
