import { DarkTheme, Stack, ThemeProvider } from 'expo-router';
import { StatusBar } from 'expo-status-bar';

import { BoxesProvider } from '@/lib/boxes.tsx';
import { C } from '@/lib/theme.ts';

const theme = {
  ...DarkTheme,
  colors: { ...DarkTheme.colors, background: C.bg, card: C.bg, text: C.text, primary: C.accent, border: C.line },
};

export default function Layout() {
  return (
    <BoxesProvider>
      <ThemeProvider value={theme}>
        <StatusBar style="light" />
        <Stack screenOptions={{ headerStyle: { backgroundColor: C.bg }, headerTintColor: C.text, headerShadowVisible: false, orientation: 'portrait' }}>
          <Stack.Screen name="index" options={{ title: 'reely', headerLargeTitle: true }} />
          <Stack.Screen name="scan" options={{ presentation: 'fullScreenModal', headerShown: false }} />
          <Stack.Screen name="add" options={{ presentation: 'modal', title: 'Add a box' }} />
          <Stack.Screen name="remote/[id]" options={{ headerShown: false, animation: 'none' }} />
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
