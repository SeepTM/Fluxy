# Offline Windows regression checks

Build `tests/fluxy-switch/shield.cpp` with `g++ -std=c++20 -Isrc tests/fluxy-switch/shield.cpp -o shield.exe $(pkg-config --cflags --libs Qt6Core)` in MSYS2 UCRT64. Run `./shield.exe`. The child is another copy of this test binary with a fake guard. It checks private pipe commands, disconnect versus explicit release, inherited paths, recycled process IDs, exclusions and ranking. No WFP, user profiles or external endpoints are involved.

Run `g++ -std=c++20 -Isrc tests/fluxy-switch/tun-guard.cpp -o tun-guard.exe $(pkg-config --cflags --libs Qt6Core)` in MSYS2 UCRT64, then `./tun-guard.exe`. The test substitutes every WFP and adapter call. It checks the block filters, rollback and 10,000 simulated bind/crash cycles. It does not install filters or establish actual packet behavior. A live packet test requires a separate Windows VM.

Run `python tests/fluxy-switch/recovery.py` from the repository root with a C++20 compiler and Qt6Core available through pkg-config. It exercises the App TUN controller with a simulated core, including delayed startup, cancellation, crashes and failed server switches.

The simulation runs 90 days of two-second controller ticks. Each five-minute cycle supplies four failed checks and one success. It also checks 1,000 interrupted App TUN recoveries. Run `python tests/test_process_restart_lock.py` for 10,000 bursts of three crashes, delay boundaries, queued callbacks and the restart limit. Both tests use synthetic events and skip real network and process operations.

Run `g++ -std=c++20 -Isrc tests/fluxy-switch/message-timeout.cpp -o message-timeout.exe $(pkg-config --cflags --libs Qt6Widgets)` in MSYS2 UCRT64, then `./message-timeout.exe`. This checks 2,000 dialog lifetimes and a delayed modal warning with Qt offscreen.

For the shared settings sidebar, run `g++ -std=c++20 -Isrc tests/fluxy-switch/settings-navigation.cpp -o settings-navigation.exe $(pkg-config --cflags --libs Qt6Widgets)` in MSYS2 UCRT64, then `./settings-navigation.exe`. The test uses Qt offscreen and checks filtering, clearing and navigation to a hidden section.

For the standalone HWID dialog and persistence check, run `g++ -std=c++20 -Isrc tests/fluxy-switch/hwid.cpp -o hwid-test.exe $(pkg-config --cflags --libs Qt6Widgets)` in an MSYS2 UCRT64 shell, then `./hwid-test.exe`. It uses Qt's offscreen clipboard and a temporary settings file.

Use a scratch build directory and an empty disposable copy of the Windows portable package. Never run these fixtures in an existing profile.

1. From the repository root run `node tests/fluxy-switch/mock.cjs <scratch>/LocalMock.cpp`. The generator keeps the production parser and HTTP session builder. It replaces only the GET with a recorder of the final CPR headers and an in-memory reply. It aborts if the expected GET seam changes.
2. Use the same compiler flags and GUI link inputs as Fluxy. Replace the main translation unit with `tests/fluxy-switch/fixture.cpp` and GroupUpdater.cpp with the generated LocalMock.cpp. Link the result as `LocalProbe.exe`. Keep the GUI moc and resource objects.
3. Put LocalProbe.exe alongside the disposable Fluxy.exe. Run LocalProbe.exe in that directory. It uses a temporary file database, creates a synthetic installation ID next to the executable and exits with zero on success or the failed assertion line number. No user URL, driver, proxy or real account is needed.
4. Run `Fluxy.exe --app-proxy-selftest` in the same disposable directory. Inspect `AppProxySelfTest.json` for the worker result. This invokes the command gate with fake readiness and status callbacks, without starting WinDivert. Run `Fluxy.exe --portable-selftest` to check the package.

The tests cover parser output, retention of existing groups and timestamps, permission overrides, identity reuse, repeated updates, the controller state machine, worker acknowledgements and cancellation. They do not measure remote server connectivity or real packet interception.
