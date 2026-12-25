// What a remote screen keeps up to date: the box's state (polled while the
// app is in front), and the phone's volume buttons turned into the TV's.

import { useCallback, useEffect, useRef, useState } from 'react';
import { AppState } from 'react-native';
import * as Haptics from 'expo-haptics';
import { VolumeManager } from 'react-native-volume-manager';

import { api, Box, FoundIn, ReelyError, RemoteState, SearchApp, TvApp, UpdateStatus } from './api.ts';
import { VOLUME_HOME, volumeStep } from './logic.ts';

export type Reach = 'ok' | 'unreachable' | 'unpaired' | 'connecting';

/** The box's state, every second while the screen shows (faster while it plays). */
export function useRemoteState(box: Box | undefined, active: boolean) {
  const [state, setState] = useState<RemoteState | null>(null);
  const [reach, setReach] = useState<Reach>('connecting');
  const [foreground, setForeground] = useState(AppState.currentState === 'active');
  const [nudge, setNudge] = useState(0);   // bumped to ask again now

  useEffect(() => {
    const sub = AppState.addEventListener('change', (s) => setForeground(s === 'active'));
    return () => sub.remove();
  }, []);

  useEffect(() => {
    if (!box || !active || !foreground) return;
    let alive = true;
    let timer: ReturnType<typeof setTimeout> | undefined;
    const ask = async () => {
      let wait = 1000;
      try {
        const s = await api.state(box);
        if (!alive) return;
        setState(s);
        setReach('ok');
        if (s.playing && !s.playing.paused) wait = 700;
      } catch (e) {
        if (!alive) return;
        const err = e as ReelyError;
        setReach(err.unpaired ? 'unpaired' : 'unreachable');
        wait = err.unpaired ? 5000 : 2000;
      }
      if (alive) timer = setTimeout(ask, wait);
    };
    ask();
    return () => {
      alive = false;
      if (timer) clearTimeout(timer);
    };
  }, [box, active, foreground, nudge]);

  /** Ask again now (after a press that changes what's shown). */
  const refresh = useCallback(() => setNudge((n) => n + 1), []);

  return { state, setState, reach, refresh };
}

/** The TV's tiles: when the screen shows, and now and then. [] on an older box. */
export function useTvApps(box: Box | undefined, active: boolean) {
  const [apps, setApps] = useState<TvApp[]>([]);
  useEffect(() => {
    if (!box || !active) return;
    let alive = true;
    const ask = () => api.apps(box).then((a) => { if (alive) setApps(a); })
      .catch((e: ReelyError) => { if (alive && e.status === 404) setApps([]); });
    ask();
    const timer = setInterval(ask, 15000);
    return () => { alive = false; clearInterval(timer); };
  }, [box, active]);
  return apps;
}

/** Whether the box can search everything (0.32 and later). */
export function useCanFind(box: Box | undefined, active: boolean) {
  const [can, setCan] = useState(false);
  useEffect(() => {
    if (!box || !active) return;
    let alive = true;
    api.searchApps(box).then((a) => { if (alive) setCan(a.length > 0); })
      .catch((e: ReelyError) => { if (alive && e.status > 0) setCan(false); });
    return () => { alive = false; };
  }, [box, active]);
  return can;
}

/**
 * Asks every app of the box by itself, a moment after the last letter (the
 * ones that ask the internet a longer moment): each fills in when it's ready.
 */
export function useFind(box: Box | undefined, query: string) {
  const [apps, setApps] = useState<SearchApp[]>([]);
  // Each app's last answer, with the text it's for.
  const [answers, setAnswers] = useState<Record<string, { text: string; found: FoundIn }>>({});
  const [error, setError] = useState<string | null>(null);
  const text = query.trim();
  useEffect(() => {
    if (!box) return;
    let alive = true;
    api.searchApps(box).then((a) => { if (alive) setApps(a); }).catch((e: ReelyError) => { if (alive) setError(e.message); });
    return () => { alive = false; };
  }, [box]);
  useEffect(() => {
    if (!box) return;
    let alive = true;
    const timers = apps.filter((a) => asks(a, text)).map((a) => setTimeout(() => {
      api.searchIn(box, a.key, text)
        .catch((e: ReelyError): FoundIn => ({ items: [], summary: '', error: e.message }))
        .then((found) => { if (alive && !found.replaced) setAnswers((was) => ({ ...was, [a.key]: { text, found } })); });
    }, a.slow ? 900 : 300));
    return () => { alive = false; timers.forEach(clearTimeout); };
  }, [box, apps, text]);
  // What was there stays (dimmed) until the answer for this text comes.
  const found: Record<string, FoundIn> = {};
  for (const a of apps) {
    if (!asks(a, text)) continue;
    const last = answers[a.key];
    found[a.key] = { ...(last?.found ?? { items: [], summary: '' }), waiting: last?.text !== text };
  }
  return { apps, found, error, searching: Object.values(found).some((f) => f.waiting) };
}
const asks = (a: SearchApp, text: string) => text.length >= (a.slow ? 2 : 1);

/** The box's updates: every minute while the remote shows, every 2 s while it updates. */
export function useUpdates(box: Box | undefined, active: boolean) {
  const [status, setStatus] = useState<UpdateStatus | null>(null);
  const [nudge, setNudge] = useState(0);

  useEffect(() => {
    if (!box || !active) return;
    let alive = true;
    let busy = nudge > 0;   // just asked for something: follow it closely
    let timer: ReturnType<typeof setTimeout> | undefined;
    const ask = async () => {
      let wait = 60000;
      try {
        const s = await api.update(box);
        if (!alive) return;
        setStatus(s);
        busy = s.state === 'working' || s.state === 'checking';
        if (busy) wait = 2000;
      } catch {
        // While reely restarts with its new version the box doesn't answer for a bit.
        if (!alive) return;
        wait = busy ? 3000 : 60000;
      }
      if (alive) timer = setTimeout(ask, wait);
    };
    // Right after asking for something, give the box a moment first.
    timer = setTimeout(ask, nudge > 0 ? 1500 : 0);
    return () => {
      alive = false;
      if (timer) clearTimeout(timer);
    };
  }, [box, active, nudge]);

  const act = useCallback(async (action: 'install' | 'restart' | 'check') => {
    if (!box) return;
    await api.updateAction(box, action);
    setStatus((s) => (s ? {
      ...s, state: action === 'check' ? 'checking' : 'working', percent: 0,
      step: action === 'restart' ? 'restarting' : 'downloading', reboot: false,
    } : s));
    setNudge((n) => n + 1);
  }, [box]);

  /** Look for updates now, and wait for the answer (up to two minutes). */
  const check = useCallback(async (): Promise<UpdateStatus | null> => {
    if (!box) return null;
    await api.updateAction(box, 'check');
    setStatus((s) => (s ? { ...s, state: 'checking' } : s));
    const end = Date.now() + 120000;
    await new Promise((r) => setTimeout(r, 1500));
    while (Date.now() < end) {
      try {
        const s = await api.update(box);
        if (s.state !== 'checking') {
          setStatus(s);
          return s;
        }
      } catch { /* the box may be busy: again */ }
      await new Promise((r) => setTimeout(r, 2000));
    }
    return null;
  }, [box]);

  return { status, act, check };
}

/**
 * The phone's volume buttons work the TV's volume while the remote shows:
 * the phone's own volume is held at the middle (its volume bar hidden), and
 * each press is a step for the TV.
 */
export function useVolumeButtons(enabled: boolean, onStep: (delta: number) => void) {
  const onStepRef = useRef(onStep);
  useEffect(() => { onStepRef.current = onStep; }, [onStep]);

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
