TabScoreSync @VERSION@ for macOS
================================

TabScoreSync shows a Guitar Pro 7/8 (.gp) score and follows the transport of your DAW. It makes no
sound: audio is passed through untouched.

Where the files were installed
------------------------------

  VST3 plug-in    /Library/Audio/Plug-Ins/VST3/TabScoreSync.vst3
  Audio Unit      /Library/Audio/Plug-Ins/Components/TabScoreSync.component
  Standalone app  /Applications/TabScoreSync.app
  Documents       /Library/Application Support/TabScoreSync/

Rescan the plug-ins in your DAW if it does not show the plug-in. Quit the DAW before reinstalling.

Uninstall
---------

macOS packages have no uninstaller. Quit your DAW, then run these commands in Terminal:

  sudo rm -rf "/Library/Audio/Plug-Ins/VST3/TabScoreSync.vst3"
  sudo rm -rf "/Library/Audio/Plug-Ins/Components/TabScoreSync.component"
  sudo rm -rf "/Applications/TabScoreSync.app"
  sudo rm -rf "/Library/Application Support/TabScoreSync"
  sudo pkgutil --forget com.shinplaster.TabScoreSync.vst3
  sudo pkgutil --forget com.shinplaster.TabScoreSync.au
  sudo pkgutil --forget com.shinplaster.TabScoreSync.app
  sudo pkgutil --forget com.shinplaster.TabScoreSync.docs

Skip the lines for parts that you did not install. The pkgutil lines make macOS forget that
the packages were installed; they do not delete any files.

License and source code
-----------------------

TabScoreSync is free software under the GNU Affero General Public License, version 3 or later:
see LICENSE.txt. Third-party software and fonts are listed in THIRD_PARTY_NOTICES.txt.

Source code: https://github.com/shinplaster/TabScoreSync

Support
-------

Questions and bug reports: https://github.com/shinplaster/TabScoreSync/issues
Open the Info panel, press "Copy diagnostics" and paste the result into your report.
