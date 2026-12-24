#pragma once
// Runs the native app-proxy worker before the normal application initialization.
// --app-proxy-worker <parentPID> <uuid> or --app-proxy-selftest
int nativeAppProxyWorkerMain(int argc, char **argv);
