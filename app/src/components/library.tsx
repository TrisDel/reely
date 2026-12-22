// The library's building blocks: pictures (through the box), poster and
// landscape cards, a page header, and the Remote | Library switch.

import { ReactNode } from 'react';
import { Image, Pressable, StyleSheet, Text, View } from 'react-native';
import { router } from 'expo-router';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { Box, LibItem, pictureSource } from '@/lib/api.ts';
import { tick } from '@/lib/hooks.ts';
import { C } from '@/lib/theme.ts';

/** Where tapping an item goes: a library or folder lists, anything else opens. */
export function openItem(box: Box, item: LibItem) {
  if (item.type === 'CollectionFolder' || item.type === 'BoxSet' || item.type === 'Folder' || item.type === 'Playlist')
    router.push({ pathname: '/library/[id]/items/[parent]', params: { id: box.id, parent: item.id, title: item.name } });
  else
    router.push({ pathname: '/library/[id]/item/[item]', params: { id: box.id, item: item.id } });
}

export function Picture({ box, pic, width, height, radius = 10, progress, icon = 'movie' }: {
  box: Box; pic?: string; width: number; height: number; radius?: number; progress?: number;
  icon?: keyof typeof MaterialIcons.glyphMap;
}) {
  const source = pictureSource(box, pic);
  return (
    <View style={{ width, height, borderRadius: radius, backgroundColor: C.surfaceHi, overflow: 'hidden' }}>
      {source
        ? <Image source={source} style={{ width, height }} resizeMode="cover" />
        : <View style={styles.noPic}><MaterialIcons name={icon} size={Math.min(width, height) * 0.3} color={C.dim} /></View>}
      {progress !== undefined && progress > 0 && progress < 1 && (
        <View style={styles.bar}><View style={[styles.barFill, { width: `${Math.round(progress * 100)}%` }]} /></View>
      )}
    </View>
  );
}

/** A portrait card: poster and name. */
export function PosterCard({ box, item, width, onPress }: { box: Box; item: LibItem; width: number; onPress: () => void }) {
  return (
    <Pressable onPress={onPress} style={({ pressed }) => [{ width }, pressed && styles.pressed]} accessibilityLabel={item.name}>
      <Picture box={box} pic={item.poster ?? item.thumb} width={width} height={width * 1.5} progress={item.progress} />
      <Text style={styles.cardName} numberOfLines={1}>{item.name}</Text>
      {item.played
        ? <Text style={styles.cardSub}>Watched</Text>
        : item.year ? <Text style={styles.cardSub}>{item.year}</Text> : null}
    </Pressable>
  );
}

/** A landscape card: still, name, and what (episode) it is. */
export function WideCard({ box, item, width, onPress }: { box: Box; item: LibItem; width: number; onPress: () => void }) {
  return (
    <Pressable onPress={onPress} style={({ pressed }) => [{ width }, pressed && styles.pressed]} accessibilityLabel={item.name}>
      <Picture box={box} pic={item.thumb ?? item.backdrop ?? item.poster} width={width} height={width * 0.5625}
               progress={item.progress} />
      <Text style={styles.cardName} numberOfLines={1}>{item.name}</Text>
      {item.subtitle ? <Text style={styles.cardSub} numberOfLines={1}>{item.subtitle}</Text> : null}
    </Pressable>
  );
}

/** A page's top line: back, a title, and something on the right. */
export function PageHeader({ title, right, onBack }: { title?: string; right?: ReactNode; onBack?: () => void }) {
  return (
    <View style={styles.header}>
      <Pressable hitSlop={12} accessibilityLabel="Back"
                 onPress={onBack ?? (() => (router.canGoBack() ? router.back() : router.replace('/')))}>
        <MaterialIcons name="arrow-back-ios-new" size={22} color={C.text} />
      </Pressable>
      <Text style={styles.headerTitle} numberOfLines={1}>{title ?? ''}</Text>
      <View style={{ minWidth: 22 }}>{right}</View>
    </View>
  );
}

/** Remote | Library, at the bottom of both (switches without stacking up). */
export function BoxTabs({ boxId, current, style }: { boxId: string; current: 'remote' | 'library'; style?: object }) {
  const { bottom } = useSafeAreaInsets();
  const tab = (key: 'remote' | 'library', label: string, icon: keyof typeof MaterialIcons.glyphMap) => {
    const on = current === key;
    return (
      <Pressable
        style={styles.tab}
        accessibilityRole="tab"
        accessibilityState={{ selected: on }}
        onPress={() => {
          if (on) return;
          tick();
          router.replace(key === 'remote' ? `/remote/${boxId}` : `/library/${boxId}`);
        }}
      >
        <MaterialIcons name={icon} size={24} color={on ? C.accent : C.dim} />
        <Text style={[styles.tabText, on && { color: C.accent }]}>{label}</Text>
      </Pressable>
    );
  };
  return (
    <View style={[styles.tabs, { paddingBottom: Math.max(bottom, 8) }, style]} accessibilityRole="tablist">
      {tab('remote', 'Remote', 'gamepad')}
      {tab('library', 'Library', 'video-library')}
    </View>
  );
}

const styles = StyleSheet.create({
  noPic: { flex: 1, alignItems: 'center', justifyContent: 'center' },
  bar: { position: 'absolute', left: 6, right: 6, bottom: 6, height: 4, borderRadius: 2, backgroundColor: 'rgba(0,0,0,0.55)' },
  barFill: { height: 4, borderRadius: 2, backgroundColor: C.accent },
  pressed: { opacity: 0.7 },
  cardName: { color: C.text, fontSize: 14, fontWeight: '500', marginTop: 6 },
  cardSub: { color: C.dim, fontSize: 12, marginTop: 1 },
  header: { flexDirection: 'row', alignItems: 'center', gap: 14, paddingVertical: 10 },
  headerTitle: { flex: 1, color: C.text, fontSize: 18, fontWeight: '600' },
  tabs: { flexDirection: 'row', borderTopWidth: StyleSheet.hairlineWidth, borderTopColor: C.line, backgroundColor: C.bg, paddingTop: 8 },
  tab: { flex: 1, alignItems: 'center', gap: 2 },
  tabText: { color: C.dim, fontSize: 12, fontWeight: '500' },
});
