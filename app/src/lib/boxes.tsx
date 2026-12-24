// The boxes this phone is paired with: kept in the phone's keychain (the
// tokens are passwords in all but name), shared with every screen.

import * as SecureStore from 'expo-secure-store';
import { createContext, ReactNode, useCallback, useContext, useEffect, useMemo, useState } from 'react';

import type { Box } from './api.ts';

const LIST_KEY = 'reely.boxes';
const LAST_KEY = 'reely.lastBox';
const tokenKey = (id: string) => `reely.token.${id}`;

type Stored = { id: string; name: string; host: string; wake?: Box['wake'] };

type BoxesValue = {
  loaded: boolean;
  boxes: Box[];
  lastId: string | null;
  get(id: string): Box | undefined;
  /** A newly paired box (or the same box paired again: same name and address). */
  add(box: Omit<Box, 'id'>): Promise<Box>;
  update(id: string, change: Partial<Pick<Box, 'name' | 'host' | 'token' | 'wake'>>): Promise<void>;
  remove(id: string): Promise<void>;
  setLast(id: string): void;
};

const BoxesContext = createContext<BoxesValue | null>(null);

function newId(): string {
  return Math.random().toString(36).slice(2, 10) + Date.now().toString(36);
}

export function BoxesProvider({ children }: { children: ReactNode }) {
  const [boxes, setBoxes] = useState<Box[]>([]);
  const [lastId, setLastId] = useState<string | null>(null);
  const [loaded, setLoaded] = useState(false);

  useEffect(() => {
    (async () => {
      try {
        const list: Stored[] = JSON.parse((await SecureStore.getItemAsync(LIST_KEY)) ?? '[]');
        const withTokens = await Promise.all(list.map(async (b) => ({
          ...b, token: (await SecureStore.getItemAsync(tokenKey(b.id))) ?? '',
        })));
        setBoxes(withTokens);
        setLastId(await SecureStore.getItemAsync(LAST_KEY));
      } catch {
        setBoxes([]);
      }
      setLoaded(true);
    })();
  }, []);

  const save = useCallback(async (next: Box[]) => {
    setBoxes(next);
    const list: Stored[] = next.map(({ id, name, host, wake }) => ({ id, name, host, ...(wake ? { wake } : {}) }));
    await SecureStore.setItemAsync(LIST_KEY, JSON.stringify(list));
  }, []);

  const value = useMemo<BoxesValue>(() => ({
    loaded,
    boxes,
    lastId,
    get: (id) => boxes.find((b) => b.id === id),
    add: async (box) => {
      const same = boxes.find((b) => b.host === box.host || (b.name === box.name && b.name !== 'reely'));
      const id = same?.id ?? newId();
      const full: Box = { ...box, id };
      await SecureStore.setItemAsync(tokenKey(id), box.token);
      await save(same ? boxes.map((b) => (b.id === id ? full : b)) : [...boxes, full]);
      return full;
    },
    update: async (id, change) => {
      if (change.token !== undefined) await SecureStore.setItemAsync(tokenKey(id), change.token);
      await save(boxes.map((b) => (b.id === id ? { ...b, ...change } : b)));
    },
    remove: async (id) => {
      await SecureStore.deleteItemAsync(tokenKey(id));
      await save(boxes.filter((b) => b.id !== id));
      if (lastId === id) {
        setLastId(null);
        await SecureStore.deleteItemAsync(LAST_KEY);
      }
    },
    setLast: (id) => {
      setLastId(id);
      SecureStore.setItemAsync(LAST_KEY, id).catch(() => {});
    },
  }), [loaded, boxes, lastId, save]);

  return <BoxesContext.Provider value={value}>{children}</BoxesContext.Provider>;
}

export function useBoxes(): BoxesValue {
  const value = useContext(BoxesContext);
  if (!value) throw new Error('useBoxes outside BoxesProvider');
  return value;
}
