# Offline Windows regression checks

Use a scratch build directory and an empty disposable copy of the Windows portable package. Never run these fixtures in an existing profile.

1. From the repository root run `node tests/fluxy-switch/mock.cjs <scratch>/LocalMock.cpp`. The generator copies the production parser and replaces only the HTTP session builder and GET with a header recorder and an in-memory reply. It aborts if the expected GET seam changes.
2. Use the same compiler flags and GUI link inputs as Fluxy. Replace the main translation unit with `tests/fluxy-switch/fixture.cpp` and GroupUpdater.cpp with the generated LocalMock.cpp. Link the result as `LocalProbe.exe`. Keep the GUI moc and resource objects.
3. Put LocalProbe.exe alongside the disposable Fluxy.exe. Run LocalProbe.exe in that directory. It uses a temporary file database, creates a synthetic installation ID next to the executable and exits with zero on success or the failed assertion line number. No user URL, driver, proxy or real account is needed.
4. Run `Fluxy.exe --app-proxy-selftest` in the same disposable directory. Inspect `AppProxySelfTest.json` for the worker result. This invokes the command gate with fake readiness and status callbacks, without starting WinDivert. Run `Fluxy.exe --portable-selftest` to check the package.

The tests cover parser output, retention of existing groups and timestamps, permission overrides, identity reuse, repeated updates, the controller state machine, worker acknowledgements and cancellation. They do not measure remote server connectivity or real packet interception.
