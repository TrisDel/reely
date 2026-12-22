// The library on the phone: search on top, then the TV's home rows
// (Continue watching, Next up, the libraries). Everything opens here;
// Play plays on the TV.

import { useCallback, useEffect, useState } from 'react';
import {
  ActivityIndicator, FlatList, Pressable, RefreshControl, ScrollView, StyleSheet, Text, TextInput, View,
} from 'react-native';
import { router, useLocalSearchParams } from 'expo-router';
import { SafeAreaView } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { BoxTabs, openItem, PosterCard, WideCard } from '@/components/library.tsx';
import { Banner } from '@/components/ui.tsx';
import { api, Box, LibItem, LibRow, LibSearch, ReelyError } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { C } from '@/lib/theme.ts';

export default function Library() {
  const { id } = useLocalSearchParams<{ id: string }>();
  const box = useBoxes().get(id);
  const [rows, setRows] = useState<LibRow[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [refreshing, setRefreshing] = useState(false);
  const [query, setQuery] = useState('');
  // Results with the text they're for: "searching" is a text without its results yet.
  const [found, setFound] = useState<{ text: string; results: LibSearch } | null>(null);

  const load = useCallback(async () => {
    if (!box) return;
    try {
      setRows((await api.libraryHome(box)).rows);
      setError(null);
    } catch (e) {
      setError(e instanceof ReelyError ? e.message : String(e));
    }
  }, [box]);

  useEffect(() => {
    if (!box) return;
    let alive = true;
    api.libraryHome(box)
      .then((r) => { if (alive) { setRows(r.rows); setError(null); } })
      .catch((e) => { if (alive) setError(e instanceof ReelyError ? e.message : String(e)); });
    return () => { alive = false; };
  }, [box]);

  // Search as you type (a moment after the last letter).
  const text = query.trim();
  const searchingOn = text.length >= 2;
  const searching = searchingOn && found?.text !== text;
  useEffect(() => {
    if (!box || !searchingOn) return;
    let alive = true;
    const t = setTimeout(() => {
      api.librarySearch(box, text)
        .then((results) => { if (alive) setFound({ text, results }); })
        .catch(() => { if (alive) setFound({ text, results: { movies: [], shows: [], episodes: [] } }); });
    }, 300);
    return () => { alive = false; clearTimeout(t); };
  }, [text, searchingOn, box]);
  const shownSearch = found && searchingOn ? found.results : null;

  if (!box) return null;

  const results = shownSearch ? [
    { title: 'Films', items: shownSearch.movies },
    { title: 'Series', items: shownSearch.shows },
    { title: 'Episodes', items: shownSearch.episodes },
  ].filter((s) => s.items.length > 0) : [];

  return (
    <SafeAreaView style={styles.page} edges={['top', 'left', 'right']}>
      <View style={styles.head}>
        <Text style={styles.title}>Library</Text>
        <Pressable onPress={() => router.navigate('/')} hitSlop={10} style={styles.boxName} accessibilityLabel="Switch box">
          <Text style={styles.boxText} numberOfLines={1}>{box.name}</Text>
          <MaterialIcons name="expand-more" size={20} color={C.dim} />
        </Pressable>
      </View>
      <View style={styles.search}>
        <MaterialIcons name="search" size={20} color={C.dim} />
        <TextInput
          style={styles.searchInput}
          value={query}
          onChangeText={setQuery}
          placeholder="Films, series, episodes"
          placeholderTextColor="#5d6168"
          autoCorrect={false}
          returnKeyType="search"
          clearButtonMode="while-editing"
        />
        {searching ? <ActivityIndicator size="small" color={C.dim} /> : query ? (
          <Pressable hitSlop={10} onPress={() => setQuery('')} accessibilityLabel="Clear the search">
            <MaterialIcons name="close" size={20} color={C.dim} />
          </Pressable>
        ) : null}
      </View>

      <ScrollView
        style={{ flex: 1 }}
        contentContainerStyle={{ paddingBottom: 24 }}
        keyboardShouldPersistTaps="handled"
        refreshControl={<RefreshControl refreshing={refreshing} tintColor={C.dim}
                                        onRefresh={async () => { setRefreshing(true); await load(); setRefreshing(false); }} />}
      >
        {searchingOn ? (
          shownSearch && results.length === 0 && !searching
            ? <Text style={styles.note}>Nothing found for “{text}”.</Text>
            : results.map((s) => (
              <View key={s.title}>
                <Text style={styles.rowTitle}>{s.title}</Text>
                {s.title === 'Episodes'
                  ? <Shelf box={box} items={s.items} wide />
                  : <Shelf box={box} items={s.items} />}
              </View>
            ))
        ) : error ? (
          <Banner action={{ title: 'Try again', onPress: load }}>{error}</Banner>
        ) : !rows ? (
          <ActivityIndicator style={{ marginTop: 40 }} color={C.dim} />
        ) : rows.length === 0 ? (
          <Text style={styles.note}>Nothing here yet. Is the TV signed in to your server?</Text>
        ) : rows.map((row) => (
          <View key={row.title}>
            <Text style={styles.rowTitle}>{row.title}</Text>
            {row.kind === 'libraries' ? (
              <View style={styles.libraries}>
                {row.items.map((lib) => (
                  <Pressable key={lib.id} style={({ pressed }) => [styles.library, pressed && { backgroundColor: C.surfaceHi }]}
                             onPress={() => openItem(box, lib)}>
                    <MaterialIcons name={lib.collectionType === 'tvshows' ? 'tv' : lib.collectionType === 'movies' ? 'movie' : 'folder'}
                                   size={20} color={C.accent} />
                    <Text style={styles.libraryText} numberOfLines={1}>{lib.name}</Text>
                  </Pressable>
                ))}
              </View>
            ) : <Shelf box={box} items={row.items} wide={row.kind === 'landscape'} />}
          </View>
        ))}
      </ScrollView>
      <BoxTabs boxId={box.id} current="library" style={{ marginLeft: -16 }} />
    </SafeAreaView>
  );
}

function Shelf({ box, items, wide }: { box: Box; items: LibItem[]; wide?: boolean }) {
  return (
    <FlatList
      horizontal
      data={items}
      keyExtractor={(it) => it.id}
      showsHorizontalScrollIndicator={false}
      contentContainerStyle={{ gap: 12, paddingRight: 16 }}
      renderItem={({ item }) => wide
        ? <WideCard box={box} item={item} width={220} onPress={() => openItem(box, item)} />
        : <PosterCard box={box} item={item} width={112} onPress={() => openItem(box, item)} />}
    />
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingLeft: 16 },
  head: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', paddingRight: 16, paddingTop: 10 },
  title: { color: C.text, fontSize: 28, fontWeight: '700' },
  boxName: { flexDirection: 'row', alignItems: 'center', gap: 2, maxWidth: '50%' },
  boxText: { color: C.dim, fontSize: 15 },
  search: {
    flexDirection: 'row', alignItems: 'center', gap: 8, backgroundColor: C.surface, borderRadius: 12,
    paddingHorizontal: 12, marginTop: 12, marginRight: 16, marginBottom: 4,
  },
  searchInput: { flex: 1, color: C.text, fontSize: 16, paddingVertical: 11 },
  rowTitle: { color: C.text, fontSize: 18, fontWeight: '600', marginTop: 20, marginBottom: 10 },
  note: { color: C.dim, fontSize: 15, marginTop: 30, marginRight: 16, textAlign: 'center' },
  libraries: { flexDirection: 'row', flexWrap: 'wrap', gap: 10, paddingRight: 16 },
  library: {
    flexBasis: '47%', flexGrow: 1, flexDirection: 'row', alignItems: 'center', gap: 10, backgroundColor: C.surface,
    borderRadius: 12, paddingHorizontal: 14, paddingVertical: 14,
  },
  libraryText: { color: C.text, fontSize: 15, fontWeight: '500', flexShrink: 1 },
});
