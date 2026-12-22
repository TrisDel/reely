// The remote's round pad: tap an arrow or OK, or swipe anywhere on it (a
// longer swipe moves further); hold the middle for the TV's long press.

import { useMemo, useRef, useState } from 'react';
import { PanResponder, StyleSheet, Text, View } from 'react-native';
import { MaterialIcons } from '@expo/vector-icons';

import { Direction, swipe, tapZone } from '@/lib/logic.ts';
import { C } from '@/lib/theme.ts';

type Props = {
  size: number;
  onKey: (key: Direction | 'ok' | 'menu', count?: number) => void;
};

const HOLD_MS = 500;

export function Pad({ size, onKey }: Props) {
  const [lit, setLit] = useState<Direction | 'ok' | null>(null);
  const hold = useRef<ReturnType<typeof setTimeout> | null>(null);
  const held = useRef(false);
  const onKeyRef = useRef(onKey);

  onKeyRef.current = onKey;

  const flash = (zone: Direction | 'ok') => {
    setLit(zone);
    setTimeout(() => setLit((z) => (z === zone ? null : z)), 140);
  };

  const responder = useMemo(() => PanResponder.create({
    onStartShouldSetPanResponder: () => true,
    onMoveShouldSetPanResponder: () => true,
    onPanResponderGrant: (e) => {
      held.current = false;
      const { locationX, locationY } = e.nativeEvent;
      if (tapZone(locationX, locationY, size) === 'ok') {
        hold.current = setTimeout(() => {
          held.current = true;
          flash('ok');
          onKeyRef.current('menu');
        }, HOLD_MS);
      }
    },
    onPanResponderMove: (_e, g) => {
      if (hold.current && Math.max(Math.abs(g.dx), Math.abs(g.dy)) > 12) {
        clearTimeout(hold.current);
        hold.current = null;
      }
    },
    onPanResponderRelease: (e, g) => {
      if (hold.current) clearTimeout(hold.current);
      hold.current = null;
      if (held.current) return;
      const s = swipe(g.dx, g.dy);
      if (s) {
        flash(s.direction);
        onKeyRef.current(s.direction, s.steps);
        return;
      }
      const zone = tapZone(e.nativeEvent.locationX, e.nativeEvent.locationY, size);
      flash(zone);
      onKeyRef.current(zone);
    },
    onPanResponderTerminate: () => {
      if (hold.current) clearTimeout(hold.current);
      hold.current = null;
    },
  }), [size]);

  // The arrows (like OK) take no touches themselves: a touch must land on
  // the pad, whose position tells the zone. On an arrow, Android gave the
  // position inside the arrow, so the right arrow read as "left".
  const arrow = (dir: Direction, style: object) => (
    <View pointerEvents="none" style={[styles.arrow, style]}>
      <MaterialIcons
        name={`keyboard-arrow-${dir}` as const}
        size={size * 0.15}
        color={lit === dir ? C.accent : C.dim}
      />
    </View>
  );
  const okSize = size * 0.38;

  return (
    <View
      {...responder.panHandlers}
      accessibilityRole="adjustable"
      accessibilityLabel="Remote pad: tap an arrow or OK, or swipe"
      style={[styles.pad, { width: size, height: size, borderRadius: size / 2 }]}
    >
      {arrow('up', { top: size * 0.05, left: size / 2 - size * 0.075 })}
      {arrow('down', { bottom: size * 0.05, left: size / 2 - size * 0.075 })}
      {arrow('left', { left: size * 0.05, top: size / 2 - size * 0.075 })}
      {arrow('right', { right: size * 0.05, top: size / 2 - size * 0.075 })}
      <View
        pointerEvents="none"
        style={[styles.ok, {
          width: okSize, height: okSize, borderRadius: okSize / 2,
          left: (size - okSize) / 2, top: (size - okSize) / 2,
          backgroundColor: lit === 'ok' ? C.accent : C.surfaceHi,
        }]}
      >
        <Text style={[styles.okText, lit === 'ok' && { color: C.onAccent }]}>OK</Text>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  pad: { backgroundColor: C.surface, alignSelf: 'center' },
  arrow: { position: 'absolute' },
  ok: { position: 'absolute', alignItems: 'center', justifyContent: 'center' },
  okText: { color: C.text, fontSize: 20, fontWeight: '600' },
});
