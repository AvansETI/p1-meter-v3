# Flasher site: MNEXT look and feel and GitHub link

Issue: #124

## Goal

The flasher site looks like the MNEXT website (https://www.mnext.nl) and links to the GitHub repository.
Behaviour (language, version picker, installer, release placeholders) does not change.

## Design

### Palette and type (taken from the mnext.nl stylesheet)

| Token | Value | Use |
|-------|-------|-----|
| `--navy` | `#293d66` | text, headings, outline |
| `--green` | `#047563` | band, buttons, links (white text on it has contrast 5.9:1) |
| `--accent` | `#1cab7d` | thin accents only (never text); too light for white text |
| `--panel` | `#eff3f2` | install panel, details |
| `--ink` | `#222c3b` | top bar |

Light theme only (`color-scheme: light`); the dark-mode rules and the dark logo/favicon variants are
removed. Font: Nunito (variable, Latin subset, `fonts/nunito-latin.woff2`, ~38 kB, `font-display: swap`),
self-hosted so no request goes to Google. The SIL OFL 1.1 text is published as `fonts/OFL.txt` and linked
from the footer. System font fallback: `system-ui, sans-serif`.

### Layout

1. Top bar (`--ink`): link "Source on GitHub" / "Broncode op GitHub" on the left, NL/EN buttons on the right.
2. White header with the MNEXT logo.
3. Photo banner: `brand/hero.jpg` (Unsplash photo by chuttersnap, 1024x684, taken from mnext.nl, credited in
   the footer) as a decorative CSS background (`aria-hidden`).
4. Dark green band (`--green`) with the page title and intro in large, light (weight 300) type.
5. Main content in a centred column (max 48 rem): sections with light headings; the Install section sits in
   a rounded `--panel` box; the install button is dark green with white text.
6. Footer as on mnext.nl: light, thin rule above. MNEXT logo, visiting addresses Breda and Middelburg,
   contact (phone, email), "Follow us" with the LinkedIn/Instagram/YouTube icons (same icons and links as
   mnext.nl), then copyright, "Powered by" with the Avans and HZ logos (the files used on mnext.nl, shown
   with `filter: invert(1)` and reduced opacity like there), a "Source on GitHub" link, and the photo and
   font credits. No privacy/cookie links: the page sets no cookies (only `localStorage` for the language).

Focus outlines stay visible; touch targets are at least 44 px; the layout is a single column at phone width.

### Release workflow

`release.yml` copies all of `site/brand/*` (logos, photo, social icons) and `site/fonts/*`.

### Translations

New keys `gh` and `foot.*` in `en` and `nl`; `tests/site_i18n_test.js` covers them.

## Out of scope

Dark mode, further languages, any change of behaviour.
