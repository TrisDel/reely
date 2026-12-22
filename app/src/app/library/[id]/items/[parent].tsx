// A library (or a collection) as a grid of posters, with a filter on top.

import { useCallback, useEffect, useMemo, useState } from 'react';
import { ActivityIndicator, FlatList, StyleSheet, Text, TextInput, useWindowDimensions, View } from 'react-native';
import { useLocalSearchParams } from 'expo-router';
import { SafeAreaView, useSafeAreaInsets } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { openItem, PageHeader, PosterCard } from '@/components/library.tsx';
import { Banner } from '@/components/ui.tsx';
import { api, LibItem, ReelyError } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { C } from '@/lib/theme.ts';

const GAP = 12;

export default function LibraryItems() {
  const { id, parent, title } = useLocalSearchParams<{ id: string; parent: string; title?: string }>();
  const box = useBoxes().get(id);
  const { width } = useWindowDimensions();
  const { bottom } = useSafeAreaInsets();
  const [items, setItems] = useState<LibItem[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [filter, setFilter] = useState('');

  const load = useCallback(async () => {
    if (!box || !parent) return;
    try {
      setItems((await api.libraryItems(box, parent)).items);
      setError(null);
    } catch (e) {
      setError(e instanceof ReelyError ? e.message : String(e));
    }
  }, [box, parent]);
  useEffect(() => {
    if (!box || !parent) return;
    let alive = true;
    api.libraryItems(box, parent)
      .then((r) => { if (alive) { setItems(r.items); setError(null); } })
      .catch((e) => { if (alive) setError(e instanceof ReelyError ? e.message : String(e)); });
    return () => { alive = false; };
  }, [box, parent]);

  const shown = useMemo(() => {
    const f = filter.trim().toLowerCase();
    return !items ? [] : f ? items.filter((i) => i.name.toLowerCase().includes(f)) : items;
  }, [items, filter]);

  if (!box) return null;
  const columns = width >= 600 ? 5 : 3;
  const cardWidth = (width - 32 - GAP * (columns - 1)) / columns;

  return (
    <SafeAreaView style={styles.page} edges={['top', 'left', 'right']}>
      <PageHeader title={title ?? 'Library'} />
      {items && items.length > 12 && (
        <View style={styles.filter}>
          <MaterialIcons name="filter-list" size={20} color={C.dim} />
          <TextInput style={styles.filterInput} value={filter} onChangeText={setFilter}
                     placeholder={`Filter ${items.length} titles`} placeholderTextColor="#5d6168"
                     autoCorrect={false} clearButtonMode="while-editing" />
        </View>
      )}
      {error ? <Banner action={{ title: 'Try again', onPress: load }}>{error}</Banner>
        : !items ? <ActivityIndicator style={{ marginTop: 40 }} color={C.dim} />
        : (
          <FlatList
            data={shown}
            key={columns}
            numColumns={columns}
            keyExtractor={(it) => it.id}
            columnWrapperStyle={{ gap: GAP }}
            contentContainerStyle={{ gap: 18, paddingTop: 8, paddingBottom: 24 + bottom }}
            keyboardShouldPersistTaps="handled"
            initialNumToRender={18}
            ListEmptyComponent={<Text style={styles.note}>{filter ? 'No title matches.' : 'This library is empty.'}</Text>}
            renderItem={({ item }) => <PosterCard box={box} item={item} width={cardWidth} onPress={() => openItem(box, item)} />}
          />
        )}
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingHorizontal: 16 },
  filter: { flexDirection: 'row', alignItems: 'center', gap: 8, backgroundColor: C.surface, borderRadius: 12, paddingHorizontal: 12, marginBottom: 6 },
  filterInput: { flex: 1, color: C.text, fontSize: 16, paddingVertical: 10 },
  note: { color: C.dim, fontSize: 15, marginTop: 30, textAlign: 'center' },
});
