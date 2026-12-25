// The phone as a game controller, sideways: the D-pad (slide, diagonals),
// the console's own buttons, Select and Start, several fingers at once.
// Buttons go to the box as a bit mask over a WebSocket whenever they change
// (see src/web/PadHub.h); Pause opens Resume, Save, Load and Quit.

import { useEffect, useMemo, useRef, useState } from 'react';
import { GestureResponderEvent, Platform, Pressable, StyleSheet, Text, useWindowDimensions, View } from 'react-native';
import { router, useLocalSearchParams } from 'expo-router';
import { StatusBar } from 'expo-status-bar';
import { useKeepAwake } from 'expo-keep-awake';
import * as Haptics from 'expo-haptics';
import * as SecureStore from 'expo-secure-store';

import { CONSOLE_NAMES, padSocketUrl } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { PAD_BIT, padBitsAt, padLayout } from '@/lib/logic.ts';
import { C } from '@/lib/theme.ts';

const TOP = 44;
// A console's buttons, as the box names them (PadHub::buttonsFor): the
// Mega Drive's A B C are RetroArch's Y B A.
const PAD_BUTTONS: Record<string, string[]> = {
  nes: ['a', 'b'], gb: ['a', 'b'], snes: ['a', 'b', 'x', 'y', 'l', 'r'], gba: ['a', 'b', 'l', 'r'], genesis: ['y:A', 'b:B', 'a:C'],
};
type Link = 'connecting' | 'playing' | 'reconnecting' | 'ended' | 'failed';

export default function Pad() {
  useKeepAwake();
  const { id } = useLocalSearchParams<{ id: string }>();
  const box = useBoxes().get(id);
  const { width, height } = useWindowDimensions();

  const [link, setLink] = useState<Link>('connecting');
  const [player, setPlayer] = useState(0);
  const [game, setGame] = useState<{ title: string; system: string }>({ title: '', system: '' });
  const [paused, setPaused] = useState(false);
  const [problem, setProblem] = useState('');
  const [mask, setMask] = useState(0);

  const ws = useRef<WebSocket | null>(null);
  const sentMask = useRef(0);
  const fingers = useRef(new Map<number, number>());   // touch id → bits it holds

  const buttons = PAD_BUTTONS[game.system] ?? PAD_BUTTONS.nes;
  const layout = useMemo(() => padLayout(width, height, buttons, TOP), [width, height, buttons]);

  const send = (msg: object) => {
    if (ws.current?.readyState === WebSocket.OPEN) ws.current.send(JSON.stringify(msg));
  };

  // The connection: join (as the same player again, with our key), and come
  // back by ourselves after a blip (the box keeps our number for 20 s).
  useEffect(() => {
    if (!box) return;
    let alive = true;
    let retry: ReturnType<typeof setTimeout> | undefined;
    const keyName = `pad-key-${box.id}`;
    const open = async () => {
      const key = (await SecureStore.getItemAsync(keyName)) ?? '';
      if (!alive) return;
      const socket = new WebSocket(padSocketUrl(box));
      ws.current = socket;
      socket.onopen = () => {
        socket.send(JSON.stringify({ t: 'join', name: Platform.OS === 'ios' ? 'iPhone' : 'Android phone', key }));
      };
      socket.onmessage = (e) => {
        let m: { t?: string; player?: number; key?: string; system?: string; title?: string; paused?: boolean; error?: string };
        try { m = JSON.parse(String(e.data)); } catch { return; }
        if (m.t === 'joined') {
          setPlayer(m.player ?? 0);
          setGame({ title: m.title ?? '', system: m.system ?? '' });
          setPaused(!!m.paused);
          setLink('playing');
          if (m.key) SecureStore.setItemAsync(keyName, m.key).catch(() => {});
        } else if (m.t === 'state') {
          setPaused(!!m.paused);
        } else if (m.t === 'ended') {
          setLink('ended');
          setTimeout(() => router.back(), 1800);
        } else if (m.t === 'error') {
          setProblem(m.error ?? 'Something went wrong');
          setLink('failed');
        }
      };
      socket.onclose = () => {
        if (!alive) return;
        sentMask.current = 0;
        setLink((l) => (l === 'ended' || l === 'failed' ? l : 'reconnecting'));
        retry = setTimeout(open, 1500);
      };
    };
    open();
    return () => {
      alive = false;
      if (retry) clearTimeout(retry);
      const s = ws.current;
      ws.current = null;
      if (s) {
        if (s.readyState === WebSocket.OPEN) s.send(JSON.stringify({ t: 'leave' }));
        s.close();
      }
    };
  }, [box]);

  // Touches: every finger holds what's under it; the sum goes out when it changes.
  const update = () => {
    let m = 0;
    for (const bits of fingers.current.values()) m |= bits;
    if (m === sentMask.current) return;
    if (m & ~sentMask.current) Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Light).catch(() => {});
    sentMask.current = m;
    setMask(m);
    send({ t: 's', m });
  };
  const onTouch = (e: GestureResponderEvent) => {
    for (const t of e.nativeEvent.changedTouches)
      fingers.current.set(Number(t.identifier), padBitsAt(layout, t.pageX, t.pageY));
    update();
  };
  const onLift = (e: GestureResponderEvent) => {
    for (const t of e.nativeEvent.changedTouches) fingers.current.delete(Number(t.identifier));
    if (e.nativeEvent.touches.length === 0) fingers.current.clear();
    update();
  };

  if (!box) return null;
  const on = (bit: keyof typeof PAD_BIT) => (mask & (1 << PAD_BIT[bit])) !== 0;
  const { dpad } = layout;
  const arm = dpad.r * 0.62;
  const title = [player ? `Player ${player}` : '', game.title || CONSOLE_NAMES[game.system] || ''].filter(Boolean).join(' · ');

  return (
    <View style={styles.page}>
      <StatusBar hidden />
      {/* the controls: one surface that sees every finger */}
      <View style={StyleSheet.absoluteFill} onTouchStart={onTouch} onTouchMove={onTouch} onTouchEnd={onLift} onTouchCancel={onLift}>
        <View pointerEvents="none" style={[styles.dpad, { left: dpad.x - dpad.r, top: dpad.y - dpad.r, width: dpad.r * 2, height: dpad.r * 2, borderRadius: dpad.r }]}>
          <View style={[styles.arm, { left: dpad.r - arm / 2.6, top: dpad.r * 0.14, width: arm / 1.3, height: dpad.r * 1.72 }]} />
          <View style={[styles.arm, { top: dpad.r - arm / 2.6, left: dpad.r * 0.14, height: arm / 1.3, width: dpad.r * 1.72 }]} />
          {(['up', 'down', 'left', 'right'] as const).map((d) => on(d) && (
            <View key={d} style={[styles.dot, {
              left: dpad.r + (d === 'left' ? -arm : d === 'right' ? arm : 0) - 9,
              top: dpad.r + (d === 'up' ? -arm : d === 'down' ? arm : 0) - 9,
            }]} />
          ))}
        </View>
        {layout.keys.map((k) => (
          <View key={k.bit} pointerEvents="none" style={[styles.key, {
            left: k.x - k.r, top: k.y - k.r, width: k.r * 2, height: k.r * 2, borderRadius: k.r,
          }, k.primary && styles.keyPrimary, on(k.bit) && styles.keyOn]}>
            <Text style={[styles.keyText, { fontSize: k.r * 0.75 }, k.primary && { color: C.onAccent }, on(k.bit) && { color: C.bg }]}>{k.label}</Text>
          </View>
        ))}
        {layout.rects.map((r) => (
          <View key={r.bit} pointerEvents="none" style={[styles.rect, { left: r.x, top: r.y, width: r.w, height: r.h }, on(r.bit) && styles.keyOn]}>
            <Text style={[styles.rectText, on(r.bit) && { color: C.bg }]}>{r.label}</Text>
          </View>
        ))}
      </View>

      {/* the top bar's middle: what this is, and Pause (the corners stay L and R) */}
      <View style={styles.bar} pointerEvents="box-none">
        <Pressable hitSlop={10} onPress={() => router.back()} accessibilityLabel="Leave (the game keeps running)">
          <Text style={styles.leave}>‹ Remote</Text>
        </Pressable>
        <Text style={styles.title} numberOfLines={1}>{title}</Text>
        <Pressable style={styles.pause} onPress={() => { send({ t: 'menu' }); setPaused(true); }} accessibilityLabel="Pause">
          <Text style={styles.pauseText}>Pause</Text>
        </Pressable>
      </View>

      {link !== 'playing' && (
        <View style={styles.cover}>
          <Text style={styles.coverText}>
            {link === 'connecting' ? 'Connecting…'
              : link === 'reconnecting' ? 'Reconnecting…'
              : link === 'ended' ? 'The game ended'
              : problem}
          </Text>
          {link === 'failed' && (
            <Pressable style={styles.menuItem} onPress={() => router.back()}><Text style={styles.menuText}>Back to the remote</Text></Pressable>
          )}
        </View>
      )}

      {link === 'playing' && paused && (
        <View style={styles.cover}>
          <Text style={styles.coverTitle}>Paused</Text>
          <View style={styles.menu}>
            <Pressable style={[styles.menuItem, styles.menuMain]} onPress={() => { send({ t: 'resume' }); setPaused(false); }}>
              <Text style={[styles.menuText, { color: C.onAccent }]}>Resume</Text>
            </Pressable>
            <Pressable style={styles.menuItem} onPress={() => { send({ t: 'save' }); send({ t: 'resume' }); setPaused(false); }}>
              <Text style={styles.menuText}>Save and go on</Text>
            </Pressable>
            <Pressable style={styles.menuItem} onPress={() => { send({ t: 'load' }); send({ t: 'resume' }); setPaused(false); }}>
              <Text style={styles.menuText}>Load the save</Text>
            </Pressable>
            <Pressable style={styles.menuItem} onPress={() => send({ t: 'exit' })}>
              <Text style={[styles.menuText, { color: C.warn }]}>Quit the game</Text>
            </Pressable>
          </View>
        </View>
      )}
    </View>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg },
  dpad: { position: 'absolute', backgroundColor: C.surface },
  arm: { position: 'absolute', backgroundColor: C.surfaceHi, borderRadius: 10 },
  dot: { position: 'absolute', width: 18, height: 18, borderRadius: 9, backgroundColor: C.accent },
  key: { position: 'absolute', backgroundColor: C.surfaceHi, alignItems: 'center', justifyContent: 'center' },
  keyPrimary: { backgroundColor: C.accent },
  keyOn: { backgroundColor: C.text, transform: [{ scale: 0.94 }] },
  keyText: { color: C.text, fontWeight: '700' },
  rect: { position: 'absolute', backgroundColor: C.surfaceHi, borderRadius: 12, alignItems: 'center', justifyContent: 'center' },
  rectText: { color: C.text, fontSize: 14, fontWeight: '600' },
  bar: {
    position: 'absolute', top: 0, height: TOP, left: '24%', right: '24%',
    flexDirection: 'row', alignItems: 'center', gap: 12,
  },
  leave: { color: C.dim, fontSize: 14 },
  title: { flex: 1, color: C.dim, fontSize: 13, textAlign: 'center' },
  pause: { backgroundColor: C.surfaceHi, borderRadius: 14, paddingHorizontal: 12, paddingVertical: 6 },
  pauseText: { color: C.text, fontSize: 13, fontWeight: '600' },
  cover: { position: 'absolute', top: 0, left: 0, right: 0, bottom: 0, backgroundColor: 'rgba(11,13,15,0.92)', alignItems: 'center', justifyContent: 'center', gap: 14 },
  coverText: { color: C.text, fontSize: 18, fontWeight: '600', textAlign: 'center', paddingHorizontal: 30 },
  coverTitle: { color: C.text, fontSize: 22, fontWeight: '700' },
  menu: { flexDirection: 'row', flexWrap: 'wrap', gap: 10, justifyContent: 'center', paddingHorizontal: 30 },
  menuItem: { backgroundColor: C.surface, borderRadius: 14, paddingHorizontal: 20, paddingVertical: 13 },
  menuMain: { backgroundColor: C.accent },
  menuText: { color: C.text, fontSize: 16, fontWeight: '600' },
});
