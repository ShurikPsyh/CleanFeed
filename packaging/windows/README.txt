CleanFeed 4.0 — Feedback Suppressor (Windows VST3, x64)
======================================================

Unsigned test build, not a public release.

INSTALL — choose one
--------------------
1) CleanFeed-4.0-Windows-Setup.exe  (recommended)
   Runs a 64-bit installer and copies the VST3 bundle into:
       C:\Program Files\Common Files\VST3\CleanFeed.vst3
   It creates an uninstaller in Apps & features -> CleanFeed.

2) CleanFeed-4.0-Windows-Setup-NoLoader.zip  (if Setup gives Error 267)
   Extract the whole zip to a local folder (not a network share), then run
   Setup.exe from there. This build has no Setup Loader: it does NOT copy
   or execute anything in the TEMP directory.
       Setup.exe + Setup-0.bin + Setup-1.bin must stay together.

3) CleanFeed-4.0-Windows-VST3.zip  (manual / no installer)
   Unpack the whole CleanFeed.vst3 FOLDER into:
       C:\Program Files\Common Files\VST3\
   or right-click Install.bat -> Run as administrator (it copies the folder
   and needs the CleanFeed.vst3 folder next to it).
   Note: .vst3 is a FOLDER, not a single file.

WHY Error 267 ("The directory name is invalid")?
-------------------------------------------------
The standard Inno Setup loader copies its engine into %TEMP% and runs it.
Some Windows setups (security policy, antivirus, redirected/broken TEMP,
running from a network/Telegram temp folder) block that. Use option 2 or 3;
they bypass the loader. Also try copying the file to C:\ and running as admin.

AFTER INSTALL
-------------
Restart the DAW. Plug-in: FX -> Restoration -> CleanFeed (Shorokhov Audio).
If SmartScreen warns about an unknown publisher: More info -> Run anyway.
