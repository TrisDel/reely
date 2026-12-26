// Voice control: hold the microphone button, speak, let go. The box does the
// understanding; the phone is only the microphone.

import { useCallback, useEffect, useRef, useState } from 'react';
import { Alert, Linking, Platform, Pressable, StyleSheet, Text, View } from 'react-native';
import { MaterialIcons } from '@expo/vector-icons';
import { getRecordingPermissionsAsync, requestRecordingPermissionsAsync, setAudioModeAsync, useAudioStream } from 'expo-audio';

import { api, Box, VoiceAnswer, VoiceStatus } from '@/lib/api.ts';
import { tick } from '@/lib/hooks.ts';
import { loudness, Speaking } from '@/lib/speaking.ts';
import { C } from '@/lib/theme.ts';

type Shown =
  | { kind: 'listening' } | { kind: 'thinking' } | { kind: 'help' }
  | { kind: 'answer'; answer: VoiceAnswer } | { kind: 'trouble'; text: string };

const BARS = 9;
const TAP_MS = 350;              // shorter than this is a tap, not speaking
const TAIL_MS = 250;             // the last word is still on its way when they let go
const LONGEST_MS = 15000;

/** Whether the box has voice control; null: not known, or a box without it. */
export function useVoiceStatus(box: Box | undefined, active: boolean) {
  const [status, setStatus] = useState<VoiceStatus | null>(null);
  const state = status?.state;
  useEffect(() => {
    if (!box || !active) return;
    let alive = true;
    const look = () => api.voice(box).then((s) => { if (alive) setStatus(s); })
      .catch((e) => { if (alive && e?.status > 0) setStatus(null); });
    look();
    const timer = state === 'installing' ? setInterval(look, 1500) : null;
    return () => { alive = false; if (timer) clearInterval(timer); };
  }, [box, active, state]);
  return [status, setStatus] as const;
}

export function useVoice(box: Box | undefined, active: boolean) {
  const [status, setStatus] = useVoiceStatus(box, active);
  const [shown, setShown] = useState<Shown | null>(null);
  const [levels, setLevels] = useState<number[]>(() => Array(BARS).fill(0));
  const speaking = useRef<Speaking | null>(null);
  const held = useRef(false);
  const since = useRef(0);
  const spoke = useRef(0);
  const spokeJustNow = useCallback(() => Date.now() - spoke.current < 15000, []);
  const hide = useRef<ReturnType<typeof setTimeout> | null>(null);
  const longest = useRef<ReturnType<typeof setTimeout> | null>(null);

  const { stream } = useAudioStream({
    sampleRate: 16000, channels: 1, encoding: 'int16',
    onBuffer: (piece) => {
      if (!speaking.current) return;
      speaking.current.add(piece);
      const level = loudness(piece);
      setLevels((l) => [...l.slice(1), level]);
    },
  });

  const show = useCallback((what: Shown | null, ms = 0) => {
    if (hide.current) clearTimeout(hide.current);
    hide.current = ms > 0 ? setTimeout(() => setShown(null), ms) : null;
    setShown(what);
  }, []);

  const quiet = useCallback(() => {
    if (longest.current) clearTimeout(longest.current);
    try { stream?.stop(); } catch { /* it had stopped already */ }
    if (Platform.OS === 'ios') setAudioModeAsync({ allowsRecording: false }).catch(() => {});
  }, [stream]);

  // Another screen, or the app to the background: stop listening.
  useEffect(() => {
    if (active) return;
    held.current = false;
    if (!speaking.current) return;
    speaking.current.cancel().catch(() => {});
    speaking.current = null;
    quiet();
    show(null);
  }, [active, quiet, show]);
  useEffect(() => () => { if (hide.current) clearTimeout(hide.current); }, []);

  const switchOn = () => {
    if (!box) return;
    Alert.alert('Switch on voice control?',
      `${box.name} will download the speech software once, about 50 MB. After that it understands you by itself: what you say isn’t kept, and it doesn’t go to the internet.`, [
        { text: 'Not now', style: 'cancel' },
        {
          text: 'Switch on', onPress: () => {
            api.setVoice(box, true).then(setStatus).catch((e) => show({ kind: 'trouble', text: e.message }, 5000));
          },
        },
      ]);
  };

  const finish = useCallback(async () => {
    held.current = false;
    const now = speaking.current;
    if (!now) return;
    const tapped = Date.now() - since.current < TAP_MS;
    if (!tapped) await new Promise((r) => setTimeout(r, TAIL_MS));
    if (speaking.current !== now) return;
    speaking.current = null;
    quiet();
    if (tapped) {
      show({ kind: 'help' }, 12000);
      now.cancel().catch(() => {});
      return;
    }
    spoke.current = Date.now();
    show({ kind: 'thinking' });
    try {
      const answer = await now.finish();
      if (speaking.current) return;                       // already speaking again
      if (!answer) { show({ kind: 'trouble', text: 'The microphone gave no sound. Is another app using it?' }, 5000); return; }
      tick(answer.ok);
      show({ kind: 'answer', answer }, answer.ok ? 3500 : 6000);
    } catch (e) {
      if (!speaking.current) show({ kind: 'trouble', text: e instanceof Error ? e.message : String(e) }, 5000);
    }
  }, [quiet, show]);

  const press = async () => {
    if (!box || speaking.current) return;
    if (status?.state === 'installing') {
      show({ kind: 'trouble', text: `The box is still getting the speech software (${status.percent}%).` }, 3000);
      return;
    }
    if (status?.state !== 'on') { switchOn(); return; }
    held.current = true;
    try {
      if (!(await getRecordingPermissionsAsync()).granted) {
        // The question takes the finger off the button: start with the next press.
        held.current = false;
        const now = await requestRecordingPermissionsAsync();
        if (now.granted) show({ kind: 'help' }, 12000);
        else if (!now.canAskAgain) {
          Alert.alert('The microphone is switched off for reely', 'You can allow it in the phone’s settings for this app.', [
            { text: 'Not now', style: 'cancel' }, { text: 'Open settings', onPress: () => { Linking.openSettings().catch(() => {}); } },
          ]);
        }
        return;
      }
      if (Platform.OS === 'ios') await setAudioModeAsync({ allowsRecording: true, playsInSilentMode: true });
      if (!held.current) { show({ kind: 'help' }, 12000); return; }       // let go already
      since.current = Date.now();
      speaking.current = new Speaking({
        start: async (rate) => (await api.voiceStart(box, rate)).id,
        sound: (id, sound) => api.voiceSound(box, id, sound),
        stop: (id) => api.voiceStop(box, id),
        drop: (id) => api.voiceDrop(box, id),
      });
      setLevels(Array(BARS).fill(0));
      await stream.start();
      tick(true);
      if (!speaking.current) return;
      show({ kind: 'listening' });
      longest.current = setTimeout(finish, LONGEST_MS);
    } catch (e) {
      speaking.current?.cancel().catch(() => {});
      speaking.current = null;
      quiet();
      show({ kind: 'trouble', text: e instanceof Error ? e.message : String(e) }, 5000);
    }
  };

  return { status, shown, levels, press, release: finish, spokeJustNow, close: () => show(null) };
}

type VoiceHook = ReturnType<typeof useVoice>;

export function MicButton({ voice }: { voice: VoiceHook }) {
  const { status, shown, press, release } = voice;
  if (!status) return null;
  const on = status.state === 'on', busy = shown?.kind === 'listening';
  return (
    <Pressable
      onPressIn={press} onPressOut={release}
      // The finger may wander while speaking.
      pressRetentionOffset={400} hitSlop={6}
      style={[styles.mic, !on && styles.micOff, busy && styles.micBusy]}
      accessibilityLabel={on ? 'Hold to speak' : 'Switch on voice control'}
    >
      <MaterialIcons name="mic" size={24} color={on ? C.onAccent : C.dim} />
    </Pressable>
  );
}

const SAYINGS = [
  'Play Blade Runner', 'Play the next episode of Breaking Bad', 'Search for dinosaurs', 'Search YouTube for night trains',
  'Pause', 'Back ten seconds', 'Volume up', 'Open YouTube', 'Go to standby', 'Sleep timer one hour',
];

export function VoiceCard({ voice, boxName, onHandsFree }: { voice: VoiceHook; boxName: string; onHandsFree?: () => void }) {
  const { shown, levels, close } = voice;
  if (!shown) return null;
  const answer = shown.kind === 'answer' ? shown.answer : null;
  return (
    <View style={styles.over} pointerEvents="box-none">
      <Pressable style={styles.card} onPress={close} disabled={shown.kind === 'listening'}>
        {(shown.kind === 'listening' || shown.kind === 'thinking') && (
          <>
            <Text style={styles.title}>{shown.kind === 'listening' ? 'Listening…' : 'One moment…'}</Text>
            <View style={styles.bars}>
              {levels.map((l, i) => (
                <View key={i} style={[styles.bar, { height: 8 + 44 * (shown.kind === 'listening' ? l : 0) }]} />
              ))}
            </View>
            <Text style={styles.small}>{shown.kind === 'listening' ? 'Let go when you’re done' : ' '}</Text>
          </>
        )}
        {answer?.ok && (
          <>
            <Text style={styles.small}>On {boxName}</Text>
            <Text style={styles.title}>{answer.did}</Text>
            <Text style={styles.small}>I heard: “{answer.heard}”</Text>
          </>
        )}
        {answer && !answer.ok && (
          <>
            {answer.heard ? <Text style={styles.title}>I heard: “{answer.heard}”</Text> : null}
            <Text style={answer.heard ? styles.small : styles.title}>{answer.did}</Text>
          </>
        )}
        {shown.kind === 'trouble' && <Text style={styles.text}>{shown.text}</Text>}
        {shown.kind === 'help' && (
          <>
            <Text style={styles.title}>Hold the button while you speak</Text>
            <Text style={styles.small}>In English, for example:</Text>
            <View style={styles.sayings}>
              {SAYINGS.map((s) => <Text key={s} style={styles.saying}>{s}</Text>)}
            </View>
            {onHandsFree && (
              <Pressable onPress={() => { close(); onHandsFree(); }} hitSlop={8} style={{ marginTop: 10 }}>
                <Text style={{ color: C.accent, fontSize: 16, fontWeight: '600' }}>Try it hands-free</Text>
              </Pressable>
            )}
          </>
        )}
      </Pressable>
    </View>
  );
}

const styles = StyleSheet.create({
  mic: { width: 48, height: 44, borderRadius: 22, backgroundColor: C.accent, alignItems: 'center', justifyContent: 'center' },
  micOff: { backgroundColor: C.surface },
  micBusy: { transform: [{ scale: 1.2 }] },
  over: { position: 'absolute', left: 0, right: 0, bottom: 150, alignItems: 'center' },
  card: {
    width: '100%', backgroundColor: C.surfaceHi, borderRadius: 24, padding: 22, alignItems: 'center', gap: 8,
    borderWidth: 1, borderColor: '#3a3f49', elevation: 12,
  },
  title: { color: C.text, fontSize: 21, fontWeight: '700', textAlign: 'center' },
  text: { color: C.text, fontSize: 16, textAlign: 'center' },
  small: { color: C.dim, fontSize: 14, textAlign: 'center' },
  bars: { flexDirection: 'row', alignItems: 'center', gap: 7, height: 56 },
  bar: { width: 7, borderRadius: 4, backgroundColor: C.accent },
  sayings: { flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'center', gap: 8, marginTop: 6 },
  saying: { color: C.text, fontSize: 14, backgroundColor: C.surface, borderRadius: 14, paddingHorizontal: 12, paddingVertical: 7, overflow: 'hidden' },
});
