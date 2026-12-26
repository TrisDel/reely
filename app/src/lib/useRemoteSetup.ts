// The remote's buttons and settings, kept on the phone.

import { useCallback, useEffect, useState } from 'react';
import * as SecureStore from 'expo-secure-store';

import { DEFAULT_SETUP, readSetup, RemoteSetup } from './buttons.ts';

const KEY = 'reely.remote.setup';

export function useRemoteSetup() {
  const [setup, setSetup] = useState<RemoteSetup>(DEFAULT_SETUP);
  useEffect(() => {
    SecureStore.getItemAsync(KEY).then((t) => setSetup(readSetup(t))).catch(() => {});
  }, []);
  const change = useCallback((next: Partial<RemoteSetup>) => {
    setSetup((now) => {
      const s = { ...now, ...next };
      SecureStore.setItemAsync(KEY, JSON.stringify(s)).catch(() => {});
      return s;
    });
  }, []);
  return [setup, change] as const;
}
