// Scanning the TV's "Connect a phone" code: the address and a pairing code,
// so no password is typed.

import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { useRef, useState } from 'react';
import { ActivityIndicator, StyleSheet, Text, View } from 'react-native';
import { CameraView, useCameraPermissions } from 'expo-camera';
import { router } from 'expo-router';
import * as Haptics from 'expo-haptics';

import { WideButton } from '@/components/ui.tsx';
import { ReelyError } from '@/lib/api.ts';
import { useBoxes } from '@/lib/boxes.tsx';
import { parsePairingQr } from '@/lib/logic.ts';
import { pairWithCode } from '@/lib/pairing.ts';
import { C } from '@/lib/theme.ts';

export default function Scan() {
  const [permission, requestPermission] = useCameraPermissions();
  const insets = useSafeAreaInsets();
  const [message, setMessage] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const handled = useRef<string | null>(null);
  const { add, setLast } = useBoxes();

  const onScanned = async ({ data }: { data: string }) => {
    if (busy || handled.current === data) return;
    handled.current = data;
    const pairing = parsePairingQr(data);
    if (!pairing) {
      setMessage(/^https?:\/\//.test(data)
        ? "That's the web page's code without a pairing code: on the TV, hold OK on the TV tile."
        : "That isn't a reely code.");
      setTimeout(() => { handled.current = null; }, 2500);
      return;
    }
    setBusy(true);
    setMessage(null);
    Haptics.notificationAsync(Haptics.NotificationFeedbackType.Success).catch(() => {});
    try {
      const box = await pairWithCode(pairing.host, pairing.code, add);
      setLast(box.id);
      router.dismissAll();
      router.push(`/remote/${box.id}`);
    } catch (e) {
      const err = e as ReelyError;
      setMessage(err.unreachable ? `Can't reach ${pairing.host}: is the phone on the same network as the box?`
        : err.unpaired ? 'The code on the TV has changed: scan it again.'
        : `Pairing failed: ${err.message}`);
      setBusy(false);
      setTimeout(() => { handled.current = null; }, 1500);
    }
  };

  if (!permission) return <View style={styles.page} />;
  if (!permission.granted) {
    return (
      <View style={[styles.page, styles.center]}>
        <Text style={styles.title}>Scan the code on the TV</Text>
        <Text style={styles.text}>reely needs the camera for this, only while you scan.</Text>
        <WideButton primary title="Allow the camera" onPress={requestPermission} />
        <WideButton title="Cancel" onPress={() => router.back()} />
      </View>
    );
  }

  return (
    <View style={styles.page}>
      <CameraView
        style={StyleSheet.absoluteFill}
        facing="back"
        barcodeScannerSettings={{ barcodeTypes: ['qr'] }}
        onBarcodeScanned={busy ? undefined : onScanned}
      />
      <View style={[styles.overlay, { paddingTop: 40 + insets.top, paddingBottom: 24 + insets.bottom }]} pointerEvents="box-none">
        <Text style={styles.title}>Scan the TV's code</Text>
        <View style={styles.frame} />
        <View style={styles.bottom}>
          {busy ? <ActivityIndicator color={C.accent} /> : null}
          <Text style={[styles.text, message ? { color: C.warn } : null]}>
            {busy ? 'Pairing…' : message ?? 'On the TV: hold OK on the TV tile.\nThe code pairs this phone; no password needed.'}
          </Text>
          <WideButton title="Cancel" onPress={() => router.back()} />
        </View>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  page: { flex: 1, backgroundColor: '#000' },
  center: { justifyContent: 'center', padding: 24, backgroundColor: C.bg },
  overlay: { flex: 1, alignItems: 'center', justifyContent: 'space-between', paddingHorizontal: 24 },
  title: { color: '#fff', fontSize: 20, fontWeight: '600', textAlign: 'center', marginBottom: 12 },
  frame: { width: 240, height: 240, borderWidth: 3, borderColor: C.accent, borderRadius: 28 },
  bottom: { alignSelf: 'stretch', gap: 8 },
  text: { color: '#d6d8dc', textAlign: 'center', fontSize: 15, lineHeight: 21 },
});
