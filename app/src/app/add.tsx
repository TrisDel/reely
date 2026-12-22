// Adding a box by hand: its address and the web page's sign-in (the TV
// shows both: hold OK on the TV tile).

import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { useState } from 'react';
import { ActivityIndicator, KeyboardAvoidingView, Platform, ScrollView, StyleSheet, Text, TextInput } from 'react-native';
import { router, useLocalSearchParams } from 'expo-router';

import { WideButton } from '@/components/ui.tsx';
import { ReelyError } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { normalizeHost } from '@/lib/logic.ts';
import { pairWithPassword } from '@/lib/pairing.ts';
import { C } from '@/lib/theme.ts';

export default function Add() {
  const { bottom } = useSafeAreaInsets();
  const params = useLocalSearchParams<{ host?: string }>();
  const [address, setAddress] = useState(params.host ?? '');
  const [user, setUser] = useState('reely');
  const [password, setPassword] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const { add, setLast } = useBoxes();

  const submit = async () => {
    const host = normalizeHost(address);
    if (!host) { setError('Enter the address the TV shows, like 192.168.1.40:8080'); return; }
    if (!password) { setError('Enter the password the TV shows'); return; }
    setBusy(true);
    setError(null);
    try {
      const box = await pairWithPassword(host, user.trim() || 'reely', password, add);
      setLast(box.id);
      router.dismissAll();
      router.push(`/remote/${box.id}`);
    } catch (e) {
      const err = e as ReelyError;
      setError(err.unreachable ? `Can't reach ${host}. Is the phone on the same network?`
        : err.unpaired ? "That user or password isn't right."
        : err.message);
      setBusy(false);
    }
  };

  return (
    <KeyboardAvoidingView style={{ flex: 1 }} behavior={Platform.OS === 'ios' ? 'padding' : undefined}>
      <ScrollView contentContainerStyle={[styles.page, { paddingBottom: 20 + bottom }]} keyboardShouldPersistTaps="handled">
        <Text style={styles.text}>On the TV, hold OK on the TV tile: it shows the address and the sign-in.</Text>
        <Text style={styles.label}>Address</Text>
        <TextInput
          style={styles.input} value={address} onChangeText={(t) => { setAddress(t); setError(null); }}
          placeholder="192.168.1.40:8080" placeholderTextColor="#5d6168"
          autoCapitalize="none" autoCorrect={false} keyboardType="url" returnKeyType="next"
        />
        <Text style={styles.label}>User</Text>
        <TextInput
          style={styles.input} value={user} onChangeText={setUser}
          autoCapitalize="none" autoCorrect={false}
        />
        <Text style={styles.label}>Password</Text>
        <TextInput
          style={styles.input} value={password} onChangeText={(t) => { setPassword(t); setError(null); }}
          secureTextEntry autoCapitalize="none" autoCorrect={false} returnKeyType="go" onSubmitEditing={submit}
        />
        {error && <Text style={styles.error}>{error}</Text>}
        {busy ? <ActivityIndicator color={C.accent} style={{ marginTop: 20 }} /> : <WideButton primary title="Pair" onPress={submit} />}
      </ScrollView>
    </KeyboardAvoidingView>
  );
}

const styles = StyleSheet.create({
  page: { padding: 20 },
  text: { color: C.dim, fontSize: 15, lineHeight: 21, marginBottom: 10 },
  label: { color: C.dim, fontSize: 13, marginTop: 14, marginBottom: 6 },
  input: { backgroundColor: C.surface, color: C.text, borderRadius: 12, paddingHorizontal: 14, paddingVertical: 12, fontSize: 16 },
  error: { color: C.bad, marginTop: 12, fontSize: 14 },
});
