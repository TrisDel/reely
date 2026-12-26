// The buttons under the swipe area (six, each with a job of your choosing)
// and the volume at the side; and changing them.

import { useRef, useState } from 'react';
import { Image, Modal, Pressable, ScrollView, StyleSheet, Switch, Text, View } from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { appIconSource, Box, TvApp } from '@/lib/api.ts';
import { appJob, appOf, choose, JOBS, jobOf, RemoteSetup } from '@/lib/buttons.ts';
import type { Speed } from '@/lib/glide.ts';
import { tick } from '@/lib/hooks.ts';
import { C } from '@/lib/theme.ts';

export function RemoteButtons({ box, setup, apps, version, playing, paused, editing, onJob, onVolume, onChange }: {
  box: Box; setup: RemoteSetup; apps: TvApp[]; version: string; playing: boolean; paused: boolean; editing: boolean;
  onJob: (id: string, held: boolean) => void; onVolume: (delta: number) => void; onChange: (next: Partial<RemoteSetup>) => void;
}) {
  const [picking, setPicking] = useState<number | null>(null);
  const button = (id: string, slot: number) => {
    const app = appOf(id);
    const tv = app ? apps.find((a) => a.key === app) : undefined;
    const job = jobOf(id);
    const dim = !editing && !playing && (id === 'back10' || id === 'ahead30' || id === 'subtitles');
    const icon = id === 'play' && playing && !paused ? 'pause' : job?.icon ?? 'apps';
    const label = tv?.name ?? job?.label ?? app ?? '';
    return (
      <View key={slot} style={styles.cell}>
        <Pressable
          accessibilityRole="button"
          accessibilityLabel={editing ? `Change the button for ${label}` : label}
          onPress={() => { if (editing) { tick(); setPicking(slot); } else onJob(id, false); }}
          onLongPress={editing || !job?.hold ? undefined : () => onJob(id, true)}
          delayLongPress={450}
          style={({ pressed }) => [styles.round, id === 'play' && !editing && styles.play, editing && styles.editing, pressed && { transform: [{ scale: 0.93 }] }]}
        >
          {app ? (
            <AppIcon box={box} app={app} name={label} version={version} />
          ) : (
            <MaterialIcons name={icon} size={27} color={id === 'play' && !editing ? C.onAccent : dim ? '#5d6168' : C.text} />
          )}
          {editing && <View style={styles.pen}><MaterialIcons name="edit" size={12} color={C.onAccent} /></View>}
        </Pressable>
        <Text style={styles.label} numberOfLines={1}>{label}</Text>
      </View>
    );
  };
  return (
    <View style={styles.wrap}>
      <View style={styles.grid}>{setup.buttons.map(button)}</View>
      <Volume onVolume={onVolume} />
      <JobSheet
        box={box} apps={apps} version={version} open={picking !== null} current={picking === null ? '' : setup.buttons[picking]}
        onClose={() => setPicking(null)}
        onPick={(job) => { if (picking !== null) onChange({ buttons: choose(setup.buttons, picking, job) }); setPicking(null); }}
      />
    </View>
  );
}

function AppIcon({ box, app, name, version }: { box: Box; app: string; name: string; version: string }) {
  const [failed, setFailed] = useState(false);
  return failed
    ? <Text style={styles.appLetter}>{name.slice(0, 1)}</Text>
    : <Image source={appIconSource(box, app, version)} style={styles.appIcon} resizeMode="cover" onError={() => setFailed(true)} />;
}

// The volume: tap, or hold to keep going.
function Volume({ onVolume }: { onVolume: (delta: number) => void }) {
  const repeat = useRef<ReturnType<typeof setInterval> | null>(null);
  const stop = () => { if (repeat.current) clearInterval(repeat.current); repeat.current = null; };
  const half = (delta: number, icon: 'add' | 'remove', label: string) => (
    <Pressable
      accessibilityRole="button" accessibilityLabel={label} hitSlop={4}
      onPressIn={() => { tick(); onVolume(delta); stop(); repeat.current = setInterval(() => { tick(); onVolume(delta); }, 260); }}
      onPressOut={stop}
      style={({ pressed }) => [styles.volHalf, pressed && { backgroundColor: C.surfaceHi }]}
    >
      <MaterialIcons name={icon} size={28} color={C.text} />
    </Pressable>
  );
  return (
    <View style={styles.vol}>
      {half(5, 'add', 'Louder')}
      <Text style={styles.volText}>VOL</Text>
      {half(-5, 'remove', 'Quieter')}
    </View>
  );
}

function JobSheet({ box, apps, version, open, current, onClose, onPick }: {
  box: Box; apps: TvApp[]; version: string; open: boolean; current: string; onClose: () => void; onPick: (job: string) => void;
}) {
  const { bottom } = useSafeAreaInsets();
  return (
    <Modal visible={open} transparent animationType="slide" onRequestClose={onClose}>
      <Pressable style={styles.shade} onPress={onClose} accessibilityLabel="Close" />
      <View style={[styles.sheet, { paddingBottom: bottom + 16 }]}>
        <View style={styles.grab} />
        <Text style={styles.sheetTitle}>What should this button do?</Text>
        <ScrollView style={{ maxHeight: 420 }}>
          {JOBS.map((j) => {
            const on = j.id === current;
            return (
              <Pressable key={j.id} onPress={() => { tick(); onPick(j.id); }}
                         style={({ pressed }) => [styles.option, pressed && { backgroundColor: C.surfaceHi }]}>
                <MaterialIcons name={j.icon} size={22} color={on ? C.accent : C.text} />
                <View style={{ flex: 1 }}>
                  <Text style={[styles.optionText, on && { color: C.accent, fontWeight: '600' }]}>{j.name}</Text>
                  {j.hold ? <Text style={styles.optionSub}>{j.hold}</Text> : null}
                </View>
                {on && <MaterialIcons name="check" size={20} color={C.accent} />}
              </Pressable>
            );
          })}
          {apps.filter((a) => a.enabled && a.key !== 'apps').length > 0 && <Text style={styles.sheetSub}>Or open an app</Text>}
          <ScrollView horizontal showsHorizontalScrollIndicator={false} contentContainerStyle={{ gap: 12, paddingVertical: 6 }}>
            {apps.filter((a) => a.enabled && a.key !== 'apps').map((a) => (
              <Pressable key={a.key} onPress={() => { tick(); onPick(appJob(a.key)); }} style={styles.appOption}>
                <Image source={appIconSource(box, a.key, version)}
                       style={[styles.appBig, current === appJob(a.key) && { borderWidth: 2, borderColor: C.accent }]} resizeMode="cover" />
                <Text style={styles.label} numberOfLines={1}>{a.name}</Text>
              </Pressable>
            ))}
          </ScrollView>
        </ScrollView>
      </View>
    </Modal>
  );
}

/** Above the buttons while they're being changed: what to do, and the swiping. */
export function EditPanel({ setup, onChange, onDone }: {
  setup: RemoteSetup; onChange: (next: Partial<RemoteSetup>) => void; onDone: () => void;
}) {
  const speeds: { value: Speed; label: string }[] = [{ value: 'slow', label: 'Slow' }, { value: 'normal', label: 'Normal' }, { value: 'fast', label: 'Fast' }];
  return (
    <ScrollView style={styles.panel} contentContainerStyle={{ gap: 14, paddingBottom: 10 }}>
      <View style={styles.panelHead}>
        <Text style={styles.panelTitle}>Change the remote</Text>
        <Pressable onPress={() => { tick(); onDone(); }} style={styles.done} accessibilityRole="button"><Text style={styles.doneText}>Done</Text></Pressable>
      </View>
      <Text style={styles.panelText}>Tap a button to give it another job. If that job is on another button already, the two swap places.</Text>
      <View style={styles.setting}>
        <Text style={styles.settingText}>Swiping speed</Text>
        <View style={styles.seg}>
          {speeds.map((s) => (
            <Pressable key={s.value} onPress={() => { tick(); onChange({ speed: s.value }); }}
                       style={[styles.segItem, setup.speed === s.value && { backgroundColor: C.accent }]}>
              <Text style={[styles.segText, setup.speed === s.value && { color: C.onAccent }]}>{s.label}</Text>
            </Pressable>
          ))}
        </View>
      </View>
      <View style={styles.setting}>
        <View style={{ flex: 1 }}>
          <Text style={styles.settingText}>Arrows instead of swiping</Text>
          <Text style={styles.optionSub}>The round pad, with an arrow on each side.</Text>
        </View>
        <Switch value={setup.arrows} onValueChange={(v) => { tick(); onChange({ arrows: v }); }}
                trackColor={{ true: C.accent, false: C.surfaceHi }} thumbColor={C.text} />
      </View>
    </ScrollView>
  );
}

const styles = StyleSheet.create({
  wrap: { flexDirection: 'row', gap: 12, alignItems: 'stretch' },
  grid: { flex: 1, flexDirection: 'row', flexWrap: 'wrap', rowGap: 10 },
  cell: { width: '33.33%', alignItems: 'center', gap: 5 },
  round: { width: 60, height: 60, borderRadius: 30, backgroundColor: C.surface, alignItems: 'center', justifyContent: 'center' },
  play: { backgroundColor: C.accent },
  editing: { borderWidth: 2, borderColor: 'rgba(232,163,61,0.55)', borderStyle: 'dashed' },
  pen: { position: 'absolute', right: -2, top: -2, width: 22, height: 22, borderRadius: 11, backgroundColor: C.accent, alignItems: 'center', justifyContent: 'center' },
  appIcon: { width: 42, height: 26, borderRadius: 6 },
  appLetter: { color: C.text, fontSize: 22, fontWeight: '600' },
  label: { color: C.dim, fontSize: 12 },
  vol: { width: 62, borderRadius: 31, backgroundColor: C.surface, alignItems: 'center', justifyContent: 'space-between', overflow: 'hidden' },
  volHalf: { flex: 1, width: '100%', alignItems: 'center', justifyContent: 'center' },
  volText: { color: C.dim, fontSize: 11, fontWeight: '700' },
  shade: { flex: 1, backgroundColor: 'rgba(0,0,0,0.5)' },
  sheet: { backgroundColor: '#1d2026', borderTopLeftRadius: 26, borderTopRightRadius: 26, paddingHorizontal: 20, paddingTop: 10 },
  grab: { width: 40, height: 5, borderRadius: 3, backgroundColor: '#444a54', alignSelf: 'center', marginBottom: 12 },
  sheetTitle: { color: C.text, fontSize: 19, fontWeight: '700', marginBottom: 6 },
  sheetSub: { color: C.dim, fontSize: 14, marginTop: 14 },
  option: { flexDirection: 'row', alignItems: 'center', gap: 14, paddingVertical: 11, paddingHorizontal: 4, borderBottomWidth: StyleSheet.hairlineWidth, borderBottomColor: C.line },
  optionText: { color: C.text, fontSize: 16 },
  optionSub: { color: C.dim, fontSize: 12, marginTop: 2 },
  appOption: { alignItems: 'center', gap: 4, width: 70 },
  appBig: { width: 64, height: 40, borderRadius: 9 },
  panel: { flex: 1 },
  panelHead: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between' },
  panelTitle: { color: C.text, fontSize: 21, fontWeight: '700' },
  panelText: { color: '#b9bcc3', fontSize: 15, lineHeight: 21 },
  done: { backgroundColor: C.accent, borderRadius: 16, paddingHorizontal: 16, paddingVertical: 7 },
  doneText: { color: C.onAccent, fontWeight: '700', fontSize: 15 },
  setting: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', gap: 12, backgroundColor: C.surface, borderRadius: 14, padding: 14 },
  settingText: { color: C.text, fontSize: 16 },
  seg: { flexDirection: 'row', backgroundColor: C.bg, borderRadius: 14, padding: 3 },
  segItem: { paddingHorizontal: 10, paddingVertical: 6, borderRadius: 11 },
  segText: { color: C.dim, fontSize: 13, fontWeight: '600' },
});
