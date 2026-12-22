// What a remote screen keeps up to date: the box's state (polled while the
// app is in front), and the phone's volume buttons turned into the TV's.

import { useCallback, useEffect, useRef, useState } from 'react';
import { AppState } from 'react-native';
import * as Haptics from 'expo-haptics';
import { VolumeManager } from 'react-native-volume-manager';

import { api, Box, ReelyError, RemoteState, UpdateStatus } from './api.ts';
import { VOLUME_HOME, volumeStep } from './logic.ts';

export type Reach = 'ok' | 'unreachable' | 'unpaired' | 'connecting';

/** The box's state, every second while the screen shows (faster while it plays). */
export function useRemoteState(box: Box | undefined, active: boolean) {
  const [state, setState] = useState<RemoteState | null>(null);
  const [reach, setReach] = useState<Reach>('connecting');
  const [foreground, setForeground] = useState(AppState.currentState === 'active');
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const generation = useRef(0);

  useEffect(() => {
    const sub = AppState.addEventListener('change', (s) => setForeground(s === 'active'));
    return () => sub.remove();
  }, []);

  const poll = useCallback(async (gen: number) => {
    if (!box) return;
    let wait = 1000;
    try {
      const s = await api.state(box);
      if (gen !== generation.current) return;
      setState(s);
      setReach('ok');
      if (s.playing && !s.playing.paused) wait = 700;
    } catch (e) {
      if (gen !== generation.current) return;
      const err = e as ReelyError;
      setReach(err.unpaired ? 'unpaired' : 'unreachable');
      wait = err.unpaired ? 5000 : 2000;
    }
    if (gen === generation.current) timer.current = setTimeout(() => poll(gen), wait);
  }, [box]);

  useEffect(() => {
    const gen = ++generation.current;
    if (timer.current) clearTimeout(timer.current);
    if (box && active && foreground) poll(gen);
    return () => {
      generation.current++;
      if (timer.current) clearTimeout(timer.current);
    };
  }, [box, active, foreground, poll]);

  /** Ask again now (after a press that changes what's shown). */
  const refresh = useCallback(() => {
    const gen = ++generation.current;
    if (timer.current) clearTimeout(timer.current);
    poll(gen);
  }, [poll]);

  return { state, setState, reach, refresh };
}

/** The box's updates: every minute while the remote shows, every 2 s while it updates. */
export function useUpdates(box: Box | undefined, active: boolean) {
  const [status, setStatus] = useState<UpdateStatus | null>(null);
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const generation = useRef(0);
  const busy = useRef(false);

  const poll = useCallback(async (gen: number) => {
    if (!box) return;
    let wait = 60000;
    try {
      const s = await api.update(box);
      if (gen !== generation.current) return;
      setStatus(s);
      busy.current = s.state === 'working' || s.state === 'checking';
      if (busy.current) wait = 2000;
    } catch {
      // While reely restarts with its new version the box doesn't answer for a bit.
      if (gen !== generation.current) return;
      wait = busy.current ? 3000 : 60000;
    }
    if (gen === generation.current) timer.current = setTimeout(() => poll(gen), wait);
  }, [box]);

  useEffect(() => {
    const gen = ++generation.current;
    if (timer.current) clearTimeout(timer.current);
    if (box && active) poll(gen);
    return () => {
      generation.current++;
      if (timer.current) clearTimeout(timer.current);
    };
  }, [box, active, poll]);

  const act = useCallback(async (action: 'install' | 'restart' | 'check') => {
    if (!box) return;
    await api.updateAction(box, action);
    busy.current = true;
    setStatus((s) => (s ? {
      ...s, state: action === 'check' ? 'checking' : 'working', percent: 0,
      step: action === 'restart' ? 'restarting' : 'downloading', reboot: false,
    } : s));
    const gen = ++generation.current;
    if (timer.current) clearTimeout(timer.current);
    timer.current = setTimeout(() => poll(gen), 1500);
  }, [box, poll]);

  return { status, act };
}

/**
 * The phone's volume buttons work the TV's volume while the remote shows:
 * the phone's own volume is held at the middle (its volume bar hidden), and
 * each press is a step for the TV.
 */
export function useVolumeButtons(enabled: boolean, onStep: (delta: number) => void) {
  const onStepRef = useRef(onStep);
  onStepRef.current = onStep;

  useEffect(() => {
    if (!enabled) return;
    let alive = true;
    let resetting = false;
    const setup = async () => {
      try {
        await VolumeManager.enable(true, true);   // iOS: an audio session, so presses are seen
        await VolumeManager.showNativeVolumeUI({ enabled: false });
        await VolumeManager.setVolume(VOLUME_HOME, { showUI: false });
      } catch {
        // Not available (simulator, web): the on-screen buttons still work.
      }
    };
    setup();
    const sub = VolumeManager.addVolumeListener(({ volume }) => {
      if (!alive || resetting) return;
      const step = volumeStep(volume);
      if (step === 0) return;
      onStepRef.current(step * 5);
      Haptics.selectionAsync().catch(() => {});
      resetting = true;
      VolumeManager.setVolume(VOLUME_HOME, { showUI: false })
        .catch(() => {})
        .finally(() => { setTimeout(() => { resetting = false; }, 120); });
    });
    return () => {
      alive = false;
      sub.remove();
      VolumeManager.showNativeVolumeUI({ enabled: true }).catch(() => {});
    };
  }, [enabled]);
}

/** A short tap of feedback, as a remote button gives. */
export function tick(strong = false) {
  (strong
    ? Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Medium)
    : Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Light)
  ).catch(() => {});
}
