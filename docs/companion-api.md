# Companion API (version 1)

The contract between GameServer (the host) and GameServer Companion (this
client) for everything beyond stock GameStream: the start screen, switching
games inside a running stream, the full library with installs, collections, and
per-device settings.

Everything here is optional. A host that advertises nothing keeps working as a
plain Sunshine host, and a stock Moonlight client ignores the extra fields. The
client shows a control only when the host has advertised the matching feature.

The client side lives in `app/backend/companionapi.h` (every name used on the
wire), `NvHTTP::companionRequest`, `app/gui/companionlibrary.cpp` and
`Session::openHostHome` / `Session::sendDeviceProfile`. Tests are in
`tests/companion`.

## Transport and identity

- Same paired HTTPS port and client certificate as `/launch` and
  `/power-actions/v1`. Nothing is served over plain HTTP.
- The host identifies the device by its **client certificate**. It never trusts
  an ID in the query string or the body.
- Bodies and responses are UTF-8 JSON (`Content-Type: application/json`). The
  client sends `Content-Length`, never follows redirects, and never retries a
  `POST` or `PUT` on its own.
- Errors use a normal HTTP status and `{"error": "<sentence for the user>"}`.
  `401` not paired, `403` not permitted, `404` unknown game, `409` wrong state,
  `501` not supported on this host, `503` busy.
- Unknown JSON fields are ignored by both sides. Unknown enum values are treated
  as "not available", never as an error.

## Discovery

Paired HTTPS `/serverinfo` adds:

```xml
<CompanionApiVersion>1</CompanionApiVersion>
<CompanionFeatures>home,switch,library,install,collections,device</CompanionFeatures>
<CompanionHomeAppId>1234567</CompanionHomeAppId>
```

- `CompanionFeatures` is a comma-separated list. It reflects what this device is
  permitted to use, so a device without launch permission does not see `switch`.
- `CompanionHomeAppId` is the ID, as used in `/applist` and `/launch`, of the
  app that is the GameServer start screen. It is required with `home`. It may
  also be present in `/applist`.

## `home`: the start screen

Connecting to a PC launches `CompanionHomeAppId` with the ordinary `/launch`
request, or `/resume` when something is already running. No game has to be chosen
first.

`POST /companion/v1/home` with body `{}` brings the start screen to the front of
the **current stream** without ending it or closing the running game. The user
triggers it from inside the stream. Returns `202 {}`; `409` if this device has no
running stream.

In the client, Ctrl+Alt+Shift+H or Select+L1+R1+A sends this. On a host without
`home` the same shortcut opens Xbox Game Bar by sending Win+G as ordinary
keyboard input. Ctrl+Alt+Shift+G or Select+L1+R1+B always opens Game Bar.

## `switch`: another game, same stream

`POST /companion/v1/switch` with body `{"appId": 1234567}`.

The host closes the current game, applies the saved settings for this device and
that app, and starts it. The video stream stays up throughout. Returns `202 {}`
when accepted; `409` if this device has no running stream.

Version 1 of the client does not call this itself. The user picks the next game
on the start screen, inside the stream, and the host makes the same switch.

The negotiated stream size and frame rate do not change during a stream. The
host sets the game's display mode from the values this device negotiated, which
is what makes a switched-to game run at the right resolution.

## `library`, `install`, `collections`

`GET /companion/v1/library`

```json
{
  "revision": "opaque-string",
  "sources": [
    {"id": "steam", "name": "Steam", "available": true},
    {"id": "xbox", "name": "Xbox", "available": true}
  ],
  "collections": [
    {"id": "steam:uuid-or-key", "name": "Co-op", "source": "steam"},
    {"id": "local:couch", "name": "Couch", "source": "local"}
  ],
  "games": [
    {
      "id": "steam:620",
      "name": "Portal 2",
      "source": "steam",
      "appId": 1234567,
      "state": "installed",
      "sizeBytes": 12884901888,
      "collections": ["steam:uuid-or-key"]
    },
    {
      "id": "xbox:9NBLGGH4R2R6",
      "name": "Example",
      "source": "xbox",
      "state": "downloading",
      "progress": 0.42,
      "collections": ["local:couch"]
    }
  ]
}
```

- `id` is opaque to the client and stable across syncs.
- `appId` is present only when the game can be launched, and matches `/applist`.
- `state` is `installed`, `available`, `queued`, `downloading`, `paused`,
  `needs-attention`, or `unavailable`. `available` means owned or included, not
  installed, and installable from here.
- `progress` is 0 to 1 and optional. Omit it when the store does not report it.
- `message` is an optional sentence for `needs-attention`, for example "Accept
  the licence on the PC".
- Collections are read-only here. Steam collections and `local` ones created in
  GameServer appear in the same list, and any game from any source may be in any
  `local` collection.
- `collections` may be empty or absent when that feature is not advertised.

`POST /companion/v1/install` with body `{"id": "steam:620"}`. Returns `202` and
`{"state": "queued"}`, or `{"state": "needs-attention", "message": "…"}` when the
store wants confirmation on the PC. Accepted means asked for, not finished; the
client polls `library` (no more than every 5 seconds, only while the page is
open) for the outcome.

## `device`: what this device wants

`PUT /companion/v1/device`

```json
{
  "name": "Living room Deck",
  "platform": "linux",
  "display": {"width": 1280, "height": 800, "refreshMilliHz": 90000},
  "stream": {"width": 1280, "height": 800, "fps": 90, "bitrateKbps": 30000, "hdr": true}
}
```

Sent before every stream starts, with a 2 second limit. `display` is the screen's
native mode, is left out when unknown, and says nothing about HDR because the
client cannot always tell. `stream` is what the user has chosen for this stream,
and its `hdr` says whether the client will accept an HDR picture. The host stores it
against the paired device and uses it as the default for anything launched while
that device is connected. Settings an administrator made for the device on the
host take priority. Returns `200 {}`. A failure never blocks the stream, because
`/launch` still carries the mode.

## Order of a connection

1. `PUT device`, if advertised.
2. `/resume` if anything is running, otherwise `/launch` of the start screen. A
   host without one opens the app the user marked "Open this when I connect",
   then `Desktop`, then `Steam Big Picture`.
3. The start screen lists games and starts them in the same stream.
