// Trying hands-free: the phone lies on the table and is the microphone. Say
// the name from the couch, then what you want. At the end: how often it went
// right, to know whether a microphone for the living room is worth buying.

import { useCallback, useEffect, useRef, useState } from 'react';
import { Linking, Platform, Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';
import { router, useFocusEffect, useLocalSearchParams } from 'expo-router';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';
import { getRecordingPermissionsAsync, requestRecordingPermissionsAsync, setAudioModeAsync, useAudioStream } from 'expo-audio';
import { getBatteryLevelAsync } from 'expo-battery';
import { useKeepAwake } from 'expo-keep-awake';

import { api, Box, RoomState } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { tick } from '@/lib/hooks.ts';
import { RoomSound, verdict } from '@/lib/speaking.ts';
import { C } from '@/lib/theme.ts';

type Result = { woke: number; missed: number; wrong: number; seconds: number; battery: number | null; load: number };

const times = (n: number) => (n === 1 ? '1 time' : `${n} times`);
const battery = () => getBatteryLevelAsync().then((l) => (l >= 0 ? l : null)).catch(() => null);

function length(seconds: number) {
  const m = Math.round(seconds / 60);
  return m < 1 ? 'less than a minute' : m === 1 ? '1 minute' : `${m} minutes`;
}

function Button({ text, onPress, strong, disabled }: { text: string; onPress: () => void; strong?: boolean; disabled?: boolean }) {
  return (
    <Pressable onPress={onPress} disabled={disabled}
               style={({ pressed }) => [styles.button, strong && { backgroundColor: C.accent }, (pressed || disabled) && { opacity: 0.55 }]}>
      <Text style={[styles.buttonText, strong && { color: C.onAccent }]}>{text}</Text>
    </Pressable>
  );
}

export default function Hands() {
  const { id } = useLocalSearchParams<{ id: string }>();
  const { boxes } = useBoxes();
  const box = boxes.find((b) => b.id === id);
  const [page, setPage] = useState<'start' | 'listening' | 'result'>('start');
  const [result, setResult] = useState<Result | null>(null);
  const [trouble, setTrouble] = useState('');
  const [name, setName] = useState('Okay Nabu');
  const { top, bottom } = useSafeAreaInsets();
  useEffect(() => {
    if (box) api.voice(box).then((s) => { if (s.name) setName(s.name); }).catch(() => {});
  }, [box]);
  if (!box) return null;

  const start = async () => {
    setTrouble('');
    let may = await getRecordingPermissionsAsync();
    if (!may.granted) may = await requestRecordingPermissionsAsync();
    if (may.granted) setPage('listening');
    else setTrouble('reely needs the microphone for this. You can allow it in the phone’s settings for this app.');
  };

  if (page === 'listening') {
    return <Listening box={box} name={name} onDone={(r, error) => { setResult(r); setTrouble(error); setPage('result'); }} />;
  }
  return (
    <View style={[styles.page, { paddingTop: top + 8, paddingBottom: bottom + 20 }]}>
      <Pressable onPress={() => router.back()} hitSlop={12} style={styles.close} accessibilityLabel="Close">
        <MaterialIcons name="close" size={26} color={C.dim} />
      </Pressable>
      <ScrollView contentContainerStyle={{ paddingBottom: 20 }}>
        {page === 'start' ? (
          <>
            <Text style={styles.title}>Try hands-free</Text>
            <View style={{ alignItems: 'center', marginVertical: 18 }}>
              <MaterialIcons name="mic" size={84} color={C.accent} />
            </View>
            <Text style={styles.head}>Your phone is the microphone</Text>
            <Text style={styles.text}>Put it on the table, near where you sit. Play a film as loud as you normally do, and talk to it from the couch.</Text>
            <Text style={styles.text}>Start with “{name}”, for example:{'\n'}<Text style={{ fontWeight: '700' }}>“{name}… pause”</Text></Text>
            <Text style={[styles.text, { color: C.dim }]}>“{name}” is a ready-made name that is only for this test.</Text>
            <Text style={[styles.text, { color: C.dim }]}>The phone uses more battery while it listens. It stops when you leave this page.</Text>
          </>
        ) : result && (
          <>
            <Text style={styles.title}>How it went</Text>
            <Text style={[styles.text, { color: C.dim }]}>It listened for {length(result.seconds)}.</Text>
            <Row label="It heard you" value={times(Math.max(0, result.woke - result.wrong))} color={C.ok} />
            <Row label="It missed you" value={times(result.missed)} color={result.missed ? C.warn : C.text} />
            <Row label="It reacted to the film" value={times(result.wrong)} color={result.wrong ? C.warn : C.text} />
            {result.battery !== null && <Row label="Battery used" value={`${result.battery}%`} />}
            {result.load > 0 && <Row label="How busy it made the box" value={`${Math.max(1, Math.round(result.load * 100))}%`} color={result.load > 0.7 ? C.warn : C.text} />}
            <Text style={[styles.text, { marginTop: 16 }]}>{verdict(result, name)}</Text>
          </>
        )}
        {trouble !== '' && <Text style={[styles.text, { color: C.warn }]}>{trouble}</Text>}
        {trouble.includes('settings') && <Button text="Open settings" onPress={() => { Linking.openSettings().catch(() => {}); }} />}
      </ScrollView>
      <Button strong text={page === 'start' ? 'Start listening' : 'Try again'} onPress={start} />
    </View>
  );
}

function Row({ label, value, color = C.text }: { label: string; value: string; color?: string }) {
  return (
    <View style={styles.row}>
      <Text style={styles.rowText}>{label}</Text>
      <Text style={[styles.rowText, { fontWeight: '700', color }]}>{value}</Text>
    </View>
  );
}

function Listening({ box, name, onDone }: { box: Box; name: string; onDone: (r: Result, error: string) => void }) {
  useKeepAwake();
  const { bottom } = useSafeAreaInsets();
  const [state, setState] = useState<RoomState>({ on: true });
  const [missed, setMissed] = useState(0);
  const [wrong, setWrong] = useState(0);
  const latest = useRef({ state, missed, wrong });
  useEffect(() => { latest.current = { state, missed, wrong }; }, [state, missed, wrong]);
  const sound = useRef<RoomSound | null>(null);
  const began = useRef({ at: 0, battery: null as number | null });
  const loads = useRef(0);
  const { stream } = useAudioStream({
    sampleRate: 16000, channels: 1, encoding: 'int16', onBuffer: (piece) => { sound.current?.add(piece); },
  });

  const done = useCallback(async (error = '') => {
    const was = sound.current;
    if (!was) return;
    sound.current = null;
    try { stream?.stop(); } catch { /* it had stopped already */ }
    if (Platform.OS === 'ios') setAudioModeAsync({ allowsRecording: false }).catch(() => {});
    was.stop().catch(() => {});
    const { state: s, missed: m, wrong: w } = latest.current;
    const now = await battery(), before = began.current.battery;
    onDone({
      woke: s.woke ?? 0, missed: m, wrong: w, seconds: (Date.now() - began.current.at) / 1000, load: loads.current,
      battery: now !== null && before !== null ? Math.max(0, Math.round((before - now) * 100)) : null,
    }, error);
  }, [onDone, stream]);
  const finish = useRef(done);
  useEffect(() => { finish.current = done; }, [done]);

  useEffect(() => {
    let alive = true;
    began.current.at = Date.now();
    battery().then((b) => { began.current.battery = b; });
    sound.current = new RoomSound({
      start: async (rate) => (await api.voiceRoom(box, rate)).id,
      sound: (n, s) => api.voiceSound(box, n, s),
      drop: (n) => api.voiceDrop(box, n),
    }, (s) => {
      if (!alive) return;
      loads.current = Math.max(loads.current, s.load ?? 0);
      if (s.on) {
        if ((s.woke ?? 0) > (latest.current.state.woke ?? 0)) tick(true);
        latest.current.state = s;
        setState(s);
      } else {
        // What was counted so far stays.
        finish.current(s.error || 'The box stopped listening.');
      }
    });
    (async () => {
      try {
        if (Platform.OS === 'ios') await setAudioModeAsync({ allowsRecording: true, playsInSilentMode: true });
        await stream?.start();
      } catch (e) {
        finish.current(e instanceof Error ? e.message : String(e));
      }
    })();
    return () => {
      alive = false;
      const was = sound.current;
      sound.current = null;
      if (!was) return;
      try { stream?.stop(); } catch { /* it had stopped already */ }
      was.stop().catch(() => {});
    };
  }, [box, stream]);
  // Another screen: it stops.
  useFocusEffect(useCallback(() => () => { finish.current(); }, []));

  const woke = state.woke ?? 0;
  return (
    <View style={[styles.page, { backgroundColor: '#000', paddingBottom: bottom + 20 }]}>
      <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center' }}>
        <View style={[styles.circle, state.awake && { backgroundColor: C.accent }]}>
          <MaterialIcons name="mic" size={70} color={state.awake ? C.onAccent : C.accent} />
        </View>
        <Text style={[styles.head, { marginTop: 28 }]}>{state.awake ? 'Yes?' : `Say “${name}”`}</Text>
        <Text style={[styles.text, { color: C.dim, textAlign: 'center' }]}>
          Heard you {times(Math.max(0, woke - wrong))}{state.did ? `\n${state.did}` : ''}
        </Text>
      </View>
      <Button text={missed ? `It didn’t hear me (${missed})` : 'It didn’t hear me'} onPress={() => { tick(); setMissed(missed + 1); }} />
      <Button text={wrong ? `I didn’t say anything (${wrong})` : 'I didn’t say anything'} disabled={wrong >= woke}
              onPress={() => { tick(); setWrong(wrong + 1); }} />
      <Button strong text="Stop and show the result" onPress={() => { done(); }} />
    </View>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingHorizontal: 22 },
  close: { alignSelf: 'flex-end', padding: 4 },
  title: { color: C.text, fontSize: 26, fontWeight: '700', marginBottom: 8 },
  head: { color: C.text, fontSize: 24, fontWeight: '700', textAlign: 'center', marginBottom: 14 },
  text: { color: C.text, fontSize: 17, lineHeight: 25, marginBottom: 14 },
  circle: { width: 150, height: 150, borderRadius: 75, backgroundColor: '#e8a33d22', alignItems: 'center', justifyContent: 'center' },
  button: { height: 56, borderRadius: 28, backgroundColor: C.surfaceHi, alignItems: 'center', justifyContent: 'center', marginTop: 12 },
  buttonText: { color: C.text, fontSize: 17, fontWeight: '600' },
  row: { flexDirection: 'row', justifyContent: 'space-between', backgroundColor: C.surface, borderRadius: 16, padding: 17, marginBottom: 10 },
  rowText: { color: C.text, fontSize: 17 },
});
