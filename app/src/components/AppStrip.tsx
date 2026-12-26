// The TV's apps in one row to swipe: tap one and it opens on the TV.

import { useState } from 'react';
import { Image, Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';

import { appIconSource, Box, TvApp } from '@/lib/api.ts';
import { C } from '@/lib/theme.ts';

const W = 74, H = 46;

export function AppStrip({ box, apps, version, onOpen }: { box: Box; apps: TvApp[]; version: string; onOpen: (app: TvApp) => void }) {
  return (
    <ScrollView horizontal showsHorizontalScrollIndicator={false} style={{ flexGrow: 0 }} contentContainerStyle={styles.row}>
      {apps.map((app) => (
        <Pressable
          key={app.key}
          accessibilityRole="button"
          accessibilityLabel={`${app.name}, open on the TV`}
          accessibilityState={{ disabled: !app.enabled }}
          onPress={() => onOpen(app)}
          style={({ pressed }) => [styles.app, { opacity: app.enabled ? 1 : 0.4 }, pressed && styles.pressed]}
        >
          <Tile box={box} app={app} version={version} />
          <Text style={styles.name} numberOfLines={1}>{app.name}</Text>
        </Pressable>
      ))}
    </ScrollView>
  );
}

function Tile({ box, app, version }: { box: Box; app: TvApp; version: string }) {
  const [failed, setFailed] = useState(false);
  return (
    <View style={styles.tile}>
      {failed
        ? <Text style={styles.letter}>{app.name.slice(0, 1)}</Text>
        : <Image source={appIconSource(box, app.key, version)} style={{ width: W, height: H }} resizeMode="cover" onError={() => setFailed(true)} />}
    </View>
  );
}

const styles = StyleSheet.create({
  row: { gap: 10, paddingVertical: 4 },
  app: { width: W, alignItems: 'center' },
  tile: { width: W, height: H, borderRadius: 10, backgroundColor: C.surface, overflow: 'hidden', alignItems: 'center', justifyContent: 'center' },
  letter: { color: C.text, fontSize: 20, fontWeight: '600' },
  name: { color: C.text, fontSize: 12, marginTop: 4 },
  pressed: { opacity: 0.6, transform: [{ scale: 0.95 }] },
});
