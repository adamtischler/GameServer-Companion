# How the companion uses GameServer's Home API

GameServer defines this API. This page records only what the companion relies on,
so that a change on the host can be checked against it. The client side is
`app/backend/companionapi.h` (every name used on the wire),
`NvHTTP::companionRequest`, `app/gui/companionlibrary.cpp`, `addLibraryApps` in
`app/backend/computermanager.cpp` and `Session::openHostHome`. Tests are in
`tests/companion`.

Everything is optional. A host that advertises nothing works as a plain Sunshine
host, and the client then hides collections, installs and the start screen.

## Transport

- The paired HTTPS port and client certificate used for `/launch`. Nothing goes
  over plain HTTP, and the host identifies the device by its certificate.
- JSON bodies. The client never follows redirects, never sends `Origin`, and never
  repeats a `POST` on its own.
- Errors are an HTTP status with `{"code": "...", "error": "<sentence>"}`. The
  client shows the sentence.
- Unknown fields are ignored. An unknown download state is shown as waiting.

## Discovery

Paired `/serverinfo` contains:

```xml
<GameServerHomeVersion>1</GameServerHomeVersion>
<GameServerHomeAppId>1234567</GameServerHomeAppId>
```

The ID is what `/launch` takes. It is 0 when the start screen is off or cannot
open, and the library still works then. Any other version is ignored.

## Requests

| Request | Used for |
| --- | --- |
| `GET /gameserver/v1/library` | Collections, stores that can install, what is running, and games missing from `/applist` |
| `GET /gameserver/v1/installs` | Downloads, every 5 seconds while "Get more games" is open |
| `GET /gameserver/v1/installable` | Owned games that are not installed, at most once a minute unless a download ends |
| `POST /gameserver/v1/install` | `{"provider": "steam", "id": "570"}` |
| `POST /gameserver/v1/home` | `{"action": "show"}` from inside a stream |

- By default the host leaves games out of `/applist`, because its start screen
  shows them. The client adds them back from `library`, using the same IDs. If
  that request fails, it keeps the games it knew.
- `/serverinfo` reports the start screen as the running app even while a game
  opened from it is running. The client therefore replaces it without asking only
  when a fresh `library` answer has `session.app.is_home` set.
- An accepted install is not a finished one. Steam and the Xbox app ask on the PC
  where to install, so the client shows it as waiting for the user until the
  download appears. The host reports progress for Steam only.

The client does not call `launch`, `action` or `session`. Games are switched on the
start screen, inside the stream.

## Order of a connection

1. `/resume` if anything is running, otherwise `/launch` of the start screen. A
   host without one opens the app marked "Open this when I connect", then
   `Desktop`, then `Steam Big Picture`.
2. `/launch` carries this device's size, frame rate and HDR choice. The host keeps
   that mode when the user switches games, which is why a switched-to game runs
   at the right size. Settings the host has saved for the device still apply.
3. The start screen starts games in the same stream. A game the host marks
   `needs_reconnect` has display settings that only apply to a new stream.

## During a stream

Ctrl+Alt+Shift+H or Select+L1+R1+A asks for the start screen. On a host without
one it opens Xbox Game Bar by sending Win+G as ordinary keyboard input.
Ctrl+Alt+Shift+G or Select+L1+R1+B always opens Game Bar.
