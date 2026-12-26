import { DarkTheme, Stack, ThemeProvider } from 'expo-router';
import { useEffect } from 'react';
import { AppState, Keyboard, Platform } from 'react-native';
import { NavigationBar, setVisibilityAsync } from 'expo-navigation-bar';
import { StatusBar } from 'expo-status-bar';

import { BoxesProvider } from '@/lib/boxes.tsx';
import { C } from '@/lib/theme.ts';

const theme = {
  ...DarkTheme,
  colors: { ...DarkTheme.colors, background: C.bg, card: C.bg, text: C.text, primary: C.accent, border: C.line },
};

// Android's own buttons at the bottom are out of the way while reely is open
// (a swipe up from the edge shows them for a moment). Android brings them
// back with the keyboard and after another app: put away again.
function useNoAndroidBar() {
  useEffect(() => {
    if (Platform.OS !== 'android') return;
    NavigationBar.setHidden(true);
    // setHidden(true) again does nothing (it's hidden, it thinks): this always asks Android.
    const hide = () => { setVisibilityAsync('hidden').catch(() => {}); };
    const app = AppState.addEventListener('change', (s) => { if (s === 'active') hide(); });
    const keyboard = Keyboard.addListener('keyboardDidHide', hide);
    return () => { app.remove(); keyboard.remove(); };
  }, []);
}

export default function Layout() {
  useNoAndroidBar();
  return (
    <BoxesProvider>
      <ThemeProvider value={theme}>
        <StatusBar style="light" />
        <Stack screenOptions={{ headerStyle: { backgroundColor: C.bg }, headerTintColor: C.text, headerShadowVisible: false, orientation: 'portrait' }}>
          <Stack.Screen name="index" options={{ title: 'reely', headerLargeTitle: true }} />
          <Stack.Screen name="scan" options={{ presentation: 'fullScreenModal', headerShown: false }} />
          <Stack.Screen name="add" options={{ presentation: 'modal', title: 'Add a box' }} />
          <Stack.Screen name="remote/[id]" options={{ headerShown: false, animation: 'none' }} />
          <Stack.Screen name="apps/[id]" options={{ headerShown: false }} />
          <Stack.Screen name="find/[id]" options={{ headerShown: false, animation: 'fade' }} />
          <Stack.Screen name="hands/[id]" options={{ headerShown: false }} />
          <Stack.Screen name="playing/[id]" options={{ presentation: 'modal', headerShown: false }} />
          <Stack.Screen name="library/[id]/index" options={{ headerShown: false, animation: 'none' }} />
          <Stack.Screen name="library/[id]/items/[parent]" options={{ headerShown: false }} />
          <Stack.Screen name="library/[id]/item/[item]" options={{ headerShown: false }} />
          <Stack.Screen name="pad/[id]" options={{ headerShown: false, orientation: 'landscape', animation: 'fade', gestureEnabled: false }} />
        </Stack>
      </ThemeProvider>
    </BoxesProvider>
  );
}
