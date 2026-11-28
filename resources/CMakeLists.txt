# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# Fonts embedded into the plugin (see resources/fonts/README.md for sources and licences).
#
# The target is linked ONLY to the plugin/ui targets. ScoreSyncCore must never see it: the core has
# no use for fonts and must stay free of anything but juce_core.
#
# The generated header is TabScoreSyncFonts.h and everything lives in the namespace tss_fonts, e.g.
# tss_fonts::Bravura_otf / tss_fonts::Bravura_otfSize.
juce_add_binary_data(TabScoreSyncFonts
    HEADER_NAME TabScoreSyncFonts.h
    NAMESPACE tss_fonts
    SOURCES
        fonts/Bravura.otf
        fonts/NotoSans-Regular.ttf
        fonts/NotoSans-Bold.ttf
        fonts/NotoSerif-Italic.ttf
)

# Images embedded into the plugin: the VST Compatible logo of the About box, as Steinberg provides it
# (see vst/README.md), and the app icon beside the title of the About box (the 128 px export of icon/svg,
# see icon/README.md). UI targets only, like the fonts. Header TabScoreSyncImages.h, namespace tss_images.
juce_add_binary_data(TabScoreSyncImages
    HEADER_NAME TabScoreSyncImages.h
    NAMESPACE tss_images
    SOURCES
        vst/VST_Compatible_Logo_Steinberg.svg
        icon/png/TabScoreSync-128.png
)

# The binary data libraries are linked into shared libraries / plugin modules, so they must be
# position independent on every platform.
set_target_properties(TabScoreSyncFonts TabScoreSyncImages PROPERTIES POSITION_INDEPENDENT_CODE ON)
