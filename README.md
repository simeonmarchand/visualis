# Visualis

A free, open-source desktop presentation app for church services: Planning Center import, lyrics over video backgrounds, scripture, sermon slides, a stage display, and MIDI cues.

**Status:** in development, not yet used in a live service. The song library and editor, audience and stage outputs, services with Planning Center import, and templates with video backgrounds are built. Scripture (Phase 4) is next. See [docs/DEVELOPMENT_PLAN.md](docs/DEVELOPMENT_PLAN.md) and the milestones on GitHub.

## Build

Requires macOS, Qt 6.8 or newer, CMake 3.21+, and Ninja (`brew install qt cmake ninja`).

```sh
cmake --preset debug
cmake --build --preset debug
open build/debug/app/Visualis.app
```

The tests build only from the test presets:

```sh
cmake --preset debug-tests
cmake --build --preset debug-tests
ctest --preset debug-tests
```

To install a self-contained build in `/Applications`, double-click `install-mac.command` in Finder, or run `./scripts/package-mac.sh --install`.

Each ad hoc signed build gets a new signature. After every install, the Keychain asks for your password again before Visualis can read its Planning Center token. To stop the prompts, create a local signing certificate once. `package-mac.sh` then signs with that certificate:

1. In Keychain Access, choose Keychain Access > Certificate Assistant > Create a Certificate.
2. Name it `Visualis Local`, set Identity Type to Self-Signed Root and Certificate Type to Code Signing, and create it.
3. Open the new certificate in the login keychain, expand Trust, and set Code Signing to Always Trust.

The next install may show two prompts. One asks to let `codesign` use the certificate's key, and the other asks to let Visualis read the token. Choose Always Allow both times. To sign with a different identity, set `VISUALIS_SIGN_IDENTITY` to that identity's name or SHA-1. Set it to `-` to sign ad hoc. Run `./scripts/package-mac.sh --print-identity` to see which identity the script will use.

## Layout

- `app/`: the application and its QML UI.
- `core/`: data model, parsing, and storage, with no UI.
- `tests/`: automated tests.
- `docs/DEVELOPMENT_PLAN.md`: product goal, roadmap, architecture.
- `docs/adr/`: architecture decision records.
- `spikes/`: throwaway prototypes that answer the risks in plan section 6.

## License

GPLv3. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES).
