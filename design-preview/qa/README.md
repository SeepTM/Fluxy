# ShowyBox native navigation QA (driver-free)

`run.ps1` compiles the original generated `mainwindow.ui` with production StudioDesign and StudioAppProxyVisual layout helpers. The fixture stubs only the control subclass and uses mock profile/app data. It does not instantiate MainWindow, read user settings, use the NekoBox core, open sockets, load WinDivert/TUN, change a service, interact with desktop UI, or touch existing processes. Qt runs offscreen.

Checks cover six sidebar pages, original control identity across reparenting, original actions in advanced menu, list role updates, true selected profile name, one-to-one primary click forwarding, disabled transition states, connected/idle indicators, minimum geometry, no horizontal clipping in narrow dashboard, focus accessibility, and zero mock network actions emitted by navigation/resize.

The fixture proves layout behavior and signal routing, not end-to-end live proxy, driver, TUN DNS, or external traffic behavior. Run after production header changes; record `studio_layout_qa.log`.

Final result: 39/39 PASS, including active-profile protocol preservation, exact ShowyBox branding, one-second cat peek lifecycle and transparent hit-testing. No live proxy test was run.
