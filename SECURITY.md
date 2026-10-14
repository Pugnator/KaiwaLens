# Security policy

KaiwaLens reads text on your screen, listens to one program's sound when you ask
it to, downloads dictionaries and speech models, and updates itself. A flaw in
any of those matters, and reports are welcome.

## Supported versions

KaiwaLens is in open beta. Security fixes go into the newest release only: the
update prompt offers it, and the site always links the latest installer. There
are no patches for older builds.

## Reporting a vulnerability

Please **do not open a public issue** for a security problem.

1. Open the repository's **Security** tab and choose **Report a vulnerability**
   ([direct link](https://github.com/Pugnator/KaiwaLens/security/advisories/new)).
   The report is private to the maintainer.
2. Say what you found, which version (Settings shows it), which system, and how
   to reproduce it. A proof of concept helps; please keep it harmless.
3. If that form is not available to you, open a public issue titled
   "Security contact request" **without any details**, and a private channel
   will be arranged.

This is a one-person project. Expect an acknowledgement within about a week and a
decision on a fix soon after. These are targets, not promises.

## What is in scope

- The application and its installer.
- How it updates itself: the update manifest, the installer download and the
  checks made on it.
- The downloads it makes: the dictionary corpus and the speech model, and the
  checks made on them.
- How it handles files and settings on your computer.

Out of scope: a flaw in a library KaiwaLens uses that cannot be reached through
KaiwaLens (report it upstream), wrong dictionary entries or wrong readings (those
are ordinary issues), and attacks that need an already compromised computer.

## How updates and downloads are checked today

So that a report can be about the real behaviour:

- The update check reads a small manifest from `kaiwalens.org` over HTTPS. The
  manifest carries the installer's SHA-256, and the installer is installed only
  if the downloaded file matches it.
- The speech model is downloaded from the sources named in its `model.json`
  and every file is checked against a SHA-256 pinned in the program before it is used.
- **The Windows installer is not yet code-signed.** Windows may show a warning
  the first time; signing is planned.

## Good-faith research

Looking for vulnerabilities in good faith is welcome. Please do not read other
people's data, do not degrade `kaiwalens.org` for others, and give a reasonable
time to fix a problem before you publish it. If you want to be credited in the
release notes when it is fixed, say so in the report.
