# Code signing policy

**Current state: the releases are not signed yet.** The project intends to apply for free code signing for open source
projects from SignPath Foundation. This page will name the signer once a signed release exists.

## Team and roles

| Role | Who |
|---|---|
| Author (can change the source) | [Flávio Pavim](https://github.com/flaviopavim) |
| Reviewer (reviews every change from others) | [Flávio Pavim](https://github.com/flaviopavim) |
| Approver (approves each signing request) | [Flávio Pavim](https://github.com/flaviopavim) |

Everyone with one of these roles uses multi-factor authentication on the source repository and on the signing service.

## What is signed

Only binaries built from this repository by the [build workflow](../.github/workflows/build.yml) on GitHub hosted
runners, from a release tag. Each signing request is approved by hand. Binaries of other projects (such as the
Electron runtime) are not signed as ours.

## Privacy and uninstall

See the [privacy statement](PRIVACY.md). The installer registers an uninstaller in Windows "Installed apps" and in the
Start menu; uninstalling never deletes your files, recoveries or backups.
