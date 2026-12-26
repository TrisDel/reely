// The box's menu (tap its name on the remote): which reely it runs, look for
// an update now, the sleep timer, standby, shut down, or switch to another box.

import { useEffect, useState } from 'react';
import { Modal, Pressable, StyleSheet, Text, View } from 'react-native';
import { router } from 'expo-router';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { api, Box, PowerStatus } from '@/lib/api.ts';
import { C } from '@/lib/theme.ts';

const SLEEP: { label: string; value: number | 'end' }[] = [
  { label: 'Off', value: 0 }, { label: '30 minutes', value: 30 }, { label: '1 hour', value: 60 },
  { label: '1½ hours', value: 90 }, { label: '2 hours', value: 120 }, { label: 'When what’s playing ends', value: 'end' },
];

export function sleepText(p: PowerStatus | null): string {
  if (!p) return 'Sleep timer';
  if (p.sleep.mode === 'end') return 'Sleep timer · when this ends';
  if (p.sleep.mode === 'timer') return `Sleep timer · ${p.sleep.minutesLeft} min left`;
  return 'Sleep timer';
}

export function BoxMenu({ box, version, open, onClose, onCheck, checking, onShutDown, onStandby, onHandsFree, onChangeRemote, onNote }: {
  box: Box; version?: string; open: boolean; onClose: () => void; onCheck?: () => void; checking?: boolean;
  onShutDown?: () => void; onStandby?: () => void; onHandsFree?: () => void; onChangeRemote?: () => void; onNote?: (text: string) => void;
}) {
  const { top } = useSafeAreaInsets();
  const [page, setPage] = useState<'main' | 'sleep'>('main');
  const [power, setPower] = useState<PowerStatus | null>(null);
  // What's set, each time the menu opens (only boxes that can shut down).
  useEffect(() => {
    if (!open || !onShutDown) return;
    let alive = true;
    api.power(box).then((p) => { if (alive) setPower(p); }).catch(() => {});
    return () => { alive = false; };
  }, [open, box, onShutDown]);
  const close = () => { setPage('main'); onClose(); };
  const pickSleep = (value: number | 'end', label: string) => {
    close();
    api.setSleep(box, value)
      .then((p) => { setPower(p); onNote?.(value === 0 ? 'Sleep timer off' : `Sleep timer: ${label.toLowerCase()}`); })
      .catch((e) => onNote?.(e instanceof Error ? e.message : String(e)));
  };
  const row = (label: string, icon: keyof typeof MaterialIcons.glyphMap, onPress: () => void, accent = false, danger = false) => (
    <Pressable style={({ pressed }) => [styles.row, pressed && { backgroundColor: C.surfaceHi }]}
               onPress={() => { close(); onPress(); }}>
      <MaterialIcons name={icon} size={20} color={accent ? C.accent : danger ? C.warn : C.dim} />
      <Text style={[styles.rowText, accent && { color: C.accent }, danger && { color: C.warn }]}>{label}</Text>
    </Pressable>
  );
  return (
    <Modal visible={open} transparent animationType="fade" onRequestClose={close}>
      <Pressable style={styles.shade} onPress={close} accessibilityLabel="Close the menu">
        <View style={[styles.card, { marginTop: top + 54 }]}>
          <View style={styles.head}>
            <Text style={styles.name} numberOfLines={1}>{box.name}</Text>
            <Text style={styles.sub} numberOfLines={1}>
              {version ? `reely ${version} · ` : ''}{box.host.replace(/:8080$/, '')}
            </Text>
          </View>
          {page === 'sleep' ? (
            SLEEP.map((o) => {
              const on = power ? (o.value === 'end' ? power.sleep.mode === 'end' : o.value === 0 && power.sleep.mode === '') : false;
              return (
                <Pressable key={String(o.value)} style={({ pressed }) => [styles.row, pressed && { backgroundColor: C.surfaceHi }]}
                           onPress={() => pickSleep(o.value, o.label)}>
                  <MaterialIcons name={on ? 'check' : 'schedule'} size={20} color={on ? C.accent : C.dim} />
                  <Text style={styles.rowText}>{o.label}</Text>
                </Pressable>
              );
            })
          ) : (
            <>
              {onCheck && row(checking ? 'Checking for updates…' : 'Check for updates', 'system-update', onCheck, true)}
              {onShutDown && (
                <Pressable style={({ pressed }) => [styles.row, pressed && { backgroundColor: C.surfaceHi }]}
                           onPress={() => setPage('sleep')}>
                  <MaterialIcons name="bedtime" size={20} color={C.dim} />
                  <Text style={styles.rowText}>{sleepText(power)}</Text>
                </Pressable>
              )}
              {onChangeRemote && row('Change the remote', 'tune', onChangeRemote)}
              {onHandsFree && row('Try hands-free', 'mic', onHandsFree)}
              {onStandby && power?.standby?.works && row('Standby', 'nightlight-round', onStandby)}
              {onShutDown && row('Shut down', 'power-settings-new', onShutDown, false, true)}
              {row('Switch box', 'swap-horiz', () => router.navigate('/'))}
            </>
          )}
        </View>
      </Pressable>
    </Modal>
  );
}

const styles = StyleSheet.create({
  shade: { flex: 1, backgroundColor: 'rgba(0,0,0,0.45)', paddingHorizontal: 16 },
  card: { backgroundColor: C.surface, borderRadius: 16, overflow: 'hidden' },
  head: { padding: 14, borderBottomWidth: StyleSheet.hairlineWidth, borderBottomColor: C.line },
  name: { color: C.text, fontSize: 17, fontWeight: '600' },
  sub: { color: C.dim, fontSize: 13, marginTop: 2 },
  row: {
    flexDirection: 'row', alignItems: 'center', gap: 12, paddingHorizontal: 14, paddingVertical: 14,
    borderBottomWidth: StyleSheet.hairlineWidth, borderBottomColor: C.line,
  },
  rowText: { color: C.text, fontSize: 16 },
});
