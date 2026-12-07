import { computed, ref, shallowRef, watch } from 'vue';
import type { Ref } from 'vue';
import type { CompileResult, CapabilityManifest, IConstantSpec, IScriptConstants, TConstantType } from 'vuesp-components/script/core';
import { compile } from 'vuesp-components/script/core';
import { DEFAULT_MANIFEST } from '@/scriptProfile';
import { useBytecodeApi } from './useBytecodeApi';
import { hexDump } from '@/utils/scriptStudio';

const inferConstantType = (value: number | string | boolean): TConstantType => {
  if (typeof value === 'string') return 'string';
  if (typeof value === 'boolean') return 'bool';
  return Number.isInteger(value) ? 'int' : 'float';
};

export const useBytecodeCompile = (scriptConstants?: Ref<IScriptConstants>) => {
  const api = useBytecodeApi();
  const applyConstants = (base: CapabilityManifest): CapabilityManifest => {
    const data = scriptConstants?.value;
    const constants: IConstantSpec[] = Object.entries(data?.items ?? {}).map(([name, item]) => ({
      name,
      type: item.type ?? inferConstantType(item.value),
      value: item.value,
      result: item.result,
      group: item.group,
      description: item.description,
    }));
    return {
      ...base,
      dataVars: base.dataVars ?? DEFAULT_MANIFEST.dataVars,
      constants,
      constantArgs: data?.args ?? {},
    };
  };
  const manifest = ref<CapabilityManifest>(applyConstants(DEFAULT_MANIFEST));
  const result = shallowRef<CompileResult | null>(null);
  const isVmAvailable = ref(true);

  const diagnostics = computed(() => result.value?.errors ?? []);
  const hex = computed(() => (result.value?.bytecode ? hexDump(result.value.bytecode) : ''));
  const stackMax = computed(() => result.value?.stats?.stackMax ?? null);
  const byteCount = computed(() => result.value?.bytecode?.length ?? 0);

  const loadCapabilities = async (): Promise<boolean> => {
    try {
      const capabilities = await api.getCapabilities();
      isVmAvailable.value = capabilities !== null;
      const base = capabilities ?? DEFAULT_MANIFEST;
      manifest.value = applyConstants(base);
    } catch {
      isVmAvailable.value = false;
      manifest.value = applyConstants(DEFAULT_MANIFEST);
    }
    return isVmAvailable.value;
  };

  if (scriptConstants) {
    watch(scriptConstants, () => {
      manifest.value = applyConstants(manifest.value);
    });
  }

  const compileSource = (source: string): CompileResult => {
    result.value = compile(source, { manifest: manifest.value });
    return result.value;
  };

  const resetResult = () => {
    result.value = null;
  };

  const getSourceLines = (source: string): number => source.split('\n').length;

  return {
    manifest,
    result,
    isVmAvailable,
    diagnostics,
    hex,
    stackMax,
    byteCount,
    loadCapabilities,
    compileSource,
    resetResult,
    getSourceLines,
  };
};
