# Versioning

F.A.P.S has two version numbers, kept apart on purpose.

## Release numbers

The number on Nexus, on GitHub and in `FAPS-1.0.6.zip`. It only goes up **when a release is published**.

- The first public release is **1.0.0**.
- Each release adds one to the last digit, and every digit stays below 10: 1.0.0, 1.0.1 ... 1.0.9, then **1.1.0** ...
  1.9.9, then **2.0.0**.
- Building, testing or committing never changes it.

## Dev numbers

Test builds made while working on F.A.P.S carry a separate dev number, such as **0.6.3 dev**, which goes up with every build
made for testing in game. A dev build's package is called `FAPS-0.6.3-dev.zip` and its log says `FAPS 0.6.3 dev.`, so it
can never be mistaken for a release.

## SDK versions

The SDK has its own version (`FAPS_VERSION` in `faps.h`), which only changes when the SDK's table grows: SDK 1 came with
the first test builds, **SDK 2** with F.A.P.S 1.0, **SDK 3** with 1.0.2 and **SDK 4** with 1.0.4. A mod built against an older SDK keeps working; see
[SDK quick start](SDK-Quick-Start#versions).

## For contributors

Both numbers live in `version.h`. `tools\version.py` shows them and moves them on:

```
python tools\version.py             shows both
python tools\version.py dev         the next dev number, for a new test build
python tools\version.py published   after a release is published: the next release number
```

`build.cmd` builds a dev package; `build.cmd release` builds the release package, runs every test, and refuses to
package an ASI that does not carry the release number.

The [changelog](https://github.com/TAS-69/FAPS/blob/main/CHANGELOG.md) lists what each release brought.
