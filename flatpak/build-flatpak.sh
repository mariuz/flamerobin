#!/bin/bash
set -e

# This script builds the FlameRobin Flatpak locally.
# It requires flatpak and flatpak-builder to be installed.

# Install the runtime and SDK of org.flamerobin.FlameRobin.yml if not already
# present. Keep the branch the same as runtime-version there.
flatpak install -y flathub org.gnome.Platform//51 org.gnome.Sdk//51

# Build the flatpak
flatpak-builder --force-clean --user --install build-dir org.flamerobin.FlameRobin.yml

# To create a bundle:
# flatpak-builder --bundle flamerobin.flatpak org.flamerobin.FlameRobin.yml
