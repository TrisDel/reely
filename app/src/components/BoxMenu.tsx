// The box's menu (tap its name on the remote): which reely it runs, look for
// an update now, or switch to another box.

import { Modal, Pressable, StyleSheet, Text, View } from 'react-native';
import { router } from 'expo-router';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { Box } from '@/lib/api.ts';
import { C } from '@/lib/theme.ts';

export function BoxMenu({ box, version, open, onClose, onCheck, checking, onShutDown }: {
  box: Box; version?: string; open: boolean; onClose: () => void; onCheck?: () => void; checking?: boolean;
  onShutDown?: () => void;
}) {
  const { top } = useSafeAreaInsets();
  const row = (label: string, icon: keyof typeof MaterialIcons.glyphMap, onPress: () => void, accent = false, danger = false) => (
    <Pressable style={({ pressed }) => [styles.row, pressed && { backgroundColor: C.surfaceHi }]}
               onPress={() => { onClose(); onPress(); }}>
      <MaterialIcons name={icon} size={20} color={accent ? C.accent : danger ? C.warn : C.dim} />
      <Text style={[styles.rowText, accent && { color: C.accent }, danger && { color: C.warn }]}>{label}</Text>
    </Pressable>
  );
  return (
    <Modal visible={open} transparent animationType="fade" onRequestClose={onClose}>
      <Pressable style={styles.shade} onPress={onClose} accessibilityLabel="Close the menu">
        <View style={[styles.card, { marginTop: top + 54 }]}>
          <View style={styles.head}>
            <Text style={styles.name} numberOfLines={1}>{box.name}</Text>
            <Text style={styles.sub} numberOfLines={1}>
              {version ? `reely ${version} · ` : ''}{box.host.replace(/:8080$/, '')}
            </Text>
          </View>
          {onCheck && row(checking ? 'Looking for updates…' : 'Check for updates', 'system-update', onCheck, true)}
          {onShutDown && row('Shut down', 'power-settings-new', onShutDown, false, true)}
          {row('Switch box', 'swap-horiz', () => router.navigate('/'))}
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
