# Releasing the firmware: from beta to stable

Every new version, whether a feature or a bug fix, goes out as a **beta** first. A release (`stable`) can only be made
by promoting a beta that you have approved. The pipeline enforces this: a release tag is refused before anything is built
or signed when there is no approved beta of that release on the same commit.

Version scheme: beta `YEAR.MONTH.NbM` (for example `2026.12.10b10`), release `YEAR.MONTH.N` (`2026.12.10`). `N` is
counted per calendar month, starting at 0; `M` counts the betas of that release, **starting at 10** (up to 99): GitHub
orders the pre-releases of one day by name as text, so `b9` would be listed above `b15` and the newest release would be
hard to find on the releases page. Zero padding (`b01`) is not possible, the kits reject leading zeros. A beta is older than its
own release. Channels: kits on `beta` install betas and releases, kits on `stable` install releases only.

## 1. Release a beta

1. Work on a branch, merge to `main` through a pull request (CI must be green).
2. On a branch from `main`, move the entries of `[Unreleased]` in `CHANGELOG.md` to a new top section
   `## [2026.12.10b10] - YYYY-MM-DD`. Only list what changed since the previous beta. Check `THIRD-PARTY-LICENSES.md`
   when libraries changed. Merge that PR.
3. Tag the merge commit on `main` and push the tag:

   ```bash
   git checkout main && git pull
   git tag 2026.12.10b10
   git push origin 2026.12.10b10
   ```

4. The workflow **Release** builds, signs and publishes a GitHub **pre-release** and updates `beta.json`.
   `stable.json` does not change. Check in Actions that all jobs are green and that
   `https://avanseti.github.io/p1-meter-v3/beta.json` shows the new version.
5. A kit on the `beta` channel installs it on its next check (or press "Check for update now", then "Install" on the
   status page).

## 2. Acceptance

Run the beta on your own kits for the agreed period (for example the 7-day run of #3): check the event log
(`/logging`), MQTT delivery, the time sync and WiFi stability, and that the update itself went well.

- **Found a problem?** Fix it and release a new beta (`2026.12.10b11`: new CHANGELOG entry, new tag). Earlier approvals never
  carry over; the new beta has to be accepted again.
- **All good?** Go to step 3 with the newest beta.

## 3. Approve the beta

Only the newest beta of a release can be approved.

1. GitHub → **Actions** → **Approve beta** → **Run workflow** (branch `main`), `beta` = `2026.12.10b11` (the beta you
   tested).
2. The run waits for approval by the reviewer of the environment `acceptance` (you): open the run, **Review
   deployments**, tick `acceptance`, **Approve and deploy**.
3. The workflow records the decision as `APPROVED.json` (tag, commit, who, when) on the pre-release of that beta. Check
   that the file is among the assets of the pre-release.

## 4. Promote to a release

The release is a new tag with the version without `bM`, on **exactly the same commit** as the approved beta. The
CHANGELOG is not changed.

```bash
git fetch --tags
git tag 2026.12.10 2026.12.10b11^{commit}     # same commit as the approved beta
git push origin 2026.12.10
```

The job `gate` checks the approval first. If it stops, the message says why:

| Message | Meaning | What to do |
|---|---|---|
| `no approved beta for 2026.12.10` | there is no beta, or the newest beta is not approved | approve the newest beta (step 3) |
| `commit differs from approved beta 2026.12.10b11` | the tag points elsewhere (for example a later commit) | delete the tag (`git push origin :refs/tags/2026.12.10`), tag the commit of the beta |
| `approval of ... does not match that beta commit` | the beta tag was moved after the approval | approve the beta again |

On success the workflow builds, signs and publishes the release (latest) and updates both `stable.json` and `beta.json`
and the web flasher. The release notes are the entries of all betas of that release, followed by
`Promoted from 2026.12.10b11, approved on <date> by <you>.`

Check: `https://avanseti.github.io/p1-meter-v3/stable.json` shows `2026.12.10`, and a kit on `stable` installs it.

GitHub Pages ignores a second deployment of the same commit, and a release has the commit of its beta. The pages job
therefore ends by checking `stable.json` and `beta.json` on the live site. If that step fails, the site did not update:
do not rerun the failed job. Make sure `main` has a newer commit than the release, then start **Release** manually
(`gh workflow run release.yml --ref main -f tag=2026.12.10`).

## If something goes wrong

- **Bad beta:** delete the pre-release and its tag, release a new beta. Kits that rolled back a beta skip that beta
  and older ones, not the next beta.
- **Bad release:** see "Withdraw a bad release and roll back" in `firmware/sm-esp32c3/README.md`. Then release a fix as a
  new beta and promote it as above.
- **Wrong tag pushed:** delete it on GitHub and locally (`git push origin :refs/tags/<tag>`, `git tag -d <tag>`) before
  it is used again.

## One-time repository setup (done)

- Environment `acceptance`: required reviewer = the owner, deployment branch `main` only.
- Environment `release` (signing key secret `RELEASE_SIGNING_KEY`): deployment tags `20??.*.*`, which includes betas.

## First beta on a kit with firmware 2026.12.9 or older

Those kits cannot read a beta version (they report "invalid manifest version"), so a beta does not reach them over the
air; their `prerelease` channel follows the stable release. Flash the beta once with the web flasher
(https://avanseti.github.io/p1-meter-v3/, choose the beta, **do not** tick "erase" so the WiFi and MQTT settings stay),
then set the channel to `beta` in Settings. From then on betas arrive over the air.
