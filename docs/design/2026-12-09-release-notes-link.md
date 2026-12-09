# Release notes link on Status (#109)

Status: proposed.

## Problem

The Status page shows the firmware version and channel, but not where to read what changed in that version.

## Decision

Add a link "Release notes" after the version in the Firmware row of the data table (`showData` in `WebUi.h`). The
link is built in the browser from `firmware_version` and `ota.channel`, which the status JSON already contains. The
kit needs no new field, no new request and no extra flash for texts.

| Channel | Running | Link target |
|---|---|---|
| stable | release `X.Y.N` | `https://github.com/AvansETI/p1-meter-v3/releases/tag/X.Y.N` |
| stable | beta `X.Y.NbM` (may go back) | `https://github.com/AvansETI/p1-meter-v3/releases/latest` |
| beta | any | `https://github.com/AvansETI/p1-meter-v3/releases` |

- `/releases/latest` only points at the newest non-prerelease, so on the stable channel it is the stable release
  notes by definition. `/releases` lists betas and releases together, newest first, which is what the beta channel
  needs.
- The tag URL is only built when `firmware_version` matches `^[0-9]{4}\.[0-9]{1,2}\.[0-9]+$` (a release). Anything
  else (a beta on the stable channel, `-`, unexpected text) falls back to `/releases/latest`; with no version at
  all there is no link. Nothing from the status JSON ends up in the URL unchecked.
- The anchor is created with `createElement` (like the existing rows, no `innerHTML`), `target="_blank"` and
  `rel="noopener noreferrer"`. `row()` sets plain text, so it gets an optional element argument for the link.
- The repository URL is one constant in `WebUi.h`.

## Tests

The URL choice goes into a small pure function. `tests/` checks it with the table above: release on stable, beta on
stable, any version on beta, `-`, empty and a malformed string.

## Risks

- A release whose GitHub page does not exist yet (tag without release) gives a 404; the release pipeline publishes
  the release together with the tag, so this does not occur in practice.
- The kit needs an uplink to GitHub only in the user's browser, not on the kit itself.
