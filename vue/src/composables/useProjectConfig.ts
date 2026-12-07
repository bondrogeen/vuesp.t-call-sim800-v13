import { VUESP_CONFIG } from '@/generated/vuespConfig';
import { SCRIPT_LIMITS } from '@/generated/scriptManifest';

// Only the build-time values used by the UI. Everything else stays in
// vuesp.config.yaml and is generated for the firmware.
export const useProjectConfig = () => ({
  features: VUESP_CONFIG.features,
  maxSavedScripts: SCRIPT_LIMITS.maxSavedScripts,
  cacheSlots: SCRIPT_LIMITS.cacheSlots,
});
