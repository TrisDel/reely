// Small shared pieces: the remote's square buttons, wide buttons, a picture
// of what's playing.

import { ReactNode, useState } from 'react';
import { ActivityIndicator, Image, Pressable, StyleSheet, Text, View, ViewStyle } from 'react-native';
import { MaterialIcons } from '@expo/vector-icons';

import { artworkSource, Box } from '@/lib/api.ts';
import { C } from '@/lib/theme.ts';

type IconName = keyof typeof MaterialIcons.glyphMap;

/** A remote button: an icon; a hold does something else if given. */
export function KeyButton(props: {
  icon: IconName; label: string; onPress: () => void; onLongPress?: () => void; dim?: boolean; style?: ViewStyle;
}) {
  return (
    <Pressable
      accessibilityRole="button"
      accessibilityLabel={props.label}
      onPress={props.onPress}
      onLongPress={props.onLongPress}
      delayLongPress={450}
      style={({ pressed }) => [styles.key, pressed && styles.keyPressed, props.style]}
    >
      <MaterialIcons name={props.icon} size={26} color={props.dim ? '#5d6168' : C.text} />
    </Pressable>
  );
}

export function WideButton(props: { title: string; onPress: () => void; primary?: boolean; icon?: IconName; danger?: boolean }) {
  const color = props.primary ? C.onAccent : props.danger ? C.bad : C.text;
  return (
    <Pressable
      accessibilityRole="button"
      onPress={props.onPress}
      style={({ pressed }) => [
        styles.wide,
        props.primary ? styles.widePrimary : styles.wideGhost,
        pressed && { opacity: 0.75 },
      ]}
    >
      {props.icon && <MaterialIcons name={props.icon} size={20} color={color} style={{ marginRight: 8 }} />}
      <Text style={[styles.wideText, { color }]}>{props.title}</Text>
    </Pressable>
  );
}

/** The playing item's picture, or a plain tile when there isn't one (yet). */
export function Artwork({ box, artKey, size, radius = 10 }: { box: Box; artKey: string; size: number; radius?: number }) {
  const [failed, setFailed] = useState<string | null>(null);
  const tile: ViewStyle = { width: size, height: size, borderRadius: radius, backgroundColor: '#2a2219', overflow: 'hidden' };
  if (!artKey || failed === artKey) {
    return (
      <View style={[tile, { alignItems: 'center', justifyContent: 'center' }]}>
        <MaterialIcons name="movie" size={size * 0.4} color="#6b5a44" />
      </View>
    );
  }
  return (
    <View style={tile}>
      <Image
        source={artworkSource(box, artKey)}
        style={{ width: size, height: size }}
        resizeMode="cover"
        onError={() => setFailed(artKey)}
      />
    </View>
  );
}

export function Banner({ children, action, tone = 'warn', busy }: {
  children: ReactNode; action?: { title: string; onPress: () => void }; tone?: 'warn' | 'info'; busy?: boolean;
}) {
  return (
    <View style={[styles.banner, tone === 'info' && styles.bannerInfo]}>
      {busy && <ActivityIndicator size="small" color={C.accent} />}
      <Text style={[styles.bannerText, tone === 'info' && styles.bannerInfoText]}>{children}</Text>
      {action && (
        <Pressable onPress={action.onPress} hitSlop={8}>
          <Text style={styles.bannerAction}>{action.title}</Text>
        </Pressable>
      )}
    </View>
  );
}

const styles = StyleSheet.create({
  key: { flex: 1, height: 56, borderRadius: 16, backgroundColor: C.surface, alignItems: 'center', justifyContent: 'center' },
  keyPressed: { backgroundColor: C.surfaceHi },
  wide: { flexDirection: 'row', alignItems: 'center', justifyContent: 'center', borderRadius: 14, paddingVertical: 14, marginTop: 10 },
  widePrimary: { backgroundColor: C.accent },
  wideGhost: { borderWidth: 1, borderColor: C.line },
  wideText: { fontSize: 16, fontWeight: '600' },
  banner: { flexDirection: 'row', alignItems: 'center', gap: 12, backgroundColor: '#3a2a16', borderRadius: 12, padding: 12, marginBottom: 10 },
  bannerText: { flex: 1, color: C.warn, fontSize: 14 },
  bannerInfo: { backgroundColor: C.surface },
  bannerInfoText: { color: C.text },
  bannerAction: { color: C.accent, fontWeight: '600', fontSize: 14 },
});
