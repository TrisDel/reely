// Pairing a box: ask who it is, get this phone's token, remember both.

import * as Device from 'expo-device';

import { api, Box } from './api.ts';

export function phoneName(): string {
  return (Device.deviceName || Device.modelName || 'reely app').replace(/[^A-Za-z0-9 ._()-]/g, '').slice(0, 60) || 'reely app';
}

type Add = (box: Omit<Box, 'id'>) => Promise<Box>;

export async function pairWithCode(host: string, code: string, add: Add): Promise<Box> {
  const info = await api.info(host, 4000);
  const token = await api.pairWithCode(host, code, phoneName());
  return add({ name: info.name, host, token });
}

export async function pairWithPassword(host: string, user: string, password: string, add: Add): Promise<Box> {
  const info = await api.info(host, 4000);
  const token = await api.pairWithPassword(host, user, password, phoneName());
  return add({ name: info.name, host, token });
}
