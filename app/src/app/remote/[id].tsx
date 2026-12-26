// The remote: the TV's tiles to tap, the pad, the buttons under it, typing for the TV's search,
// the phone's volume buttons for the TV's volume, and what's playing.

import { ComponentRef, useCallback, useEffect, useRef, useState } from 'react';
import {
  Alert, FlatList, KeyboardAvoidingView, Platform, Pressable, StyleSheet, Text, TextInput, useWindowDimensions, View,
} from 'react-native';
import { router, useFocusEffect, useLocalSearchParams } from 'expo-router';
import { SafeAreaView } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { Pad } from '@/components/Pad.tsx';
import { ScreenSwitch } from '@/components/library.tsx';
import { AppStrip } from '@/components/AppStrip.tsx';
import { TouchArea } from '@/components/TouchArea.tsx';
import { EditPanel, RemoteButtons } from '@/components/RemoteButtons.tsx';
import { appOf } from '@/lib/buttons.ts';
import { useRemoteSetup } from '@/lib/useRemoteSetup.ts';
import { BoxMenu } from '@/components/BoxMenu.tsx';
import { MicButton, useVoice, VoiceCard } from '@/components/Voice.tsx';
import ReelyWake from '../../../modules/reely-wake';
import { Artwork, Banner } from '@/components/ui.tsx';
import { api, Key, CONSOLE_NAMES, TvApp } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { tick, useCanFind, useRemoteState, useTvApps, useUpdates, useVolumeButtons } from '@/lib/hooks.ts';
import { clock, textChange, updateLine } from '@/lib/logic.ts';
import { C } from '@/lib/theme.ts';

export default function Remote() {
  const { id } = useLocalSearchParams<{ id: string }>();
  const { get, setLast, update: updateBox } = useBoxes();
  const box = get(id);
  const [focused, setFocused] = useState(true);
  const { state, setState, reach, refresh } = useRemoteState(box, focused);
  const { status: updates, act: updateAct, check: checkUpdates } = useUpdates(box, focused && reach === 'ok');
  const apps = useTvApps(box, focused && reach === 'ok');
  const canFind = useCanFind(box, focused && reach === 'ok');
  const voice = useVoice(box, focused && reach === 'ok');
  const { spokeJustNow } = voice;
  // Boxes from 0.45 on say which name they listen for.
  const handsFree = voice.status?.state === 'on' && voice.status.name ? () => router.push(`/hands/${box!.id}`) : undefined;
  const [room, setRoom] = useState(0);   // the height there is for the swipe area or the pad
  const [setup, changeSetup] = useRemoteSetup();
  const [editing, setEditing] = useState(false);
  const [menuOpen, setMenuOpen] = useState(false);
  const [checking, setChecking] = useState(false);
  const { width } = useWindowDimensions();
  const [typing, setTyping] = useState(false);
  const [typed, setTyped] = useState('');
  const sent = useRef('');
  // What's typed goes out one request after the other: side by side they
  // could arrive in another order.
  const line = useRef<Promise<unknown>>(Promise.resolve());
  const inLine = (send: () => Promise<unknown>) => { line.current = line.current.then(send).catch(() => {}); };
  const input = useRef<ComponentRef<typeof TextInput>>(null);
  const [volumeNote, setVolumeNote] = useState<string | null>(null);
  const noteTimer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const searchWasOpen = useRef(false);

  useFocusEffect(useCallback(() => {
    setFocused(true);
    return () => setFocused(false);
  }, []));
  useEffect(() => { if (box) setLast(box.id); }, [box?.id]);  // eslint-disable-line react-hooks/exhaustive-deps

  // The TV's search opened: offer the keyboard straight away. Not when it was
  // opened by voice: whoever speaks doesn't want to type.
  const tvSearch = state?.search;
  useEffect(() => {
    const open = !!tvSearch;
    if (open && !searchWasOpen.current && !spokeJustNow()) {
      sent.current = tvSearch!.text;
      setTyped(tvSearch!.text);
      setTyping(true);
      setTimeout(() => input.current?.focus(), 50);
    }
    if (!open && searchWasOpen.current) setTyping(false);
    searchWasOpen.current = open;
  }, [tvSearch, spokeJustNow]);

  // A short note in the middle (volume, or how a check for updates went).
  const showNote = (text: string, ms = 1200) => {
    setVolumeNote(text);
    if (noteTimer.current) clearTimeout(noteTimer.current);
    noteTimer.current = setTimeout(() => setVolumeNote(null), ms);
  };

  const volume = (delta: number) => {
    if (!box) return;
    api.volume(box, delta).then((s) => {
      setState(s);
      showNote(s.muted ? 'Muted' : `Volume ${s.volume}`);
    }).catch(() => {});
  };
  useVolumeButtons(focused && !!box && reach === 'ok', volume);

  // What switches the box on again (Wake-on-LAN): kept from when it was seen.
  useEffect(() => {
    if (!box || reach !== 'ok') return;
    let alive = true;
    api.info(box.host).then((i) => {
      if (alive && i.wake && (i.wake.mac !== box.wake?.mac || i.wake.broadcast !== box.wake?.broadcast))
        updateBox(box.id, { wake: { mac: i.wake.mac, broadcast: i.wake.broadcast } });
    }).catch(() => {});
    return () => { alive = false; };
  }, [box, reach, updateBox]);

  const turnOn = () => {
    if (!box?.wake || !ReelyWake) return;
    tick();
    const to = [box.wake.broadcast, '255.255.255.255'].filter(Boolean);
    ReelyWake.wake(box.wake.mac, to)
      .then(() => showNote('Sent. From standby the box is back within seconds. If it was off, it takes about a minute.', 4000))
      .catch((e: unknown) => Alert.alert('Couldn’t send it', e instanceof Error ? e.message : String(e)));
  };

  const goStandby = () => {
    if (!box) return;
    api.standby(box)
      .then(() => showNote('The box goes to standby. You can wake it with “Turn on”.', 4000))
      .catch((e) => Alert.alert('Couldn’t go to standby', e instanceof Error ? e.message : String(e)));
  };

  const askShutDown = () => {
    Alert.alert(`Shut down ${box?.name ?? 'the box'}?`, 'Anything that’s playing stops. You can start the box again with its power button.', [
      { text: 'Cancel', style: 'cancel' },
      {
        text: 'Shut down', style: 'destructive', onPress: () => {
          if (!box) return;
          api.shutDown(box)
            .then(() => showNote('Shutting down…', 3000))
            .catch((e) => Alert.alert('Couldn’t shut down', e instanceof Error ? e.message : String(e)));
        },
      },
    ]);
  };

  const lookForUpdates = async () => {
    if (checking) return;
    setChecking(true);
    try {
      const s = await checkUpdates();
      if (!s) showNote('The box didn’t answer. Try again in a minute.', 3000);
      else if (s.state === 'failed') showNote(`Couldn’t check: ${s.message || 'no answer from the update servers'}`, 4000);
      else if (!s.available && !s.others && !s.reboot) showNote(`reely ${s.current ?? ''} is up to date`, 3000);
      // else: the update line shows what's ready
    } catch (e) {
      showNote(e instanceof Error ? e.message : String(e), 3000);
    } finally {
      setChecking(false);
    }
  };

  if (!box) {
    return (
      <SafeAreaView style={styles.page}>
        <Text style={styles.gone}>This box isn’t paired any more.</Text>
        <Pressable onPress={() => router.replace('/')}><Text style={styles.link}>Your boxes</Text></Pressable>
      </SafeAreaView>
    );
  }

  const press = (key: Key, count = 1) => {
    tick(key === 'ok' || key === 'menu');
    api.key(box, key, count).then(() => {
      if (key === 'play' || key === 'stop' || key === 'back' || key === 'home') refresh();
    }).catch(() => refresh());
  };
  const playing = state?.playing ?? null;
  const seek = (delta: number) => {
    if (!playing) return;
    tick();
    api.player(box, { action: 'seek', delta }).then(refresh).catch(() => {});
  };

  const onType = (text: string) => {
    const change = textChange(sent.current, text);
    sent.current = text;
    setTyped(text);
    if (change.backspaces > 0) inLine(() => api.key(box, 'backspace', change.backspaces));
    if (change.insert) inLine(() => api.text(box, change.insert));
  };

  // What a button under the swipe area does (setup.buttons).
  const doJob = (id: string, held: boolean) => {
    const app = appOf(id);
    if (app) {
      const tv = apps.find((a) => a.key === app);
      if (tv) openApp(tv); else showNote('That app isn’t on the TV any more. Tap the box’s name and choose “Change the remote” to give the button another job.', 3000);
      return;
    }
    if (id === 'play') press(held ? 'stop' : 'play');
    else if (id === 'back') press(held ? 'home' : 'back');
    else if (id === 'home' || id === 'menu') press(id);
    else if (id === 'back10' || id === 'ahead30') { if (playing) seek(id === 'back10' ? -10 : 30); else showNote('Nothing is playing'); }
    else if (id === 'subtitles') {
      if (!playing) { showNote('Nothing is playing'); return; }
      const subs = playing.subtitles ?? [];
      if (subs.length === 0) { showNote('There are no subtitles for this', 2000); return; }
      const on = subs.find((t) => t.selected);
      tick();
      api.player(box, { action: 'subtitles', id: on ? 0 : subs[0].id }).then(() => { showNote(on ? 'Subtitles off' : `Subtitles: ${subs[0].label}`, 1800); refresh(); })
        .catch((e) => showNote(e instanceof Error ? e.message : String(e), 2500));
    } else if (id === 'mute') {
      tick();
      api.mute(box, !state?.muted).then((s) => { setState(s); showNote(s.muted ? 'Muted' : `Volume ${s.volume}`); }).catch(() => {});
    } else if (id === 'settings') {
      const tv = apps.find((a) => a.key === 'settings');
      if (tv) openApp(tv); else showNote('This box has no settings page yet. Update it first.', 3000);
    }
  };
  const padSize = Math.max(170, Math.min(300, width - 60, room - 12));
  const openApp = (app: TvApp) => {
    if (!app.enabled) { showNote(app.sub || `${app.name} isn’t set up yet`, 2500); return; }
    tick(true);
    if (app.key === 'apps') { router.push(`/apps/${box.id}`); return; }   // here, not on the TV
    api.openApp(box, app.key).then(() => { showNote(`${app.name} is on the TV`); refresh(); })
      .catch((e) => showNote(e instanceof Error ? e.message : String(e), 3000));
  };
  const skip = (action: 'previous' | 'next') => {
    tick();
    api.player(box, { action }).then(refresh).catch(() => {});
  };

  const update = reach === 'ok' && !typing ? updateLine(updates) : null;
  const onUpdate = () => {
    if (!update?.action || !updates) return;
    const go = (action: 'install' | 'restart') =>
      updateAct(action).catch((e) => Alert.alert("Couldn't start", String(e?.message ?? e)));
    if (update.action.does === 'restart') {
      Alert.alert(`Restart ${box.name}?`, 'It takes about a minute.', [
        { text: 'Later', style: 'cancel' }, { text: 'Restart', onPress: () => go('restart') },
      ]);
      return;
    }
    const what = updates.available ? `reely ${updates.available}` : 'The updates';
    const notes = updates.notes?.trim() || (updates.others ? `${updates.others} updates for the system.` : '');
    Alert.alert(`Update ${box.name}?`,
      `${notes}${notes ? '\n\n' : ''}${what} will install now; whatever plays stops and reely starts again.`, [
        { text: 'Later', style: 'cancel' }, { text: 'Update now', onPress: () => go('install') },
      ]);
  };

  return (
    <SafeAreaView style={styles.page} edges={['top', 'left', 'right', 'bottom']}>
      <KeyboardAvoidingView style={{ flex: 1 }} behavior={Platform.OS === 'ios' ? 'padding' : undefined}>
        <View style={styles.header}>
          <Pressable onPress={() => setMenuOpen(true)} hitSlop={10} style={styles.boxName} accessibilityLabel="The box's menu">
            <View style={[styles.dot, { backgroundColor: reach === 'ok' ? C.ok : reach === 'connecting' ? C.dim : '#5d6168' }]} />
            <Text style={styles.title} numberOfLines={1}>{box.name}</Text>
            <MaterialIcons name="expand-more" size={22} color={C.dim} />
          </Pressable>
          {!typing && <ScreenSwitch boxId={box.id} current="remote" />}
          <Pressable
            hitSlop={10}
            accessibilityLabel={typing ? 'Hide the keyboard' : 'Type'}
            onPress={() => {
              if (typing) { setTyping(false); input.current?.blur(); return; }
              sent.current = state?.search?.text ?? '';
              setTyped(sent.current);
              setTyping(true);
              setTimeout(() => input.current?.focus(), 50);
            }}
          >
            <MaterialIcons name={typing ? 'keyboard-hide' : 'keyboard'} size={26} color={typing ? C.accent : C.text} />
          </Pressable>
        </View>

        {reach === 'unreachable' && (
          <Banner action={box.wake && ReelyWake ? { title: 'Turn on', onPress: turnOn } : undefined}>
            {box.wake && ReelyWake
              ? `Can’t reach ${box.name}. Is it off or in standby? Turn it on from here.`
              : `Can’t reach ${box.name}. Is it on, and the phone on the same network?`}
          </Banner>
        )}
        {state?.power && (
          <Banner action={{ title: 'Stay on', onPress: () => { tick(); api.stayOn(box).then(refresh).catch(() => {}); } }}>
            {`${state.power.standby ? 'Going to standby' : 'Shutting down'} in 0:${String(state.power.warningSeconds).padStart(2, '0')}`}
            {state.power.warningReason === 'idle' ? ' (nothing happened for a while)' : ' (the sleep timer ran out)'}
          </Banner>
        )}
        {reach === 'unpaired' && (
          <Banner action={{ title: 'Pair again', onPress: () => router.push('/scan') }}>
            {box.name} doesn’t know this phone any more (a new password, or it was removed).
          </Banner>
        )}

        {playing && !typing && (
          <Pressable style={styles.np} onPress={() => router.push(`/playing/${box.id}`)} accessibilityLabel="Now playing">
            <Artwork box={box} artKey={playing.artwork} size={44} radius={8} />
            <View style={{ flex: 1, minWidth: 0 }}>
              <Text style={styles.npTitle} numberOfLines={1}>{playing.title || 'Playing'}</Text>
              <Text style={styles.npSub}>{clock(playing.position)} / {clock(playing.duration)}</Text>
            </View>
            {playing.music && (
              <Pressable hitSlop={8} onPress={() => skip('previous')} accessibilityLabel="Previous song">
                <MaterialIcons name="skip-previous" size={28} color={C.text} />
              </Pressable>
            )}
            <Pressable hitSlop={12} onPress={() => press('play')} accessibilityLabel={playing.paused ? 'Play' : 'Pause'}>
              <MaterialIcons name={playing.paused ? 'play-arrow' : 'pause'} size={30} color={C.text} />
            </Pressable>
            {playing.music && (
              <Pressable hitSlop={8} onPress={() => skip('next')} accessibilityLabel="Next song">
                <MaterialIcons name="skip-next" size={28} color={C.text} />
              </Pressable>
            )}
          </Pressable>
        )}
        {state?.game && !typing && (
          <Pressable style={({ pressed }) => [styles.game, pressed && { opacity: 0.8 }]}
                     onPress={() => router.push(`/pad/${box.id}`)} accessibilityLabel="Play along as a controller">
            <MaterialIcons name="sports-esports" size={26} color={C.accent} />
            <View style={{ flex: 1, minWidth: 0 }}>
              <Text style={styles.gameTitle} numberOfLines={1}>{state.game.title || 'A game'}</Text>
              <Text style={styles.gameSub} numberOfLines={1}>
                {[CONSOLE_NAMES[state.game.system] ?? state.game.system,
                  state.game.players.length === 1 ? '1 player' : `${state.game.players.length} players`].join(' · ')}
              </Text>
            </View>
            <View style={styles.gameGo}><Text style={styles.gameGoText}>Play along</Text></View>
          </Pressable>
        )}

        {update && (
          <Banner tone="info" busy={update.busy}
            action={update.action ? { title: update.action.title, onPress: onUpdate } : undefined}>
            {update.text}
          </Banner>
        )}

        {typing ? (
          <View style={{ flex: 1 }}>
            <TextInput
              ref={input}
              style={styles.search}
              value={typed}
              onChangeText={onType}
              placeholder={state?.search ? 'Search on the TV' : 'Type on the TV'}
              placeholderTextColor="#5d6168"
              autoCapitalize="none"
              autoCorrect={false}
              returnKeyType="search"
              onSubmitEditing={() => inLine(() => api.key(box, 'enter').then(refresh))}
              blurOnSubmit={false}
            />
            {state?.search && (
              <FlatList
                data={state.search.results}
                keyExtractor={(r) => r.id}
                keyboardShouldPersistTaps="handled"
                ListEmptyComponent={<Text style={styles.searchNote}>
                  {state.search.searching ? 'Searching…' : state.search.text ? 'Nothing found yet' : 'Type a film, a show or a person'}
                </Text>}
                renderItem={({ item }) => (
                  <Pressable
                    style={({ pressed }) => [styles.result, pressed && { backgroundColor: C.surfaceHi }]}
                    onPress={() => { tick(); api.open(box, item.id).catch(() => {}); setTyping(false); input.current?.blur(); }}
                  >
                    <Text style={styles.resultName}>{item.title}</Text>
                    {item.sub ? <Text style={styles.resultSub}>{item.sub}</Text> : null}
                  </Pressable>
                )}
              />
            )}
          </View>
        ) : (
          <View style={{ flex: 1 }}>
            {(canFind || voice.status) && (
              <View style={styles.findRow}>
                {canFind ? (
                  <Pressable style={({ pressed }) => [styles.find, pressed && { backgroundColor: C.surfaceHi }]}
                             onPress={() => { tick(); router.push(`/find/${box.id}`); }} accessibilityLabel="Search everything">
                    <MaterialIcons name="search" size={20} color={C.dim} />
                    <Text style={styles.findText}>Search everything</Text>
                  </Pressable>
                ) : <View style={{ flex: 1 }} />}
                <MicButton voice={voice} />
              </View>
            )}
            {apps.length > 0 && !editing && <AppStrip box={box} apps={apps} version={updates?.current ?? ''} onOpen={openApp} />}
            <View style={styles.room} onLayout={(e) => setRoom(e.nativeEvent.layout.height)}>
              {editing ? (
                <EditPanel setup={setup} onChange={changeSetup} onDone={() => setEditing(false)} />
              ) : setup.arrows ? (
                room > 0 && <View style={styles.padPlace}><Pad size={padSize} onKey={(k, n) => press(k, n)} /></View>
              ) : (
                <TouchArea speed={setup.speed} send={(k, n) => { if (k === 'ok' || k === 'menu') refresh(); return api.key(box, k, n); }} />
              )}
            </View>
            <View style={styles.keys}>
              <RemoteButtons box={box} setup={setup} apps={apps} version={updates?.current ?? ''} playing={!!playing}
                             paused={!!playing?.paused} editing={editing} onJob={doJob} onVolume={volume} onChange={changeSetup} />
            </View>
          </View>
        )}

        {!typing && <VoiceCard voice={voice} boxName={box.name} onHandsFree={handsFree} />}
        {volumeNote && <View style={styles.volume}><Text style={styles.volumeText}>{volumeNote}</Text></View>}

      </KeyboardAvoidingView>
      <BoxMenu box={box} version={updates?.current} open={menuOpen} onClose={() => setMenuOpen(false)}
               onCheck={updates?.supported ? lookForUpdates : undefined} checking={checking}
               onShutDown={updates?.supported ? askShutDown : undefined} onStandby={goStandby}
               onHandsFree={handsFree} onChangeRemote={() => { setTyping(false); setEditing(true); }} onNote={(t) => showNote(t, 3000)} />
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingHorizontal: 16 },
  header: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', gap: 10, paddingVertical: 8 },
  boxName: { flexDirection: 'row', alignItems: 'center', gap: 8, flexShrink: 1 },
  dot: { width: 9, height: 9, borderRadius: 5 },
  title: { color: C.text, fontSize: 18, fontWeight: '600', flexShrink: 1 },
  findRow: { flexDirection: 'row', gap: 10, marginBottom: 6 },
  find: { flex: 1, flexDirection: 'row', alignItems: 'center', gap: 8, backgroundColor: C.surface, borderRadius: 22, paddingHorizontal: 14, height: 44 },
  findText: { color: C.dim, fontSize: 16 },
  room: { flex: 1, marginTop: 12 },
  padPlace: { flex: 1, alignItems: 'center', justifyContent: 'center' },
  keys: { marginTop: 14, marginBottom: 14 },
  search: { backgroundColor: C.surface, color: C.text, borderRadius: 14, paddingHorizontal: 16, paddingVertical: 14, fontSize: 18, marginTop: 6 },
  searchNote: { color: C.dim, textAlign: 'center', marginTop: 24 },
  result: { paddingVertical: 12, paddingHorizontal: 6, borderBottomWidth: StyleSheet.hairlineWidth, borderBottomColor: C.line },
  resultName: { color: C.text, fontSize: 16 },
  resultSub: { color: C.dim, fontSize: 13, marginTop: 2 },
  np: {
    flexDirection: 'row', alignItems: 'center', gap: 12,
    backgroundColor: '#1f232a', borderRadius: 16, padding: 8, marginBottom: 10,
  },
  npTitle: { color: C.text, fontSize: 15, fontWeight: '500' },
  npSub: { color: C.dim, fontSize: 12, marginTop: 2, fontVariant: ['tabular-nums'] },
  game: {
    flexDirection: 'row', alignItems: 'center', gap: 12, backgroundColor: C.surface, borderRadius: 14,
    paddingHorizontal: 14, paddingVertical: 12, marginTop: 8,
  },
  gameTitle: { color: C.text, fontSize: 16, fontWeight: '600' },
  gameSub: { color: C.dim, fontSize: 13, marginTop: 1 },
  gameGo: { backgroundColor: C.accent, borderRadius: 10, paddingHorizontal: 12, paddingVertical: 8 },
  gameGoText: { color: C.onAccent, fontWeight: '700' },
  volume: { position: 'absolute', alignSelf: 'center', top: 70, maxWidth: '86%', backgroundColor: C.surfaceHi, borderRadius: 20, paddingHorizontal: 16, paddingVertical: 8 },
  volumeText: { color: C.text, fontWeight: '600', textAlign: 'center' },
  gone: { color: C.text, fontSize: 17, marginTop: 40, textAlign: 'center' },
  link: { color: C.accent, fontSize: 16, textAlign: 'center', marginTop: 16 },
});
