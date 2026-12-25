# reely for iPhone (and later Android)

The phone app for reely boxes: pair by scanning the TV's code, find boxes on
the network, the remote (pad with arrows and swipes, the buttons, typing for
the TV's search, searching every app at once, the phone's volume buttons for the TV's volume), and now
playing (picture, progress bar to drag, play/pause, -10/+30, audio and
subtitle tracks, stop).

Expo SDK 58, React Native, TypeScript, Expo Router (`src/app/`). It talks to
the box's web API (reely 0.18.0 or later: `/api/info`, pairing codes,
`/api/remote/player`, `/api/remote/artwork`).

## Installing it on your iPhone

Needs: a computer with Node.js 20 or later, your Apple developer account,
and an Expo account (free, expo.dev). No Mac or Xcode needed: Expo builds it
in the cloud.

```sh
cd app
npm install
npx eas-cli@latest login
npx eas-cli@latest init                  # links this folder to your Expo account
npx eas-cli@latest device:create         # register your iPhone (open the link on it)
npx eas-cli@latest build --profile preview --platform ios
```

The build asks for your Apple developer login the first time and sets up the
certificates itself. When it's done (10-20 minutes) it shows a link and a QR
code: open it on the iPhone to install. The iPhone needs Developer Mode on
(Settings → Privacy & Security → Developer Mode) for apps installed this way.

If Apple says the app's identifier is taken, change `ios.bundleIdentifier`
in `app.json` (`app.reely.remote`) to one of your own, like
`nl.yourname.reely`.

**TestFlight instead** (for more phones, no device registering):

```sh
npx eas-cli@latest build --profile production --platform ios
npx eas-cli@latest submit --platform ios
```

## Working on it

A development build once (as above, with `--profile development`), then on
the computer:

```sh
npx expo start --dev-client
```

and open the app on the phone: changes show at once. The app needs a
development build, not Expo Go: finding boxes (react-native-zeroconf) and the
volume buttons (react-native-volume-manager) are native code.

```sh
npm run typecheck
npm test                                  # the app's own logic (Node)
REELY_HOST=192.168.1.40:8080 REELY_PASSWORD=... REELY_PLAY=<item id> npm run test:box
```

`test:box` drives a real reely with the app's own API client: pairing,
keys, volume, and with `REELY_PLAY` a film: its picture, pause, seeking,
tracks and stop.

## How it fits together

- `src/lib/api.ts`: the box's API (types and calls); a paired phone sends
  its own token.
- `src/lib/logic.ts`: reading the TV's QR code, swipes, typing, times.
- `src/lib/boxes.tsx`: the paired boxes, in the phone's keychain.
- `src/lib/hooks.ts`: the box's state (polled while in front), the volume
  buttons.
- `src/app/`: the screens: `index` (boxes), `scan`, `add`, `remote/[id]`,
  `playing/[id]`.

Pairing: the TV's "Connect a phone" screen (hold OK on the TV tile) shows a
QR code with the page's address and a pairing code
(`http://ADDRESS:8080/#pair=CODE`, valid 10 minutes while the screen
shows). The app trades the code for a token of its own; no password is
typed. A browser scanning the same code pairs the same way.

Finding boxes: each box announces itself with Avahi as `_reely._tcp`
(reely-setup writes `/etc/avahi/services/reely.service`). iOS asks once for
Local Network access.

The volume buttons: iOS has no way to take the buttons over, so the app
keeps the phone's own volume at the middle with its volume bar hidden, and
reads each change as a step for the TV. Your phone's media volume is back as
it was when you leave the remote.
