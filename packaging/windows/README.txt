CleanFeed — Feedback Suppressor (Windows VST3, x86_64)
=====================================================

This is an unsigned test build, not a public release.

INSTALL (installer)
  Run CleanFeed-<version>-Windows-Setup.exe and follow the wizard. It copies
  the VST3 bundle into:
      C:\Program Files\Common Files\VST3\CleanFeed.vst3
  and creates an uninstaller (Apps & features -> CleanFeed).

INSTALL (zip)
  Unpack CleanFeed.vst3 (the whole folder!) into:
      C:\Program Files\Common Files\VST3\
  Result: C:\Program Files\Common Files\VST3\CleanFeed.vst3\Contents\...
  Note: .vst3 is a FOLDER, not a single file.

Restart the DAW. The plug-in appears under FX -> Restoration -> CleanFeed
(Shorokhov Audio).

If Windows SmartScreen warns about an unknown publisher, that is expected for
an unsigned build: "More info" -> "Run anyway".
