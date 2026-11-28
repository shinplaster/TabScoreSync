#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
# Builds the unsigned macOS installer package of TabScoreSync (pkgbuild + productbuild).
#
#   packaging/macos/build-pkg.sh [build_dir] [config] [output_dir]
#
#   build_dir   CMake binary dir of the macos preset (default: build/macos, relative to the repo root)
#   config      Release (default) or Debug
#   output_dir  where the .pkg is written (default: build/installer)
#
# Output: <output_dir>/TabScoreSync-<version>-macOS.pkg. The version is read from
# project(TabScoreSync VERSION x.y.z) in the top-level CMakeLists.txt. The script takes the artefacts
# that the macos preset has already built (it does not build them) and fails if they are missing.
#
# The package installs for all users (admin password required), into:
#   /Library/Audio/Plug-Ins/VST3/TabScoreSync.vst3
#   /Library/Audio/Plug-Ins/Components/TabScoreSync.component
#   /Applications/TabScoreSync.app
#   /Library/Application Support/TabScoreSync/   (documents)
# The user can deselect the VST3, the Audio Unit and the standalone app; the documents are always installed.
#
# The staged copies of the bundles are sealed with an ad-hoc signature (the build output is not touched).
# Phase 5c (Developer ID signing and notarization) replaces that with real signing of the bundles, and
# adds productsign (or productbuild --sign) for the package, and notarytool/stapler afterwards.

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "$script_dir/../.." && pwd)"
build_dir="${1:-build/macos}"
config="${2:-Release}"
output_dir="${3:-build/installer}"
case "$build_dir" in /*) ;; *) build_dir="$repo_root/$build_dir" ;; esac
case "$output_dir" in /*) ;; *) output_dir="$repo_root/$output_dir" ;; esac

# Package identifiers: stable forever (they identify the installed packages in the receipts database,
# pkgutil --forget, and upgrades). They are deliberately different from the bundle identifier
# (com.shinplaster.TabScoreSync) that JUCE writes into the bundles.
id_vst3=com.shinplaster.TabScoreSync.vst3
id_au=com.shinplaster.TabScoreSync.au
id_app=com.shinplaster.TabScoreSync.app
id_docs=com.shinplaster.TabScoreSync.docs

fail() { echo "FAIL: $*" >&2; exit 1; }
step() { echo; echo "=== $* ==="; }

[ "$(uname)" = Darwin ] || fail "run this on macOS"

# --- Version (single source of truth: project() in the top-level CMakeLists.txt) ----------------
version="$(sed -n -E 's/^[[:space:]]*project\([[:space:]]*TabScoreSync[[:space:]]+VERSION[[:space:]]+([0-9]+(\.[0-9]+){1,3})([^0-9.].*)?$/\1/p' "$repo_root/CMakeLists.txt" | head -n 1)"
[ -n "$version" ] || fail "could not read the version from project(TabScoreSync VERSION ...) in CMakeLists.txt"
echo "Version: $version"

# --- Licence texts of the libraries bundled in JUCE: the committed file must match the JUCE we build ----
# The JUCE version is set(TSS_JUCE_VERSION ...) in the top-level CMakeLists.txt (checked there against the fetched JUCE).
juce_tag="$(sed -n -E 's/^[[:space:]]*set\([[:space:]]*TSS_JUCE_VERSION[[:space:]]+([0-9]+(\.[0-9]+){1,3})[[:space:]]*\).*$/\1/p' "$repo_root/CMakeLists.txt" | head -n 1)"
if [ -z "$juce_tag" ] || ! grep -qE "^JUCE_VERSION=$juce_tag([^0-9.]|$)|[[:space:]]JUCE_VERSION=$juce_tag([^0-9.]|$)" "$repo_root/packaging/THIRD_PARTY_JUCE_LICENSES.txt"; then
    fail "packaging/THIRD_PARTY_JUCE_LICENSES.txt is not for JUCE '$juce_tag' (TSS_JUCE_VERSION in CMakeLists.txt): update it from the JUCE source tree"
fi


# --- Artefacts ----------------------------------------------------------------------------------
artefacts="$build_dir/src/plugin/TabScoreSync_artefacts/$config"
vst3="$artefacts/VST3/TabScoreSync.vst3"
au="$artefacts/AU/TabScoreSync.component"
app="$artefacts/Standalone/TabScoreSync.app"
for bundle in "$vst3" "$au" "$app"; do
    [ -f "$bundle/Contents/MacOS/TabScoreSync" ] || fail "not built: $bundle (build the $config configuration first: cmake --build --preset macos-release)"
done

step "Architectures of the bundles"
for bundle in "$vst3" "$au" "$app"; do
    archs="$(lipo -archs "$bundle/Contents/MacOS/TabScoreSync")"
    echo "$(basename "$bundle"): $archs"
    case " $archs " in *" arm64 "*) ;; *) fail "$bundle has no arm64 slice" ;; esac
    case " $archs " in *" x86_64 "*) ;; *) fail "$bundle has no x86_64 slice" ;; esac
done

# --- 1. Stage ------------------------------------------------------------------------------------
step "Stage"
stage="$output_dir/_staging/macos"
rm -rf "$stage"
mkdir -p "$stage/root-vst3" "$stage/root-au" "$stage/root-app" "$stage/root-docs" "$stage/packages" "$stage/resources"
# ditto keeps the bundle intact (symlinks, permissions, the code signature).
ditto "$vst3" "$stage/root-vst3/TabScoreSync.vst3"
ditto "$au" "$stage/root-au/TabScoreSync.component"
ditto "$app" "$stage/root-app/TabScoreSync.app"
# Seal the staged copies (never the build output) with an ad-hoc signature. The build leaves the AU and the
# app only linker-signed (the executable carries a signature but the bundle, with its Info.plist, is not
# sealed), which `codesign --verify --deep --strict` rejects; the VST3 is re-signed the same way so that
# all three are consistent. Ad-hoc signing needs no identity and changes neither the binary's code nor
# its architectures.
# Phase 5c replaces this step with Developer ID signing (codesign --sign "Developer ID Application: ..."
# --options runtime --timestamp), followed by notarization of the product archive.
for bundle in "$stage/root-vst3/TabScoreSync.vst3" "$stage/root-au/TabScoreSync.component" "$stage/root-app/TabScoreSync.app"; do
    codesign --force --sign - "$bundle" || fail "ad-hoc signing failed for $bundle"
    codesign --verify --deep --strict --verbose=2 "$bundle" || fail "code signature of the staged bundle is invalid: $bundle"
done

# Documents: LICENSE, third-party notices (with the full font licences appended) and the readme.
cp "$repo_root/LICENSE" "$stage/root-docs/LICENSE.txt"
{
    cat "$repo_root/packaging/THIRD_PARTY_NOTICES.txt"
    rule="$(printf '=%.0s' $(seq 1 78))"
    printf '\n\n%s\nAppendix A: Bravura font licence (SIL Open Font License 1.1)\n%s\n\n' "$rule" "$rule"
    cat "$repo_root/resources/fonts/Bravura-OFL.txt"
    printf '\n\n%s\nAppendix B: Noto Sans and Noto Serif font licence (SIL Open Font License 1.1)\n%s\n\n' "$rule" "$rule"
    cat "$repo_root/resources/fonts/NotoSans-OFL.txt"
    printf '

%s
Appendix C: Licences of the libraries bundled in JUCE
%s

' "$rule" "$rule"
    cat "$repo_root/packaging/THIRD_PARTY_JUCE_LICENSES.txt"
    # The ASIO SDK is part of the Windows app only, but the notices file (item 9) is shared and refers to this text.
    printf '\n\n%s\nAppendix D: GNU General Public License, version 3 (the licence of the ASIO SDK)\n%s\n\n' "$rule" "$rule"
    cat "$repo_root/packaging/GPL-3.0.txt"
} > "$stage/root-docs/THIRD_PARTY_NOTICES.txt"
sed "s/@VERSION@/$version/g" "$script_dir/INSTALLED_README.txt" > "$stage/root-docs/README.txt"

# Installer pages: the licence is informational (a <readme> page), not a <license> page, which on macOS
# is a mandatory "Agree" dialog.
cp "$repo_root/LICENSE" "$stage/resources/ReadMe.txt"
cat > "$stage/resources/welcome.html" <<HTML
<!DOCTYPE html>
<html><head><meta charset="utf-8"></head>
<body style="font-family: -apple-system, Helvetica, sans-serif; font-size: 13px;">
<h2>TabScoreSync $version</h2>
<p>TabScoreSync shows a Guitar Pro 7/8 (.gp) score and follows the transport of your DAW. It makes no sound.</p>
<p>The next steps install, for all users:</p>
<ul>
<li>VST3 plug-in: <code>/Library/Audio/Plug-Ins/VST3</code></li>
<li>Audio Unit: <code>/Library/Audio/Plug-Ins/Components</code></li>
<li>Standalone app: <code>/Applications</code></li>
</ul>
<p>TabScoreSync is free software under the GNU Affero General Public License, version 3 or later.
The licence follows on the next page for your information; you do not need to accept it to install.
The source code is available at <code>https://github.com/shinplaster/TabScoreSync</code>.</p>
<p>macOS installer packages have no uninstaller: the removal steps are in
<code>/Library/Application Support/TabScoreSync/README.txt</code> after installation.</p>
</body></html>
HTML

# --- 2. Component packages ------------------------------------------------------------------------
# A component plist is generated by pkgbuild --analyze and then changed: bundles must not be relocatable
# (otherwise the installer updates a copy of TabScoreSync that it finds elsewhere on the disk instead of
# installing to the standard location), the old bundle is replaced atomically (upgrade: stale files of
# an older version disappear), and a newer bundle on the disk is replaced too (no version check).
step "Component packages"
set_plist_value() { # $1 plist, $2 array index, $3 key, $4 type (bool|string), $5 value
    /usr/libexec/PlistBuddy -c "Delete :$2:$3" "$1" >/dev/null 2>&1 || true
    /usr/libexec/PlistBuddy -c "Add :$2:$3 $4 $5" "$1"
}
build_component() { # $1 root dir, $2 install location, $3 identifier, $4 package file name
    local root="$1" location="$2" identifier="$3" pkg="$4"
    local plist="$stage/$pkg.plist" i=0
    pkgbuild --analyze --root "$root" "$plist" >/dev/null
    local count
    count="$(/usr/libexec/PlistBuddy -c 'Print' "$plist" | grep -c 'RootRelativeBundlePath' || true)"
    [ "$count" -ge 1 ] || fail "pkgbuild did not find a bundle in $root"
    while [ "$i" -lt "$count" ]; do
        # The analysis may or may not contain a key (BundleIsRelocatable is absent when false), so replace each one.
        set_plist_value "$plist" "$i" BundleIsRelocatable bool false
        set_plist_value "$plist" "$i" BundleIsVersionChecked bool false
        # BundleOverwriteAction=upgrade is the right value (man pkgbuild): the bundle in the package atomically
        # replaces the one on the disk, which also deletes paths that no longer exist in the new version.
        # "update" would only overwrite files and leave stale ones behind. Neither action checks versions;
        # that is BundleIsVersionChecked, which is off above.
        set_plist_value "$plist" "$i" BundleOverwriteAction string upgrade
        i=$((i + 1))
    done
    pkgbuild --root "$root" --component-plist "$plist" --identifier "$identifier" --version "$version" \
        --install-location "$location" "$stage/packages/$pkg"
}
build_component "$stage/root-vst3" "/Library/Audio/Plug-Ins/VST3" "$id_vst3" "TabScoreSync-vst3.pkg"
build_component "$stage/root-au" "/Library/Audio/Plug-Ins/Components" "$id_au" "TabScoreSync-au.pkg"
build_component "$stage/root-app" "/Applications" "$id_app" "TabScoreSync-app.pkg"
# The documents are plain files: no bundle, so no component plist.
pkgbuild --root "$stage/root-docs" --identifier "$id_docs" --version "$version" \
    --install-location "/Library/Application Support/TabScoreSync" "$stage/packages/TabScoreSync-docs.pkg"

# --- 3. Distribution -----------------------------------------------------------------------------
# Choices: the three formats are selectable and on by default; the documents are hidden and always installed.
# enable_localSystem only: no "install for me only" (the locations are system-wide).
step "Distribution"
cat > "$stage/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>TabScoreSync</title>
    <organization>com.shinplaster</organization>
    <options customize="always" require-scripts="false" rootVolumeOnly="true" hostArchitectures="arm64,x86_64"/>
    <domains enable_anywhereDomain="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions>
            <os-version min="12.0"/>
        </allowed-os-versions>
    </volume-check>
    <welcome file="welcome.html" mime-type="text/html"/>
    <readme file="ReadMe.txt" mime-type="text/plain"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="au"/>
        <line choice="app"/>
        <line choice="docs"/>
    </choices-outline>
    <choice id="vst3" title="VST3 plug-in" description="Installs TabScoreSync.vst3 into /Library/Audio/Plug-Ins/VST3.">
        <pkg-ref id="$id_vst3"/>
    </choice>
    <choice id="au" title="Audio Unit" description="Installs TabScoreSync.component into /Library/Audio/Plug-Ins/Components (for GarageBand, Logic Pro and other Audio Unit hosts).">
        <pkg-ref id="$id_au"/>
    </choice>
    <choice id="app" title="Standalone app" description="Installs TabScoreSync.app into /Applications.">
        <pkg-ref id="$id_app"/>
    </choice>
    <choice id="docs" title="Documents" description="License, third-party notices and the location of the source code." visible="false">
        <pkg-ref id="$id_docs"/>
    </choice>
    <pkg-ref id="$id_vst3" version="$version" onConclusion="none">TabScoreSync-vst3.pkg</pkg-ref>
    <pkg-ref id="$id_au" version="$version" onConclusion="none">TabScoreSync-au.pkg</pkg-ref>
    <pkg-ref id="$id_app" version="$version" onConclusion="none">TabScoreSync-app.pkg</pkg-ref>
    <pkg-ref id="$id_docs" version="$version" onConclusion="none">TabScoreSync-docs.pkg</pkg-ref>
</installer-gui-script>
XML

# --- 4. Product archive --------------------------------------------------------------------------
step "Product archive"
mkdir -p "$output_dir"
pkg_out="$output_dir/TabScoreSync-$version-macOS.pkg"
rm -f "$pkg_out"
productbuild --distribution "$stage/distribution.xml" --resources "$stage/resources" \
    --package-path "$stage/packages" --version "$version" "$pkg_out"
[ -f "$pkg_out" ] || fail "productbuild did not create $pkg_out"

echo
echo "Installer: $pkg_out"
echo "Size:      $(stat -f %z "$pkg_out") bytes"
echo "SHA-256:   $(shasum -a 256 "$pkg_out" | cut -d ' ' -f 1)"
