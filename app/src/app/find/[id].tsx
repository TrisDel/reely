// Searching every app of the box at once: what each finds, under its own
// tile. Tap something and it opens on the TV; "See all" opens that app's own
// search there. The TV itself shows nothing until then.

import { useEffect, useRef, useState } from 'react';
import { ActivityIndicator, Image, Keyboard, Pressable, ScrollView, StyleSheet, Text, TextInput, View } from 'react-native';
import { router, useLocalSearchParams } from 'expo-router';
import { SafeAreaView } from 'react-native-safe-area-context';
import { MaterialIcons } from '@expo/vector-icons';

import { api, appIconSource, Box, FoundIn, FoundItem, foundPicture, ReelyError, SearchApp } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { tick, useFind } from '@/lib/hooks.ts';
import { C } from '@/lib/theme.ts';

const FEW = 3;   // of each app; "more" shows the rest here

export default function Find() {
  const { id } = useLocalSearchParams<{ id: string }>();
  const { get } = useBoxes();
  const box = get(id);
  const [query, setQuery] = useState('');
  const { apps, found, searching, error } = useFind(box, query);
  const [note, setNote] = useState<string | null>(null);
  const noteTimer = useRef<ReturnType<typeof setTimeout> | null>(null);
  useEffect(() => () => { if (noteTimer.current) clearTimeout(noteTimer.current); }, []);

  if (!box) return <SafeAreaView style={styles.page} />;
  const text = query.trim();
  const say = (t: string) => {
    setNote(t);
    if (noteTimer.current) clearTimeout(noteTimer.current);
    noteTimer.current = setTimeout(() => setNote(null), 2500);
  };
  const onTv = (doing: Promise<unknown>, what: string) => {
    tick(true);
    Keyboard.dismiss();
    doing.then(() => say(`${what} is on the TV`)).catch((e) => say(e instanceof ReelyError ? e.message : String(e)));
  };
  const shown = apps.filter((a) => {
    const f = found[a.key];
    return f && (f.items.length > 0 || f.error || (a.slow && f.waiting));
  });

  return (
    <SafeAreaView style={styles.page} edges={['top', 'left', 'right']}>
      <View style={styles.top}>
        <Pressable hitSlop={12} accessibilityLabel="Back"
                   onPress={() => (router.canGoBack() ? router.back() : router.replace(`/remote/${box.id}`))}>
          <MaterialIcons name="arrow-back-ios-new" size={22} color={C.text} />
        </Pressable>
        <View style={styles.field}>
          <MaterialIcons name="search" size={20} color={C.dim} />
          <TextInput
            style={styles.input}
            value={query}
            onChangeText={setQuery}
            placeholder="Search everything"
            placeholderTextColor="#5d6168"
            autoFocus
            autoCapitalize="none"
            autoCorrect={false}
            returnKeyType="search"
            maxLength={100}
          />
          {searching ? <ActivityIndicator size="small" color={C.dim} /> : query ? (
            <Pressable hitSlop={10} onPress={() => setQuery('')} accessibilityLabel="Clear the search">
              <MaterialIcons name="close" size={20} color={C.dim} />
            </Pressable>
          ) : null}
        </View>
      </View>
      <ScrollView keyboardShouldPersistTaps="handled" keyboardDismissMode="on-drag" contentContainerStyle={{ paddingBottom: 40 }}>
        {shown.map((a) => (
          <Section key={a.key} box={box} app={a} found={found[a.key]}
                   onOpen={(item) => onTv(api.openFound(box, item.id), item.title)}
                   onAll={() => onTv(api.searchOnTv(box, a.key, text), a.name)} />
        ))}
        {shown.length === 0 && !searching && (
          <Text style={styles.empty}>
            {error ?? (text ? `Nothing found for “${text}”` : 'Films, shows, videos, music and games, all at once')}
          </Text>
        )}
      </ScrollView>
      {note && <View style={styles.note}><Text style={styles.noteText}>{note}</Text></View>}
    </SafeAreaView>
  );
}

function Section({ box, app, found, onOpen, onAll }: {
  box: Box; app: SearchApp; found: FoundIn; onOpen: (item: FoundItem) => void; onAll: () => void;
}) {
  const [more, setMore] = useState(false);
  const items = more ? found.items : found.items.slice(0, FEW);
  return (
    <View style={styles.section}>
      <View style={styles.head}>
        <Image source={appIconSource(box, app.key, 'find')} style={styles.tile} />
        <Text style={styles.app}>{app.name}</Text>
        <Text style={styles.about} numberOfLines={1}>
          {found.waiting && app.slow ? 'Searching…' : found.error ?? found.summary}
        </Text>
        {app.hasAll && found.items.length > 0 && (
          <Pressable hitSlop={10} onPress={onAll} accessibilityLabel={`See all in ${app.name}, on the TV`}>
            <Text style={styles.all}>See all</Text>
          </Pressable>
        )}
      </View>
      {items.map((item) => (
        <Pressable key={item.id} onPress={() => onOpen(item)} accessibilityLabel={`${item.title}, open on the TV`}
                   style={({ pressed }) => [styles.row, { opacity: found.waiting ? 0.5 : 1 }, pressed && styles.pressed]}>
          <FoundPicture box={box} item={item} />
          <View style={{ flex: 1, minWidth: 0 }}>
            <Text style={styles.name} numberOfLines={1}>{item.title}</Text>
            {item.sub ? <Text style={styles.sub} numberOfLines={1}>{item.sub}</Text> : null}
          </View>
        </Pressable>
      ))}
      {!more && found.items.length > FEW && (
        <Pressable onPress={() => setMore(true)} hitSlop={6} style={styles.moreRow}>
          <Text style={styles.more}>{found.items.length - FEW} more</Text>
          <MaterialIcons name="expand-more" size={18} color={C.dim} />
        </Pressable>
      )}
    </View>
  );
}

function FoundPicture({ box, item }: { box: Box; item: FoundItem }) {
  const [failed, setFailed] = useState(false);
  const width = item.shape === 'wide' ? 80 : 46, height = item.shape === 'poster' ? 66 : 46;
  return (
    <View style={[styles.pic, { width, height }]}>
      {item.pic && !failed
        ? <Image source={foundPicture(box, item.pic)} style={{ width, height }} resizeMode="cover" onError={() => setFailed(true)} />
        : <Text style={styles.letter}>{item.title.slice(0, 1).toUpperCase()}</Text>}
    </View>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: C.bg, paddingHorizontal: 16 },
  top: { flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 10 },
  field: {
    flex: 1, flexDirection: 'row', alignItems: 'center', gap: 8, backgroundColor: C.surface, borderRadius: 24,
    paddingHorizontal: 14, borderWidth: 1, borderColor: C.accent,
  },
  input: { flex: 1, color: C.text, fontSize: 17, paddingVertical: 11 },
  section: { marginTop: 14 },
  head: { flexDirection: 'row', alignItems: 'center', gap: 10, marginBottom: 4 },
  tile: { width: 42, height: 26, borderRadius: 6 },
  app: { color: C.text, fontSize: 16, fontWeight: '600' },
  about: { flex: 1, color: C.dim, fontSize: 13 },
  all: { color: C.accent, fontSize: 14, fontWeight: '600' },
  row: { flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 6 },
  pressed: { opacity: 0.6 },
  pic: { borderRadius: 8, backgroundColor: C.surfaceHi, overflow: 'hidden', alignItems: 'center', justifyContent: 'center' },
  letter: { color: C.dim, fontSize: 18, fontWeight: '600' },
  name: { color: C.text, fontSize: 16 },
  sub: { color: C.dim, fontSize: 13, marginTop: 1 },
  moreRow: { flexDirection: 'row', alignItems: 'center', gap: 2, paddingVertical: 6 },
  more: { color: C.dim, fontSize: 14 },
  empty: { color: C.dim, textAlign: 'center', marginTop: 40, fontSize: 15, lineHeight: 21, paddingHorizontal: 20 },
  note: { position: 'absolute', alignSelf: 'center', bottom: 40, maxWidth: '86%', backgroundColor: C.surfaceHi, borderRadius: 20, paddingHorizontal: 16, paddingVertical: 8 },
  noteText: { color: C.text, fontWeight: '600', textAlign: 'center' },
});
