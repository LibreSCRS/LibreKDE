<!--
SPDX-License-Identifier: LGPL-2.1-or-later
SPDX-FileCopyrightText: 2026 hirashix0
-->

# Changelog

Notable changes to LibreKDE, newest first. There is no tagged release yet, so
every entry below describes a change to what you get by building from source.

## [Unreleased] — 5.0.0

### Added

- **Every place that asks for a certificate describes it.** The widget and the
  "Sign with LibreSCRS Smart Card" share action list each certificate with its name, what
  it is for (qualified electronic signature, signature or authentication), who
  issued it and until when it is valid, so two certificates in the same name can
  be told apart.

- **The card browser says whether a certificate is qualified.** "Qualified" in a
  certificate's `info.txt` reads yes or no as the agent reports it, and
  "unknown" only with an agent that does not say.

- **Each card key that still awaits activation gets its own button.** The PIN
  dashboard reads the card's keys once per card and offers "Activate key
  “<label>”" on the PIN that guards each key the agent can activate; a PIN
  whose key needs a step this software does not offer shows that key's
  guidance instead. Activating a transport PIN names its one such key in the
  same step, so the transport value is not asked for twice; with two or more,
  each key is activated on its own afterwards. A wrong PIN is attributed to
  the PIN that guards the key, and a refusal that only means the agent's own
  listing had expired is retried once after a fresh listing.

- **A certificate that matches no key on the card is marked.** Its `info.txt`
  in the card browser gains "Key on card: View only — does not match the key
  on the card"; every other certificate's file is unchanged.

- **"The key cannot be used" has its own sentence.** An operation the agent
  ends because the key still awaits a step this software does not offer is
  explained as such instead of with the generic failure text.

- **A refused B-LT or B-LTA signature says why and what to do.** The
  certificate's issuer is not in the Trusted Lists that could be loaded, the
  signing certificate could not be confirmed as valid, or the timestamp server's
  certificate could not be. Until now all three read "The signing engine
  reported an error".

- **An operation waiting behind another one on the same card says so.** When
  the agent reports that an operation is queued behind another on the same
  reader, the widget shows "Waiting for another operation on this card…"
  instead of the generic "Working…", and the client library no longer gives it
  up as a stalled agent while it waits.

- **Every Serbian eID document type is labelled.** Identity cards, identity
  cards for foreigners, residence permits and official service IDs now show
  their fields in Serbian (blood group, purpose of stay, badge number, rank,
  organisational unit, position and the rest), the service data appears under
  its own "Service" heading, and the document type reads as a name
  ("Residence Permit") instead of a code. The popup summary no longer lists
  the separate document-type row, since the card type carries the same fact.

- **Every release carries a source tarball this project built.** The Arch
  recipe fetches that asset instead of the archive GitHub generates for a tag:
  the generated one is whatever the forge makes of a tag name, its bytes are
  not ours to assert, and the recipe asked for it under `sha256sums=('SKIP')`,
  so that line said nothing about what was actually built. The published
  tarball is a function of the commit — every member carries the commit's own
  timestamp, owner `0/0` and a mode no umask can widen — so a packager who
  rebuilds it gets the same bytes back, up to the gzip implementation. It is
  named so that one file can serve as the `.orig` for `dpkg-source`; the `deb`
  and `rpm` builds still build from the checkout and do not consume it yet.

- **Five distribution packages for the KDE integration.** The plasmoid, the
  `card:/` KIO worker, the Purpose "Sign" plugin, the credential window, and an
  architecture-independent package carrying the message catalogues and the
  AppStream metadata the other four share. These are compiled objects living in
  system plugin directories, so no bundle format can deliver them.

  The previous recipes required the middleware, which this project does not link
  at all — it talks to the agent through the Qt client library — and packaged two
  of the five artefacts, leaving the KIO worker, the Purpose plugin and every
  message catalogue unpackaged.

- **One package name installs all of it.** `librekde` is a metapackage that
  depends on the five packages above, each at exactly its own version, so
  `apt install librekde` or `dnf install librekde` brings in the plasmoid, the
  KIO worker, the Purpose plugin, the credential window and the data they
  share. Each part can still be installed on its own.


### Removed

- Two build options that named components this repository does not contain:
  `LIBREKDE_BUILD_KRUNNER` and `LIBREKDE_BUILD_KWALLET`. There is no
  `components/krunner` and no KWallet backend here, and each option's only
  other mention was the status line that printed its value.

- The `LIBREKDE_BUILD_PLASMOID`, `LIBREKDE_BUILD_PURPOSE`, `LIBREKDE_BUILD_KIO`
  and `LIBREKDE_BUILD_CREDENTIALS` switches. Every component is always built:
  each package ships all four, and nothing built or tested the configurations
  that left one out.

- The `coverage` CMake preset and `gcovr.cfg`. No job or script ran them, and
  a coverage figure is a property of whatever configuration measured it.

- Metadata nothing needs: the widget's `ServiceTypes` key (a Plasma 5 key
  Plasma 6 does not read), its `X-Plasma-Provides` key, which advertised an
  alternative no applet offers, and the KIO worker's `X-DocPath`, which
  pointed at a handbook page that was never written.

### Changed

- **The widget asks which certificate to sign with.** On a card with several
  signing certificates it used to sign with the first one and name it
  afterwards. It now asks in its own popup, with a way to cancel; a card with
  one signing certificate is signed with straight away, as before. The popup
  stays with the reader that is asking when another card is inserted, and a
  reader you turned away from while it was asking is marked on its button.

- **The widget signs with the card that was shown when you pressed "Sign a
  file…".** A card that is removed or replaced while the file is being chosen
  ends the signing with a message; no other card signs in its place. The file
  dialog stays open when another card is inserted or one of several is removed.

- **The share action's certificate and card questions suggest nothing.** No row
  is chosen beforehand, and OK stays disabled until one is. A second card that
  is still being recognised raises the card question too, instead of leaving the
  signature to the card that was read first.

- **The credentials window never turns to another card by itself.** Opened for a
  reader that is missing or empty, it says so and offers the readers that hold a
  card, instead of managing the first card it finds. Opened for no reader in
  particular, it manages the only card there is and asks when there are several.
  It knows the reader by name, so a restarted card agent does not move it to
  another one.

- **A card the agent is still reading says "Detecting a card…".** The agent
  now announces a card as soon as it is inserted and finishes resolving it
  afterwards. Until it has, the widget shows the seated card it is detecting
  — never "unknown card" or an error — and gives it no chip in the multi-card
  list; the credentials window says the same and never asks for a card that is
  there or calls it "not manageable"; the share action says it too, and to try
  again in a moment; `ls card:/` waits for the card, up to the usual
  stall bound, and leaves out one still not finished. Each judges the card
  once, when the agent finishes it.

- Building the agent client library from source along with this build is now
  `-DLIBRESCRS_AGENT_FROM_SOURCE=ON`, the switch every LibreSCRS repository
  uses; `-DLIBREKDE_FETCH_AGENT` is gone.

- Built against the agent client whose certificates carry each key's ID, type,
  size and key-agreement capability (new trailing members of the D-Bus
  certificate result); no visible change.

- Built against the agent client whose certificates carry the card's
  per-operation consent rule (a new trailing member of the D-Bus certificate
  result); no visible change.

- The Plasma clients no longer carry their own D-Bus client for the card
  agent. Card access, the transport and the wire value types now come from the
  agent project's Qt client library, and LibreKDE keeps only the part that
  library deliberately does not do: turn its error taxonomy, its credential
  vocabulary and its identity field keys into localized, user-facing text.

  If you build or package LibreKDE, this is the change that affects you.
  Configuring with a bare `cmake -B build` no longer works: the build now needs
  LibreAgent 5.0 or newer, installed with its `ClientQt` component, either
  where CMake already looks or named through `CMAKE_PREFIX_PATH`. The build
  section of the README has the full recipe. The plugins and executables that
  come out link `liblibrescrs-agentclient-qt.so.5`, a versioned shared object,
  so a package needs a runtime dependency on it and LibreKDE has to be rebuilt
  when that library's major version changes.

- The Plasma widget, the credential manager and the card reader's
  `info.txt` in the file manager name a card reader the way the card agent
  does — the same short model, and "contact" or "contactless" on a reader
  with both, that the PIN prompt shows — instead of the reader's long system
  name or a name worked out from it by a rule of its own. Two identical
  readers are told apart by the agent, and a label follows it when a reader
  beside it is plugged in or removed.

### Fixed

- Signing from the Plasma widget no longer replaces a file that is already
  there. A document `contract.pdf` next to an existing `contract-signed.pdf` —
  someone else's signed copy, another tool's output — used to have that file
  silently overwritten. The signature now goes to the first free name instead
  (`contract-signed (2).pdf`), from the widget and from the "Sign" share
  action alike, which no longer asks whether to overwrite. Signatures are also
  named the way LibreCelik names them, so the same document signed from either
  gets the same file: a detached XML signature is `<name>.xsig` (was
  `<name>.xml`), a JSON one `<name>.jose` (was `<name>.json`), and an ASiC-E
  container keeps its own name instead of gaining `-signed`.
  A signature interrupted while it is being saved no longer leaves a cut-off
  file under the signed name, and an empty answer from the agent is reported
  as an empty signature instead of being saved as an empty "signed" file.

- "Start service" in the Plasma widget starts the card agent through the
  session bus, the way every other client of the agent does, and says when it
  could not be started. It used to run `systemctl` in the background and never
  learned whether that worked.
  The button, and the same action in the credential window, is disabled while
  the service starts, so a second click no longer sends a second request.

- Clicking "Start service" or "Refresh" in the Plasma widget no longer takes
  the Plasma shell down with it. The click waited for the service, and when
  the service came up or a card arrived meanwhile, the widget replaced the view
  holding the button before the click had been handled.

- Failures from the card agent read the same in the Plasma widget, the
  `card:/` folder, the credential window and the "Sign" action as they do in
  LibreCelik, in your own language where the agent names the failure: a
  cancelled operation and an out-of-date PIN entry helper no longer show the
  agent's English sentence, a signing-engine error keeps the agent's own
  explanation below the translated headline, and a request the agent refused
  says why. Dismissing the PIN or CAN prompt in the widget returns to the
  unlock button instead of showing an error page.

- When the card agent is not there, every Plasma surface says the same thing
  and offers the same next step: the widget and the credential window tell a
  service that is installed but not running (with a "Start service" button)
  apart from one that is not installed (with a link to the installation guide
  in your language, rather than the website's front page), and the `card:/`
  folder says which of the two it is instead of showing an empty folder that
  reads as "no card inserted".

- A card read the agent stops reporting on no longer leaves the Plasma widget
  busy for good, with its "Read card" button disabled until plasmashell is
  restarted; the read ends with an error after the same quiet period LibreCelik
  and the `card:/` folder allow. The credential window and the "Sign" action
  are bounded the same way. Time spent at the PIN or CAN prompt never counts.

- The Plasma widget no longer keeps every finished card read — with the
  holder's personal data in it — in plasmashell's memory until the card is
  removed.

- The application now reports the version it actually is. The About window and
  `--version` said 0.1.0, and the Plasma widget's information said 0.1.0, while the
  package that installed them was labelled 5.0.0.

- The card details no longer list three internal chip-signature checks among
  your personal data. They arrived labelled with their own internal names,
  reading "unknown", and each was listed twice — they are a diagnostic about
  the card's own integrity, not something a card holder can read or act on, so
  they are no longer shown. The card's type is now named in your own language
  rather than in English, and so is the date the address last changed.
- A card that carries no address-change date now says so, in your own language,
  instead of showing the placeholder the chip stores in that spot. What the
  card returned is still passed through untouched everywhere else; only this
  one field, and only when it holds something that is not a date, is replaced
  by readable text.
- Signing from LibreKDE no longer forces the baseline signature level. The
  agent applies the level it is configured with, and upgrades a baseline
  default to a timestamped one when a timestamp authority is set, the same
  way it does for every other client. Until now every signature made from
  LibreKDE came out at B-B regardless — successfully, with no error and no
  warning, but at a lower conformance level than the deployment was set up
  to produce. A signature's level is now also shown when it is written.
- A failure that never got an answer out of the card agent is now reported in
  your own language, and says which of these it was: the service could not be
  reached at all, it did not answer in time, permission to use it was denied,
  the request was refused before any work started, the connection broke while
  the request was in flight, or its reply could not be understood. Until now
  only failures that came back carrying one of the agent's own error codes had
  translated copy of their own; everything else was shown as whatever text the
  failure happened to arrive with, which is untranslated and is sometimes a
  transport diagnostic rather than something written for a reader. A failure
  that none of these names, and that arrived with no message of its own, now
  ends in a plain sentence saying exactly that, rather than in nothing.
