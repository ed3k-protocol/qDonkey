# qDonkey Project Instructions

qDonkey is the phone app (Android + iOS, Qt Quick) for an eMuleQt core, ed3k first.
It lives at `libs/qDonkey` inside an eMuleQt checkout and builds the IPC library from there
(`QDONKEY_EMULEQT_DIR`, default `../..`).

## C++ Coding Standards
- write .md files into `./docs/`
- never remove ToDo comments unless fully implemented
- write private functions at the end of the file after public functions
- use inheritance to avoid duplicate code
- modern `C++23`, Qt 6 from `/Users/daniel/Qt`
- use `Log.h` (`logInfo`/`logWarning`/...) instead of `qDebug`
- don't use `git commit` and `git add` unless explicitly instructed
- keep code comments concise and short. Relax on grammar.

## IPC
- the protocol is eMuleQt's `src/ipc/IpcProtocol.h`; ids are owned there, never invented here
- a request the core lacks goes into eMuleQt first (daemon bridge + test), then here

## GUI
- Qt Quick Controls with own styles per phone OS (`styles/Cupertino`, `styles/MaterialYou`); desktop: `QDONKEY_LOOK=ios|android`
- every visible string through `qsTr()`; translate with eMuleQt's `scripts/translate_missing.py --app qdonkey`

## Testing
- desktop build first against a local `emulecored` (127.0.0.1:4712), kill it after testing
- Android/iOS need the Qt 6.10 Android / iOS kits (MaintenanceTool)
