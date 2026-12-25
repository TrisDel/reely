// The TV's home screen on the phone: tap a tile and it opens on the TV.

import { useState } from 'react';
import { Image, Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';

import { appIconSource, Box, TvApp } from '@/lib/api.ts';
import { C } from '@/lib/theme.ts';

const GAP = 10;

export function TvApps({ box, apps, version, columns, tileWidth, tileHeight, height, onOpen }: {
  box: Box; apps: TvApp[]; version: string; columns: number; tileWidth: number; tileHeight: number; height: number;
  onOpen: (app: TvApp) => void;
}) {
  const rows: TvApp[][] = [];
  for (let i = 0; i < apps.length; i += columns) rows.push(apps.slice(i, i + columns));
  return (
    <ScrollView style={{ maxHeight: height, flexGrow: 0 }} showsVerticalScrollIndicator={false} alwaysBounceVertical={false}>
      {rows.map((row) => (
        <View key={row[0].key} style={styles.row}>
          {row.map((app) => (
            <Pressable
              key={app.key}
              accessibilityRole="button"
              accessibilityLabel={`${app.name}, open on the TV`}
              accessibilityState={{ disabled: !app.enabled }}
              onPress={() => onOpen(app)}
              style={({ pressed }) => [{ width: tileWidth, opacity: app.enabled ? 1 : 0.4 }, pressed && styles.pressed]}
            >
              <Tile box={box} app={app} version={version} width={tileWidth} height={tileHeight} />
              <Text style={styles.name} numberOfLines={1}>{app.name}</Text>
            </Pressable>
          ))}
        </View>
      ))}
    </ScrollView>
  );
}

function Tile({ box, app, version, width, height }: { box: Box; app: TvApp; version: string; width: number; height: number }) {
  const [failed, setFailed] = useState(false);
  return (
    <View style={[styles.tile, { width, height, borderRadius: height * 0.2 }]}>
      {failed
        ? <Text style={styles.letter}>{app.name.slice(0, 1)}</Text>
        : <Image source={appIconSource(box, app.key, version)} style={{ width, height }} resizeMode="cover" onError={() => setFailed(true)} />}
    </View>
  );
}

const styles = StyleSheet.create({
  row: { flexDirection: 'row', gap: GAP },
  tile: { backgroundColor: C.surface, overflow: 'hidden', alignItems: 'center', justifyContent: 'center' },
  letter: { color: C.text, fontSize: 22, fontWeight: '600' },
  name: { color: C.text, fontSize: 12, lineHeight: 16, height: 24, textAlign: 'center', paddingTop: 3 },
  pressed: { opacity: 0.6, transform: [{ scale: 0.96 }] },
});
