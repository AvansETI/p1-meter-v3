# Save buttons only when changed (#112)

Status: proposed.

## Problem

Every Save button on the Settings tab is always enabled, also when nothing was edited. It is unclear whether a
value is stored, and a save of unchanged values is possible.

## Decision

A small generic "dirty" mechanism in `WebUi.h`, no change to the API or the firmware side.

- `DIRTY_FORMS` lists the covered forms: `fWifi`, `fMqtt`, `fP1`, `fLog`, `fTcp`, `fDns`, `fUpd`. `fLogin` and `fPw`
  are not in it.
- `snap(form)` serialises the values of the form's fields (`input`, `select`; checkboxes as `0/1`) in document
  order into one string. The submit button is the form's `button[type=submit]`.
- `baseline[form.id]` holds the snapshot of the stored state. `refreshDirty(form)` sets
  `button.disabled = (snap(form) === baseline[form.id])`.
- A delegated `input` and `change` listener on `document` (the one that clears the old "Saved." already exists, see
  #109) calls `refreshDirty` for the form of the event target.
- `loadSettings()` fills the fields in code, which fires no events. At its end it takes a new baseline for all
  covered forms and disables the buttons.
- `post()` gets an optional success hook: on success the baseline becomes the current snapshot (password fields are
  cleared first, as the existing code does after a save, so a stored password does not stay "changed") and the
  button is disabled. On failure the baseline stays, so the button stays enabled. While the request runs the button is
  disabled; on failure `refreshDirty` enables it again.
- Password fields have an empty baseline: a non-empty value is a change, an empty one means "keep the stored
  password" and is not.
- MQTT has one form with a primary and a secondary part, so one baseline and one button for both. "Remove secondary"
  is a separate button and unaffected; after it succeeds `loadSettings()` renews the baseline.
- Hidden or toggled fields (TLS warning boxes, the beta note) are not inputs and do not take part.

## Tests

The comparison is a pure function `isDirty(base, current)` over the serialised snapshots. A node test (like
`tests/release_notes_url_test.js`) extracts `snap`/`isDirty` from `WebUi.h` with a minimal DOM stub and checks: no
change, a change, change reverted, empty and non-empty password, checkbox toggle. The id test keeps passing (no new
duplicate ids).

## Risks

- A form with a field the serialiser skips would never become dirty. The test lists the fields of every covered form
  and checks that each is covered.
- Browser autofill can fill a field without an `input` event; a `change` listener plus a re-check on `focusout` is
  added for that.
