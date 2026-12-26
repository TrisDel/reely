// The buttons under the remote's swipe area: which job each one has, and the
// remote's own settings. Kept on the phone, the same for every box.

import type { MaterialIcons } from '@expo/vector-icons';
import type { Speed } from './glide.ts';

type Icon = keyof typeof MaterialIcons.glyphMap;

export type Job = {
  id: string;
  label: string;          // under the button
  name: string;           // in the list of jobs
  icon: Icon;
  hold?: string;          // what holding it does, in words
};

export const JOBS: Job[] = [
  { id: 'play', label: 'Play', name: 'Play and pause', icon: 'play-arrow', hold: 'Hold it to stop.' },
  { id: 'back', label: 'Back', name: 'Back', icon: 'arrow-back', hold: 'Hold it to go home.' },
  { id: 'home', label: 'Home', name: 'Home', icon: 'home' },
  { id: 'menu', label: 'Menu', name: 'Menu', icon: 'menu' },
  { id: 'back10', label: '−10 s', name: 'Back 10 seconds', icon: 'replay-10' },
  { id: 'ahead30', label: '+30 s', name: 'Ahead 30 seconds', icon: 'forward-30' },
  { id: 'subtitles', label: 'Subtitles', name: 'Subtitles on and off', icon: 'subtitles' },
  { id: 'mute', label: 'Mute', name: 'Sound off and on', icon: 'volume-off' },
  { id: 'settings', label: 'Settings', name: 'Settings on the TV', icon: 'settings' },
];

export const DEFAULT_BUTTONS = ['back', 'home', 'play', 'back10', 'menu', 'ahead30'];

export type RemoteSetup = { buttons: string[]; speed: Speed; arrows: boolean };
export const DEFAULT_SETUP: RemoteSetup = { buttons: DEFAULT_BUTTONS, speed: 'normal', arrows: false };

/** "app:youtube" opens that app on the TV. */
export const appJob = (key: string) => `app:${key}`;
export const appOf = (id: string) => (id.startsWith('app:') ? id.slice(4) : null);

export function jobOf(id: string): Job | undefined {
  return JOBS.find((j) => j.id === id);
}

/** Another job for one button. A job that's on another button already swaps
 *  places with this one, so nothing is there twice. */
export function choose(buttons: string[], slot: number, job: string): string[] {
  const out = buttons.slice();
  const there = out.indexOf(job);
  if (there >= 0 && there !== slot) out[there] = out[slot];
  out[slot] = job;
  return out;
}

/** What was saved, made sound: six buttons, each something it can do. */
export function readSetup(text: string | null): RemoteSetup {
  try {
    const s = JSON.parse(text ?? '');
    const ok = (id: unknown) => typeof id === 'string' && (!!jobOf(id) || !!appOf(id));
    const buttons = Array.isArray(s.buttons) && s.buttons.length === DEFAULT_BUTTONS.length && s.buttons.every(ok)
      ? s.buttons as string[] : DEFAULT_BUTTONS;
    return {
      buttons,
      speed: s.speed === 'slow' || s.speed === 'fast' ? s.speed : 'normal',
      arrows: s.arrows === true,
    };
  } catch {
    return DEFAULT_SETUP;
  }
}
