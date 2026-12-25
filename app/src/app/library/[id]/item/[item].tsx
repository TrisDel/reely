// A film, a series or an episode: what it is, Play on the TV (resume or
// from the beginning), watched and favourite, and for a series its seasons
// and episodes (an episode plays on a tap). After Play: the remote.

import { useCallback, useEffect, useState } from 'react';
import {
  ActivityIndicator, Alert, FlatList, Linking, Pressable, RefreshControl, ScrollView, StyleSheet, Text, View,
} from 'react-native';
import { router, useLocalSearchParams } from 'expo-router';
import { SafeAreaView, useSafeAreaInsets } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { PageHeader, Picture } from '@/components/library.tsx';
import { Banner } from '@/components/ui.tsx';
import { api, Box, LibDetails, LibItem, ReelyError } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { tick } from '@/lib/hooks.ts';
import { endsAt, episodeLine, factsLine, playLabel } from '@/lib/logic.ts';
import { C } from '@/lib/theme.ts';

export default function LibraryItem() {
  const { id, item: itemId } = useLocalSearchParams<{ id: string; item: string }>();
  const box = useBoxes().get(id);
  const { bottom } = useSafeAreaInsets();
  const [d, setD] = useState<LibDetails | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [season, setSeason] = useState<number | undefined>(undefined);
  const [loadingSeason, setLoadingSeason] = useState(false);
  const [refreshing, setRefreshing] = useState(false);
  const [opening, setOpening] = useState(false);

  const load = useCallback(async (s?: number) => {
    if (!box || !itemId) return;
    try {
      setD(await api.libraryItem(box, itemId, s));
      setError(null);
    } catch (e) {
      setError(e instanceof ReelyError ? e.message : String(e));
    }
  }, [box, itemId]);
  useEffect(() => {
    if (!box || !itemId) return;
    let alive = true;
    api.libraryItem(box, itemId)
      .then((r) => { if (alive) { setD(r); setError(null); } })
      .catch((e) => { if (alive) setError(e instanceof ReelyError ? e.message : String(e)); });
    return () => { alive = false; };
  }, [box, itemId]);

  if (!box) return null;

  const pickSeason = async (index: number) => {
    tick();
    setSeason(index);
    setLoadingSeason(true);
    await load(index);
    setLoadingSeason(false);
  };

  const play = (target: LibItem, fromStart = false) => {
    tick();
    api.playOnTv(box, target.id, fromStart)
      .then(() => router.navigate(`/remote/${box.id}`))
      .catch((e) => Alert.alert("Couldn't play it", e instanceof ReelyError ? e.message : String(e)));
  };

  // In the phone's browser, from where it was left.
  const watchHere = (target: LibItem) => {
    tick();
    setOpening(true);
    api.watchHere(box, { id: target.id })
      .then((url) => Linking.openURL(url))
      .catch((e) => Alert.alert("Couldn't play it here", e instanceof ReelyError ? e.message : String(e)))
      .finally(() => setOpening(false));
  };

  const toggle = async (what: 'played' | 'favorite') => {
    if (!d) return;
    tick();
    const on = !d.item[what];
    setD({ ...d, item: { ...d.item, [what]: on } });   // at once; the server follows
    try {
      await (what === 'played' ? api.setPlayed(box, d.item.id, on) : api.setFavorite(box, d.item.id, on));
      if (what === 'played') load(season);
    } catch {
      setD({ ...d });
    }
  };

  const it = d?.item;
  const series = it?.type === 'Series';
  const next = series ? (d?.nextUp ?? d?.episodes?.find((e) => !e.played) ?? d?.episodes?.[0]) : it;
  const facts = it ? factsLine(it) : '';
  const ends = it && !series ? endsAt(it) : '';

  return (
    <SafeAreaView style={styles.page} edges={['top', 'left', 'right']}>
      <PageHeader title={it?.type === 'Episode' ? it.name : ''} />
      {error ? <Banner action={{ title: 'Try again', onPress: () => load(season) }}>{error}</Banner>
        : !it ? <ActivityIndicator style={{ marginTop: 40 }} color={C.dim} />
        : (
          <ScrollView
            contentContainerStyle={{ paddingBottom: 30 + bottom }}
            refreshControl={<RefreshControl refreshing={refreshing} tintColor={C.dim}
                                            onRefresh={async () => { setRefreshing(true); await load(season); setRefreshing(false); }} />}
          >
            <View style={styles.top}>
              <Picture box={box} pic={it.type === 'Episode' ? (it.thumb ?? it.poster) : (it.poster ?? it.thumb)}
                       width={it.type === 'Episode' ? 160 : 110} height={it.type === 'Episode' ? 90 : 165} />
              <View style={{ flex: 1, minWidth: 0 }}>
                <Text style={styles.name}>{it.type === 'Episode' ? it.title : it.name}</Text>
                {it.type === 'Episode' && it.subtitle ? <Text style={styles.facts}>{it.subtitle}</Text> : null}
                {facts ? <Text style={styles.facts}>{facts}</Text> : null}
                {it.badges?.length ? <Text style={styles.badges}>{it.badges.join(' · ')}</Text> : null}
                {ends ? <Text style={styles.facts}>{ends}</Text> : null}
                {series && it.unplayedCount ? <Text style={styles.facts}>{it.unplayedCount} unwatched</Text> : null}
              </View>
            </View>

            {it.overview ? <Text style={styles.overview}>{it.overview}</Text> : null}

            {next && next.playable && (
              <Pressable style={({ pressed }) => [styles.play, pressed && { opacity: 0.8 }]} onPress={() => play(next)}>
                <MaterialIcons name="play-arrow" size={24} color={C.onAccent} />
                <Text style={styles.playText}>{playLabel(next)} on TV</Text>
              </Pressable>
            )}
            {next && next.playable && (
              <Pressable style={({ pressed }) => [styles.second, pressed && { backgroundColor: C.surfaceHi }]}
                         disabled={opening} onPress={() => watchHere(next)}>
                {opening ? <ActivityIndicator color={C.dim} /> : <MaterialIcons name="smartphone" size={20} color={C.text} />}
                <Text style={styles.secondText}>Watch here</Text>
              </Pressable>
            )}
            {next && !series && next.resumeSeconds > 5 && (
              <Pressable style={({ pressed }) => [styles.second, pressed && { backgroundColor: C.surfaceHi }]} onPress={() => play(next, true)}>
                <Text style={styles.secondText}>From the beginning</Text>
              </Pressable>
            )}
            <View style={styles.pair}>
              <Pressable style={({ pressed }) => [styles.second, styles.half, pressed && { backgroundColor: C.surfaceHi }]}
                         onPress={() => toggle('played')} accessibilityState={{ checked: it.played }}>
                <MaterialIcons name={it.played ? 'check-circle' : 'radio-button-unchecked'} size={18} color={it.played ? C.ok : C.dim} />
                <Text style={styles.secondText}>Watched</Text>
              </Pressable>
              <Pressable style={({ pressed }) => [styles.second, styles.half, pressed && { backgroundColor: C.surfaceHi }]}
                         onPress={() => toggle('favorite')} accessibilityState={{ checked: it.favorite }}>
                <MaterialIcons name={it.favorite ? 'favorite' : 'favorite-border'} size={18} color={it.favorite ? C.accent : C.dim} />
                <Text style={styles.secondText}>Favourite</Text>
              </Pressable>
            </View>

            {series && d?.seasons && d.seasons.length > 0 && (
              <>
                <FlatList
                  horizontal
                  data={d.seasons}
                  keyExtractor={(s) => s.id}
                  showsHorizontalScrollIndicator={false}
                  style={{ marginTop: 22 }}
                  contentContainerStyle={{ gap: 8 }}
                  renderItem={({ item: s, index }) => {
                    const on = index === (d.seasonIndex ?? 0);
                    return (
                      <Pressable style={[styles.chip, on && styles.chipOn]} onPress={() => !on && pickSeason(index)}>
                        <Text style={[styles.chipText, on && { color: C.bg }]}>{s.name}</Text>
                      </Pressable>
                    );
                  }}
                />
                {loadingSeason ? <ActivityIndicator style={{ marginTop: 20 }} color={C.dim} /> : (
                  <View style={{ marginTop: 12, gap: 12 }}>
                    {(d.episodes ?? []).map((e) => (
                      <Episode key={e.id} box={box} e={e} onPress={() => play(e)} />
                    ))}
                  </View>
                )}
              </>
            )}

            {d?.people && d.people.length > 0 && (
              <>
                <Text style={styles.section}>Cast & crew</Text>
                <FlatList
                  horizontal
                  data={d.people}
                  keyExtractor={(p, i) => p.id + i}
                  showsHorizontalScrollIndicator={false}
                  contentContainerStyle={{ gap: 14 }}
                  renderItem={({ item: p }) => (
                    <View style={{ width: 72, alignItems: 'center' }}>
                      <Picture box={box} pic={p.poster} width={60} height={60} radius={30} icon="person" />
                      <Text style={styles.person} numberOfLines={2}>{p.name}</Text>
                      {p.subtitle ? <Text style={styles.role} numberOfLines={1}>{p.subtitle}</Text> : null}
                    </View>
                  )}
                />
              </>
            )}
          </ScrollView>
        )}
    </SafeAreaView>
  );
}

function Episode({ box, e, onPress }: { box: Box; e: LibItem; onPress: () => void }) {
  return (
    <Pressable style={({ pressed }) => [styles.episode, pressed && { opacity: 0.7 }]} onPress={onPress}
               accessibilityLabel={`Play episode ${e.index ?? ''} ${e.title} on the TV`}>
      <Picture box={box} pic={e.thumb ?? e.poster} width={128} height={72} radius={8} progress={e.progress} />
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={styles.epTitle} numberOfLines={2}>{e.index !== undefined ? `${e.index} · ` : ''}{e.title || e.name}</Text>
        <Text style={[styles.epLine, e.played && { color: C.ok }]}>{episodeLine(e)}</Text>
      </View>
      <MaterialIcons name="play-circle-outline" size={26} color={C.dim} />
    </Pressable>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingHorizontal: 16 },
  top: { flexDirection: 'row', gap: 14, marginTop: 6 },
  name: { color: C.text, fontSize: 22, fontWeight: '700' },
  facts: { color: C.dim, fontSize: 14, marginTop: 4 },
  badges: { color: C.accent, fontSize: 13, marginTop: 6, fontWeight: '500' },
  overview: { color: '#c5c8cd', fontSize: 15, lineHeight: 22, marginTop: 16 },
  play: {
    flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: 6, backgroundColor: C.accent,
    borderRadius: 14, paddingVertical: 14, marginTop: 18,
  },
  playText: { color: C.onAccent, fontSize: 17, fontWeight: '700' },
  second: {
    flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: 8, backgroundColor: C.surface,
    borderRadius: 14, paddingVertical: 13, marginTop: 10,
  },
  secondText: { color: C.text, fontSize: 15, fontWeight: '500' },
  pair: { flexDirection: 'row', gap: 10 },
  half: { flex: 1 },
  chip: { paddingHorizontal: 14, paddingVertical: 8, borderRadius: 18, backgroundColor: C.surface },
  chipOn: { backgroundColor: C.text },
  chipText: { color: C.text, fontSize: 14, fontWeight: '600' },
  episode: { flexDirection: 'row', alignItems: 'center', gap: 12 },
  epTitle: { color: C.text, fontSize: 15, fontWeight: '500' },
  epLine: { color: C.dim, fontSize: 13, marginTop: 3 },
  section: { color: C.text, fontSize: 18, fontWeight: '600', marginTop: 26, marginBottom: 12 },
  person: { color: C.text, fontSize: 12, textAlign: 'center', marginTop: 6 },
  role: { color: C.dim, fontSize: 11, textAlign: 'center' },
});
