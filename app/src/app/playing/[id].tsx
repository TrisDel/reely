// Now playing: the picture, the title, a progress bar to drag, play and
// pause, -10 and +30 seconds, the audio and subtitle tracks, and Stop.

import { useEffect, useState } from 'react';
import { ActivityIndicator, Alert, Linking, Modal, Pressable, ScrollView, StyleSheet, Text, useWindowDimensions, View } from 'react-native';
import Slider from '@react-native-community/slider';
import { router, useLocalSearchParams } from 'expo-router';
import { SafeAreaView } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { Artwork } from '@/components/ui.tsx';
import { api, ReelyError, Track } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { tick, useRemoteState } from '@/lib/hooks.ts';
import { clock, trackLine } from '@/lib/logic.ts';
import { C } from '@/lib/theme.ts';

type Picker = 'audio' | 'subtitles' | null;

export default function NowPlaying() {
  const { id } = useLocalSearchParams<{ id: string }>();
  const box = useBoxes().get(id);
  const { state, refresh } = useRemoteState(box, true);
  const { width } = useWindowDimensions();
  const [dragging, setDragging] = useState<number | null>(null);
  const [picker, setPicker] = useState<Picker>(null);
  const [moving, setMoving] = useState(false);
  const [everPlayed, setEverPlayed] = useState(false);
  const playing = state?.playing ?? null;

  if (playing && !everPlayed) setEverPlayed(true);   // (during render: no extra pass)
  // Stopped (here or on the TV): back to the remote.
  useEffect(() => { if (everPlayed && state && !playing && router.canGoBack()) router.back(); }, [everPlayed, state, playing]);

  if (!box) return null;
  const act = (a: Parameters<typeof api.player>[1]) => {
    tick();
    api.player(box, a).then(refresh).catch(() => refresh());
  };

  // The TV stops, and it goes on here at the same second.
  const continueHere = () => {
    tick();
    setMoving(true);
    api.watchHere(box, { takeOver: true })
      .then((url) => Linking.openURL(url))
      .catch((e) => Alert.alert("Couldn't move it here", e instanceof ReelyError ? e.message : String(e)))
      .finally(() => setMoving(false));
  };

  const art = Math.min(width - 96, 300);
  const duration = playing?.duration || 0;
  const position = dragging ?? playing?.position ?? 0;
  const tracks: Track[] = picker === 'audio' ? playing?.audio ?? [] : playing?.subtitles ?? [];
  const chosen = (list: Track[] | undefined) => list?.find((t) => t.selected);

  return (
    <SafeAreaView style={styles.page}>
      <Pressable onPress={() => router.back()} hitSlop={14} style={styles.grabber} accessibilityLabel="Close">
        <MaterialIcons name="keyboard-arrow-down" size={30} color={C.dim} />
      </Pressable>
      {!playing ? (
        <Text style={styles.nothing}>{state ? 'Nothing is playing.' : 'Connecting…'}</Text>
      ) : (
        <View style={styles.body}>
          <View style={{ alignItems: 'center' }}>
            <Artwork box={box} artKey={playing.artwork} size={art} radius={18} />
          </View>
          <Text style={styles.title} numberOfLines={2}>{playing.title || 'Playing'}</Text>
          <Text style={styles.sub}>{box.name}</Text>

          <Slider
            style={styles.slider}
            minimumValue={0}
            maximumValue={Math.max(duration, 1)}
            value={position}
            disabled={!duration}
            minimumTrackTintColor={C.accent}
            maximumTrackTintColor="#2a2d33"
            thumbTintColor={C.text}
            onValueChange={(v) => setDragging(v)}
            onSlidingComplete={(v) => {
              setDragging(null);
              act({ action: 'seek', position: Math.round(v) });
            }}
          />
          <View style={styles.times}>
            <Text style={styles.time}>{clock(position)}</Text>
            <Text style={styles.time}>−{clock(Math.max(0, duration - position))}</Text>
          </View>

          <View style={styles.controls}>
            <Pressable hitSlop={10} onPress={() => act({ action: 'seek', delta: -10 })} accessibilityLabel="Back 10 seconds">
              <MaterialIcons name="replay-10" size={40} color={C.text} />
            </Pressable>
            <Pressable
              hitSlop={10} style={styles.playBtn}
              onPress={() => act({ action: playing.paused ? 'play' : 'pause' })}
              accessibilityLabel={playing.paused ? 'Play' : 'Pause'}
            >
              <MaterialIcons name={playing.paused ? 'play-arrow' : 'pause'} size={46} color={C.onAccent} />
            </Pressable>
            <Pressable hitSlop={10} onPress={() => act({ action: 'seek', delta: 30 })} accessibilityLabel="Forward 30 seconds">
              <MaterialIcons name="forward-30" size={40} color={C.text} />
            </Pressable>
          </View>

          <View style={styles.extras}>
            <Extra icon="audiotrack" label={chosen(playing.audio)?.label ?? 'Audio'} onPress={() => setPicker('audio')}
              disabled={playing.audio.length < 2} />
            <Extra icon="subtitles" label={chosen(playing.subtitles)?.label ?? 'Subtitles off'} onPress={() => setPicker('subtitles')}
              disabled={playing.subtitles.length === 0} />
            <Extra icon="stop" label="Stop" onPress={() => { act({ action: 'stop' }); }} />
          </View>
          {playing.canWatch && (
            <Pressable style={({ pressed }) => [styles.here, pressed && { backgroundColor: C.surfaceHi }]} disabled={moving}
                       onPress={continueHere} accessibilityRole="button">
              {moving ? <ActivityIndicator color={C.dim} /> : <MaterialIcons name="smartphone" size={20} color={C.text} />}
              <Text style={styles.hereText}>Continue on this phone</Text>
            </Pressable>
          )}
        </View>
      )}

      <Modal visible={picker !== null} transparent animationType="slide" onRequestClose={() => setPicker(null)}>
        <Pressable style={styles.scrim} onPress={() => setPicker(null)} />
        <View style={styles.sheet}>
          <Text style={styles.sheetTitle}>{picker === 'audio' ? 'Audio' : 'Subtitles'}</Text>
          <ScrollView style={{ maxHeight: 360 }}>
            {picker === 'subtitles' && (
              <TrackRow label="Off" selected={!chosen(playing?.subtitles)}
                onPress={() => { act({ action: 'subtitles', id: 0 }); setPicker(null); }} />
            )}
            {tracks.map((t) => (
              <TrackRow key={t.id} label={trackLine(t)} selected={t.selected}
                onPress={() => { act({ action: picker!, id: t.id }); setPicker(null); }} />
            ))}
          </ScrollView>
        </View>
      </Modal>
    </SafeAreaView>
  );
}

function Extra(props: { icon: 'audiotrack' | 'subtitles' | 'stop'; label: string; onPress: () => void; disabled?: boolean }) {
  return (
    <Pressable onPress={props.disabled ? undefined : props.onPress} style={styles.extra} accessibilityRole="button" accessibilityLabel={props.label}>
      <MaterialIcons name={props.icon} size={22} color={props.disabled ? '#5d6168' : C.dim} />
      <Text style={[styles.extraText, props.disabled && { color: '#5d6168' }]} numberOfLines={1}>{props.label}</Text>
    </Pressable>
  );
}

function TrackRow({ label, selected, onPress }: { label: string; selected: boolean; onPress: () => void }) {
  return (
    <Pressable onPress={onPress} style={({ pressed }) => [styles.track, pressed && { backgroundColor: C.surfaceHi }]}>
      <Text style={[styles.trackText, selected && { color: C.accent }]}>{label}</Text>
      {selected && <MaterialIcons name="check" size={20} color={C.accent} />}
    </Pressable>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingHorizontal: 24 },
  grabber: { alignSelf: 'center', paddingVertical: 4 },
  nothing: { color: C.dim, textAlign: 'center', marginTop: 80, fontSize: 16 },
  body: { flex: 1, paddingTop: 10 },
  title: { color: '#fff', fontSize: 21, fontWeight: '600', marginTop: 22 },
  sub: { color: C.dim, fontSize: 14, marginTop: 4 },
  slider: { marginTop: 18, marginHorizontal: -8, height: 36 },
  times: { flexDirection: 'row', justifyContent: 'space-between' },
  time: { color: C.dim, fontSize: 12, fontVariant: ['tabular-nums'] },
  controls: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-evenly', marginTop: 20 },
  playBtn: { width: 76, height: 76, borderRadius: 38, backgroundColor: C.accent, alignItems: 'center', justifyContent: 'center' },
  extras: { flexDirection: 'row', justifyContent: 'space-between', marginTop: 34, gap: 8 },
  extra: { flex: 1, alignItems: 'center', gap: 6 },
  here: { flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: 8, height: 50, borderRadius: 14,
          backgroundColor: C.surface, marginTop: 26 },
  hereText: { color: C.text, fontSize: 16, fontWeight: '600' },
  extraText: { color: C.dim, fontSize: 13 },
  scrim: { flex: 1, backgroundColor: 'rgba(0,0,0,0.5)' },
  sheet: { backgroundColor: C.surface, borderTopLeftRadius: 20, borderTopRightRadius: 20, padding: 20, paddingBottom: 40 },
  sheetTitle: { color: C.text, fontSize: 18, fontWeight: '600', marginBottom: 10 },
  track: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', paddingVertical: 14, paddingHorizontal: 6, borderRadius: 10 },
  trackText: { color: C.text, fontSize: 16, flex: 1 },
});
