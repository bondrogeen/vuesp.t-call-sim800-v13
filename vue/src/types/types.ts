import type { IDashboardItem, IDialog, IMenuItem, INotification, IPackage, ISuggestion } from 'vuesp-components/types';
import type { IDallas, IDevice, IDiscovery, IEvent, IGsm, IGsmSms, IInfo, IBuffer, IMessage, IModbus, IModbusProfile, IModbusRaw, IPort, IProgress, ISerialPort, ISettings, TKey } from '@/generated/protocol';
import type { IScriptConstants } from 'vuesp-components/script/core';

export type { TMessage } from '@/generated/protocol';

export type TSend = (key: TKey | number, object?: object) => void;


import type { IModbusMap } from 'vuesp-components/device';

export interface IAppStore {
  modbusMap: IModbusMap | null;
  menu: IMenuItem[];
  dashboard: IDashboardItem[];
  suggestions: ISuggestion[];
  constants: IScriptConstants;
  theme: string;
  dialog: IDialog;
  dialogInfo: boolean;
  pkg: IPackage;
  notifications: INotification[];
}


export interface IWebSocket {
  socket: WebSocket | null;
  pingClient: number;
  pingDevice: number;
  isInit: boolean;
  infoLoaded: boolean;
}


export interface IWebSocketStore {
  settings: ISettings;
  main: IStateMain;
  progress: IProgress;
  message: IMessage;
}

export interface IModbusVarView {
  id: string;
  name: string;
  type: number;
  unit: string;
  decimals: number;
  value: number;
  text: string;
  quality: number;
  updated: number;
}

export interface IStateMain {
  dallas: Record<string, IDallas>;
  discovery: Record<string, IDiscovery>;
  info: IInfo;
  ports: Record<string, IPort>;
  device: IDevice;
  gsm: IGsm;
  sms: IGsmSms[];
  serialport: ISerialPort;
  buffer: IBuffer;
  event: IEvent;
  modbus: IModbus;
  modbusProfile: IModbusProfile;
  modbusRaw: IModbusRaw;
  vars: Record<string, IModbusVarView>;
  bank: Record<number, number>;
  slots: Record<number, IMessage>;
}
