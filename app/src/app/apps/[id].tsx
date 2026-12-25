// The Apps manager on the phone: which apps are on the TV's home screen, and
// their order (drag the handle). Removing one keeps everything that belongs
// to it; adding it back brings it all back.

import { useCallback, useEffect, useState } from 'react';
import { ActivityIndicator, Alert, Image, Modal, Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';
import { useFocusEffect, useLocalSearchParams } from 'expo-router';
import { SafeAreaView } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { PageHeader } from '@/components/library.tsx';
import { AnyApp, api, appIconSource, Box, ReelyError } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { tick } from '@/lib/hooks.ts';
import { hasSaved, keptLong, moved, sitesLine } from '@/lib/logic.ts';
import { C } from '@/lib/theme.ts';

const ROW = 66;

export default function Apps() {
  const { id } = useLocalSearchParams<{ id: string }>();
  const { get } = useBoxes();
  const box = get(id);
  const [apps, setApps] = useState<AnyApp[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  // The app being dragged: where it was, where the finger started and is.
  const [drag, setDrag] = useState<{ key: string; from: number; start: number; y: number } | null>(null);

  const show = useCallback((doing: Promise<AnyApp[]>) => {
    doing.then((a) => { setApps(a); setError(null); })
      .catch((e) => setError(e instanceof ReelyError ? e.message : String(e)));
  }, []);
  useFocusEffect(useCallback(() => { if (box) show(api.allApps(box)); }, [box, show]));

  const [removing, setRemoving] = useState<AnyApp | null>(null);   // which way?

  // Something is being downloaded: look again until it's there.
  const waiting = (apps ?? []).some((a) => a.adding);
  useEffect(() => {
    if (!waiting || !box) return;
    const t = setInterval(() => show(api.allApps(box)), 1500);
    return () => clearInterval(t);
  }, [waiting, box, show]);

  if (!box) return <SafeAreaView style={styles.page} />;
  const on = (apps ?? []).filter((a) => a.on), off = (apps ?? []).filter((a) => !a.on);
  const to = drag ? Math.max(0, Math.min(on.length - 1, drag.from + Math.round((drag.y - drag.start) / ROW))) : -1;

  const reorder = (from: number, target: number) => {
    if (from === target || target < 0 || target >= on.length) return;
    const next = moved(on, from, target);
    setApps([...next, ...off]);       // at once; the box's answer follows
    tick(true);
    show(api.setAppOrder(box, next.map((a) => a.key)));
  };
  const change = (app: AnyApp, isOn: boolean) => { tick(true); show(api.setAppOn(box, app.key, isOn)); };

  // One from the store: first what it is.
  const add = (app: AnyApp) => {
    if (!app.sites) return change(app, true);
    Alert.alert(`Add ${app.name}?`, [
      app.more,
      `This app can only connect to ${sitesLine(app.sites)}. It can't see your films, your files or anything else on your home network.`,
    ].filter(Boolean).join('\n\n'), [{ text: 'Not now', style: 'cancel' }, { text: 'Add', onPress: () => change(app, true) }]);
  };
  // An update that asks, or an app that's no longer available.
  const view = (app: AnyApp) => {
    tick();
    if (app.pulled) {
      Alert.alert(`${app.name} is no longer available`,
        `The app has been taken out of the store and no longer works. This is the reason:\n\n${app.pulled}\n\nEverything you saved in the app is kept until you remove it.`,
        [{ text: 'Keep it for now', style: 'cancel' }, { text: 'Remove app', style: 'destructive', onPress: () => erase(app) }]);
    } else if (app.update) {
      Alert.alert(`There's an update for ${app.name}`,
        `The new version also wants to connect to ${sitesLine(app.update.sites)}, so reely asks you first. If you choose Not now, you can keep using the version you have.`,
        [{ text: 'Not now', style: 'cancel' }, { text: 'Allow and update', onPress: () => show(api.allowUpdate(box, app.key)) }]);
    }
  };
  const remove = (app: AnyApp) => { if (app.kept) { tick(); setRemoving(app); } else change(app, false); };
  const erase = (app: AnyApp) => {
    const gone = keptLong(app.kept!), go = () => { tick(true); show(api.eraseApp(box, app.key)); };
    if (!gone) return go();
    Alert.alert(`Remove ${app.name} completely?`, `This also deletes ${gone}. It can't be undone.`,
      [{ text: 'Keep it', style: 'cancel' }, { text: 'Remove completely', style: 'destructive', onPress: go }]);
  };

  return (
    <SafeAreaView style={styles.page} edges={['top', 'left', 'right']}>
      <PageHeader title="Apps" />
      <ScrollView scrollEnabled={!drag} contentContainerStyle={{ paddingBottom: 40 }} showsVerticalScrollIndicator={false}>
        {error && <Text style={styles.error}>{error}</Text>}
        {!apps && !error && <ActivityIndicator color={C.dim} style={{ marginTop: 40 }} />}
        {apps && (
          <Text style={styles.section}>
            {on.length > 0 ? 'On your home screen. Drag to change the order.' : 'There are no apps on your home screen.'}
          </Text>
        )}
        <View style={{ height: on.length * ROW }}>
          {on.map((app, i) => {
            const held = drag?.key === app.key;
            // The others make room for the one that's dragged.
            const at = !drag || held ? i : i > drag.from && i <= to ? i - 1 : i < drag.from && i >= to ? i + 1 : i;
            return (
              <View key={app.key} style={[styles.row, { position: 'absolute', left: 0, right: 0,
                top: held ? drag.from * ROW + (drag.y - drag.start) : at * ROW }, held && styles.held]}>
                <AppLine box={box} app={app} />
                {app.pulled || app.update ? (
                  <Pressable hitSlop={8} onPress={() => view(app)} accessibilityLabel={`View ${app.name}`} style={styles.view}>
                    <Text style={styles.viewText}>View</Text>
                  </Pressable>
                ) : null}
                <Pressable hitSlop={8} onPress={() => remove(app)} accessibilityLabel={`Remove ${app.name}`}>
                  <Text style={styles.remove}>Remove</Text>
                </Pressable>
                <View
                  style={styles.handle}
                  accessible
                  accessibilityRole="adjustable"
                  accessibilityLabel={`Move ${app.name}`}
                  accessibilityActions={[{ name: 'increment', label: 'Down' }, { name: 'decrement', label: 'Up' }]}
                  onAccessibilityAction={(e) => reorder(i, e.nativeEvent.actionName === 'increment' ? i + 1 : i - 1)}
                  onStartShouldSetResponder={() => true}
                  onMoveShouldSetResponder={() => true}
                  onResponderTerminationRequest={() => false}
                  onResponderGrant={(e) => {
                    tick();
                    setDrag({ key: app.key, from: i, start: e.nativeEvent.pageY, y: e.nativeEvent.pageY });
                  }}
                  onResponderMove={(e) => { const y = e.nativeEvent.pageY; setDrag((d) => (d ? { ...d, y } : d)); }}
                  onResponderRelease={() => { if (drag) reorder(drag.from, to); setDrag(null); }}
                  onResponderTerminate={() => setDrag(null)}
                >
                  <MaterialIcons name="drag-handle" size={24} color={held ? C.text : C.dim} />
                </View>
              </View>
            );
          })}
        </View>
        {off.length > 0 && <Text style={styles.section}>From the store</Text>}
        {off.map((app) => (
          <View key={app.key} style={[styles.row, { marginBottom: 8 }]}>
            <AppLine box={box} app={app} />
            <Pressable onPress={() => add(app)} disabled={app.adding} accessibilityLabel={`Add ${app.name}`}
                       style={({ pressed }) => [styles.add, pressed && { opacity: 0.7 }]}>
              <Text style={styles.addText}>{app.adding ? 'Downloading…' : 'Add'}</Text>
            </Pressable>
          </View>
        ))}
        {apps && <Text style={styles.hint}>When you remove an app from the home screen, everything you saved in it is kept. You can add it back at any time.</Text>}
      </ScrollView>
      <Modal visible={!!removing} transparent animationType="slide" onRequestClose={() => setRemoving(null)}>
        <Pressable style={styles.scrim} onPress={() => setRemoving(null)} accessibilityLabel="Cancel" />
        {removing && (
          <View style={styles.sheet}>
            <Text style={styles.sheetTitle}>Remove {removing.name}</Text>
            <Choice title="Remove from the home screen"
                    sub={hasSaved(removing.kept) ? 'Keeps everything you saved in it' : 'You can add it back at any time'}
                    onPress={() => { setRemoving(null); change(removing, false); }} />
            <Choice title="Remove completely" color={C.bad}
                    sub={hasSaved(removing.kept) ? 'Also deletes everything you saved in it' : "Also deletes the app's own data"}
                    onPress={() => { setRemoving(null); erase(removing); }} />
            <Choice title="Cancel" color={C.dim} onPress={() => setRemoving(null)} />
          </View>
        )}
      </Modal>
    </SafeAreaView>
  );
}

function Choice({ title, sub, color, onPress }: { title: string; sub?: string; color?: string; onPress: () => void }) {
  return (
    <Pressable onPress={onPress} accessibilityRole="button" style={({ pressed }) => [styles.choice, pressed && { opacity: 0.7 }]}>
      <Text style={[styles.choiceText, color ? { color } : null]}>{title}</Text>
      {sub ? <Text style={styles.choiceSub}>{sub}</Text> : null}
    </Pressable>
  );
}

function AppLine({ box, app }: { box: Box; app: AnyApp }) {
  return (
    <>
      <Image source={appIconSource(box, app.key, 'apps')} style={styles.tile} />
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={styles.name} numberOfLines={1}>{app.name}</Text>
        <Text style={[styles.about, app.pulled || app.update ? { color: C.accent } : null]} numberOfLines={1}>
          {app.pulled ? 'No longer available' : app.update ? "There's an update" : app.about}
        </Text>
      </View>
    </>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingHorizontal: 16 },
  section: { color: C.dim, fontSize: 14, marginTop: 8, marginBottom: 10 },
  row: { height: ROW - 8, flexDirection: 'row', alignItems: 'center', gap: 12, backgroundColor: C.surface, borderRadius: 14, paddingLeft: 10, paddingRight: 6 },
  held: { zIndex: 2, elevation: 6, backgroundColor: C.surfaceHi },
  tile: { width: 62, height: 38, borderRadius: 8 },
  name: { color: C.text, fontSize: 16, fontWeight: '500' },
  about: { color: C.dim, fontSize: 13, marginTop: 1 },
  remove: { color: C.bad, fontSize: 14, fontWeight: '500' },
  handle: { width: 44, height: ROW - 8, alignItems: 'center', justifyContent: 'center' },
  view: { borderWidth: 1.5, borderColor: C.accent, borderRadius: 16, paddingHorizontal: 12, paddingVertical: 5 },
  viewText: { color: C.accent, fontSize: 13, fontWeight: '700' },
  add: { backgroundColor: C.accent, borderRadius: 16, paddingHorizontal: 18, paddingVertical: 8, marginRight: 8 },
  addText: { color: C.onAccent, fontSize: 14, fontWeight: '700' },
  scrim: { flex: 1, backgroundColor: 'rgba(0,0,0,0.5)' },
  sheet: { backgroundColor: C.surface, borderTopLeftRadius: 20, borderTopRightRadius: 20, paddingHorizontal: 18, paddingTop: 22, paddingBottom: 56, gap: 10 },
  sheetTitle: { color: C.text, fontSize: 19, fontWeight: '700' },
  choice: { minHeight: 56, borderRadius: 14, backgroundColor: C.surfaceHi, alignItems: 'center', justifyContent: 'center', paddingVertical: 8 },
  choiceText: { color: C.text, fontSize: 16, fontWeight: '600' },
  choiceSub: { color: C.dim, fontSize: 12, marginTop: 1 },
  error: { color: C.warn, fontSize: 14, marginVertical: 10 },
  hint: { color: C.dim, fontSize: 13, lineHeight: 18, marginTop: 14 },
});
