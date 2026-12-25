// The boxes: the paired ones, and reely boxes found on this network that
// aren't paired yet. Scan the TV's code to add one, or type an address.

import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { useCallback, useEffect, useRef, useState } from 'react';
import { Alert, Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';
import { router, useFocusEffect } from 'expo-router';
import { MaterialIcons } from '@expo/vector-icons';
import { useZeroconf } from 'react-native-zeroconf';

import { WideButton } from '@/components/ui.tsx';
import { api, Box } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { C } from '@/lib/theme.ts';

type Found = { name: string; host: string };

let openedLastOnce = false;

export default function Boxes() {
  const { bottom } = useSafeAreaInsets();
  const { loaded, boxes, lastId, update, remove } = useBoxes();
  const [focused, setFocused] = useState(true);
  const [online, setOnline] = useState<Record<string, boolean>>({});
  const { services, error } = useZeroconf({ type: 'reely', protocol: 'tcp', enabled: focused });

  useFocusEffect(useCallback(() => {
    setFocused(true);
    return () => setFocused(false);
  }, []));

  // The app opens on the box used last.
  useEffect(() => {
    if (!loaded || openedLastOnce) return;
    openedLastOnce = true;
    if (lastId && boxes.some((b) => b.id === lastId)) router.push(`/remote/${lastId}`);
  }, [loaded, lastId, boxes]);

  const found: Found[] = services
    .map((s) => ({ name: s.name, host: `${s.ipv4[0] ?? s.host.replace(/\.$/, '')}:${s.port}` }))
    .filter((f, i, all) => all.findIndex((g) => g.host === f.host) === i);

  // Which paired boxes answer; a box found under its name at a new address
  // (the router gave it another one) is followed there.
  const boxesRef = useRef<Box[]>(boxes);
  useEffect(() => { boxesRef.current = boxes; }, [boxes]);
  useEffect(() => {
    if (!focused) return;
    let alive = true;
    const check = async () => {
      const result: Record<string, boolean> = {};
      await Promise.all(boxesRef.current.map(async (b) => {
        try { await api.info(b.host); result[b.id] = true; } catch { result[b.id] = false; }
      }));
      if (!alive) return;
      setOnline(result);
      for (const b of boxesRef.current) {
        const moved = found.find((f) => f.name === b.name && f.host !== b.host);
        if (!result[b.id] && moved) update(b.id, { host: moved.host });
      }
    };
    check();
    const t = setInterval(check, 5000);
    return () => { alive = false; clearInterval(t); };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [focused, boxes.length, services.length]);

  const unpaired = found.filter((f) => !boxes.some((b) => b.host === f.host));

  const pairFound = (f: Found) => {
    Alert.alert(`Pair with ${f.name}`, 'On the TV, hold OK on the TV tile: it shows a code to scan.', [
      { text: 'Scan the code', onPress: () => router.push({ pathname: '/scan', params: { host: f.host } }) },
      { text: 'Use the password', onPress: () => router.push({ pathname: '/add', params: { host: f.host } }) },
      { text: 'Cancel', style: 'cancel' },
    ]);
  };

  const confirmRemove = (b: Box) => {
    Alert.alert(`Remove ${b.name}?`, 'This phone will no longer be connected to the box.', [
      { text: 'Cancel', style: 'cancel' },
      {
        text: 'Remove', style: 'destructive',
        onPress: async () => { api.unpair(b).catch(() => {}); await remove(b.id); },
      },
    ]);
  };

  return (
    <ScrollView contentInsetAdjustmentBehavior="automatic" contentContainerStyle={[styles.page, { paddingBottom: 40 + bottom }]}>
      {boxes.length > 0 && <Text style={styles.section}>Your boxes</Text>}
      {boxes.map((b) => (
        <Pressable
          key={b.id}
          onPress={() => router.push(`/remote/${b.id}`)}
          onLongPress={() => confirmRemove(b)}
          style={({ pressed }) => [styles.row, pressed && styles.rowPressed]}
        >
          <View style={[styles.dot, { backgroundColor: online[b.id] === false ? '#5d6168' : C.ok }]} />
          <View style={{ flex: 1 }}>
            <Text style={styles.name}>{b.name}</Text>
            <Text style={styles.sub}>{b.host}{online[b.id] === false ? ' · not answering' : ''}</Text>
          </View>
          <MaterialIcons name="chevron-right" size={22} color={C.dim} />
        </Pressable>
      ))}

      {unpaired.length > 0 && <Text style={styles.section}>Found on this network</Text>}
      {unpaired.map((f) => (
        <Pressable key={f.host} onPress={() => pairFound(f)} style={({ pressed }) => [styles.row, pressed && styles.rowPressed]}>
          <View style={[styles.dot, { backgroundColor: C.accent }]} />
          <View style={{ flex: 1 }}>
            <Text style={styles.name}>{f.name}</Text>
            <Text style={styles.sub}>{f.host} · not paired</Text>
          </View>
          <Text style={styles.pair}>Pair</Text>
        </Pressable>
      ))}

      {boxes.length === 0 && unpaired.length === 0 && (
        <View style={styles.empty}>
          <MaterialIcons name="tv" size={44} color={C.dim} />
          <Text style={styles.emptyText}>
            {error ? "Looking for boxes isn't allowed: turn on Local Network for reely in the phone's Settings, or scan the TV's code."
              : 'Looking for reely boxes on this network…'}
          </Text>
        </View>
      )}

      <WideButton primary icon="qr-code-scanner" title="Scan the code on the TV" onPress={() => router.push('/scan')} />
      <WideButton title="Enter an address" onPress={() => router.push('/add')} />
      <Text style={styles.hint}>On the TV, hold OK on the TV tile to show the code.</Text>
    </ScrollView>
  );
}

const styles = StyleSheet.create({
  page: { padding: 16, paddingBottom: 40 },
  section: { color: C.dim, fontSize: 13, fontWeight: '600', marginTop: 12, marginBottom: 8, textTransform: 'uppercase', letterSpacing: 0.6 },
  row: { flexDirection: 'row', alignItems: 'center', gap: 12, backgroundColor: C.surface, borderRadius: 14, padding: 14, marginBottom: 8 },
  rowPressed: { backgroundColor: C.surfaceHi },
  dot: { width: 9, height: 9, borderRadius: 5 },
  name: { color: C.text, fontSize: 17, fontWeight: '500' },
  sub: { color: C.dim, fontSize: 13, marginTop: 2 },
  pair: { color: C.accent, fontWeight: '600' },
  empty: { alignItems: 'center', paddingVertical: 40, gap: 14 },
  emptyText: { color: C.dim, textAlign: 'center', fontSize: 15, lineHeight: 21, paddingHorizontal: 20 },
  hint: { color: C.dim, textAlign: 'center', fontSize: 13, marginTop: 14 },
});
