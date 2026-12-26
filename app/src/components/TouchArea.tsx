// The remote's swipe area: slide to move on the TV, tap for OK, hold for the
// menu (see lib/glide.ts). The keys go out one request at a time and in
// order; what piles up meanwhile goes together.

import { useEffect, useRef, useState } from 'react';
import { Animated, GestureResponderEvent, LayoutChangeEvent, StyleSheet, Text, View } from 'react-native';
import * as Haptics from 'expo-haptics';
import { MaterialIcons } from '@expo/vector-icons';

import { Glide, Press, SPEEDS, Speed } from '@/lib/glide.ts';
import type { Direction } from '@/lib/logic.ts';
import { C } from '@/lib/theme.ts';

type Key = Direction | 'ok' | 'menu';

export function TouchArea({ speed, send, style }: {
  speed: Speed; send: (key: Key, count: number) => Promise<unknown>; style?: object;
}) {
  const glide = useRef(new Glide(SPEEDS[speed]));
  useEffect(() => { glide.current.setStep(SPEEDS[speed]); }, [speed]);
  const size = useRef({ w: 1, h: 1 });
  const timer = useRef<ReturnType<typeof setInterval> | null>(null);
  const [finger] = useState(() => new Animated.ValueXY({ x: 0, y: 0 }));
  const [seen] = useState(() => new Animated.Value(0));
  const [place] = useState(() => ({ x: Animated.subtract(finger.x, 26), y: Animated.subtract(finger.y, 26) }));
  const [lit, setLit] = useState<Key | null>(null);
  const litTimer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const [used, setUsed] = useState(false);

  // One request at a time.
  const waiting = useRef<Press[]>([]);
  const busy = useRef(false);
  const sendRef = useRef(send);
  useEffect(() => { sendRef.current = send; }, [send]);
  const pump = async () => {
    if (busy.current) return;
    busy.current = true;
    while (waiting.current.length) {
      const p = waiting.current.shift()!;
      await sendRef.current(p.key, p.count).catch(() => {});
    }
    busy.current = false;
  };
  const take = (presses: Press[]) => {
    for (const p of presses) {
      const last = waiting.current[waiting.current.length - 1];
      if (last && last.key === p.key && p.key !== 'ok' && p.key !== 'menu') last.count += p.count;
      else waiting.current.push({ ...p });
      if (p.key === 'ok' || p.key === 'menu') Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Medium).catch(() => {});
      else for (let i = 0; i < Math.min(p.count, 3); i++) Haptics.selectionAsync().catch(() => {});
      setLit(p.key);
      if (litTimer.current) clearTimeout(litTimer.current);
      litTimer.current = setTimeout(() => setLit(null), 220);
    }
    if (presses.length) pump();
  };

  const stopTimer = () => {
    if (timer.current) clearInterval(timer.current);
    timer.current = null;
  };
  useEffect(() => stopTimer, []);
  const touch = {
    onStartShouldSetResponder: () => true,
    onMoveShouldSetResponder: () => true,
    onResponderTerminationRequest: () => false,
    onResponderGrant: (e: GestureResponderEvent) => {
      const { locationX: x, locationY: y } = e.nativeEvent;
      glide.current.begin(x, y, Date.now(), size.current.w, size.current.h);
      finger.setValue({ x, y });
      Animated.timing(seen, { toValue: 1, duration: 90, useNativeDriver: true }).start();
      stopTimer();
      timer.current = setInterval(() => take(glide.current.tick(Date.now())), 50);
      if (!used) setUsed(true);
    },
    onResponderMove: (e: GestureResponderEvent) => {
      const { locationX: x, locationY: y } = e.nativeEvent;
      finger.setValue({ x, y });
      take(glide.current.move(x, y, Date.now()));
    },
    onResponderRelease: (e: GestureResponderEvent) => {
      stopTimer();
      take(glide.current.end(e.nativeEvent.locationX, e.nativeEvent.locationY, Date.now()));
      Animated.timing(seen, { toValue: 0, duration: 260, useNativeDriver: true }).start();
    },
    onResponderTerminate: () => {
      stopTimer();
      glide.current.cancel();
      Animated.timing(seen, { toValue: 0, duration: 260, useNativeDriver: true }).start();
    },
  };

  const chevron = (d: Direction, place: object) => (
    <View pointerEvents="none" style={[styles.chevron, place]}>
      <MaterialIcons name={`keyboard-arrow-${d}` as const} size={30} color={lit === d ? C.accent : '#3a3e47'} />
    </View>
  );
  return (
    <View
      {...touch}
      onLayout={(e: LayoutChangeEvent) => { size.current = { w: e.nativeEvent.layout.width, h: e.nativeEvent.layout.height }; }}
      accessible
      accessibilityRole="adjustable"
      accessibilityLabel="Swipe to move on the TV, tap for OK, hold for the menu"
      accessibilityActions={[{ name: 'increment' }, { name: 'decrement' }, { name: 'activate' }]}
      onAccessibilityAction={(e) => take([{ key: e.nativeEvent.actionName === 'increment' ? 'right'
        : e.nativeEvent.actionName === 'decrement' ? 'left' : 'ok', count: 1 }])}
      style={[styles.area, lit === 'ok' || lit === 'menu' ? { borderColor: C.accent } : null, style]}
    >
      {chevron('up', { top: 6, alignSelf: 'center' })}
      {chevron('down', { bottom: 6, alignSelf: 'center' })}
      {chevron('left', { left: 6, top: '50%', marginTop: -15 })}
      {chevron('right', { right: 6, top: '50%', marginTop: -15 })}
      {!used && (
        <View pointerEvents="none" style={styles.hintBox}>
          <Text style={styles.hint}>Swipe to move · tap for OK</Text>
          <Text style={styles.hintSmall}>Hold for the menu</Text>
        </View>
      )}
      <Animated.View
        pointerEvents="none"
        style={[styles.finger, { opacity: seen, transform: [{ translateX: place.x }, { translateY: place.y }] }]}
      />
    </View>
  );
}

const styles = StyleSheet.create({
  area: { flex: 1, borderRadius: 28, backgroundColor: '#17191e', borderWidth: 1, borderColor: '#2a2e36', overflow: 'hidden', justifyContent: 'center' },
  chevron: { position: 'absolute' },
  hintBox: { alignItems: 'center', gap: 4 },
  hint: { color: '#6b7079', fontSize: 15 },
  hintSmall: { color: '#4f545c', fontSize: 13 },
  finger: { position: 'absolute', left: 0, top: 0, width: 52, height: 52, borderRadius: 26, backgroundColor: 'rgba(232,163,61,0.32)', borderWidth: 2, borderColor: 'rgba(232,163,61,0.7)' },
});
