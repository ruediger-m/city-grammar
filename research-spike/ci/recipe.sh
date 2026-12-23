#!/usr/bin/env bash
# The setup a factory job needs, from tools to the first screenshot. 100 generated files stand in for the real library.
set -euo pipefail
tools="$RUNNER_TEMP/tools"

ci/measure.sh "recipe: ccache" ci/fetch.sh \
    https://github.com/ccache/ccache/releases/download/v4.14.4/ccache-4.14.4-linux-x86_64-musl-static.tar.gz \
    0bc8e7d2f7f23a9c31d824955d51e6b61eb4ffbe32ae2615696769d87c3a07a2 "$tools/ccache"
export PATH="$tools/ccache:$PATH"
ci/measure.sh "recipe: Godot" ci/fetch.sh \
    https://github.com/godotengine/godot/releases/download/4.7.2-stable/Godot_v4.7.2-stable_linux.x86_64.zip \
    cadd3204e728a35d3f13adb7fd0d7902636b79f6b95c40c265eb73b6c35329e4 "$tools/godot"
godot="$tools/godot/Godot_v4.7.2-stable_linux.x86_64"
sudo apt-get update -qq
ci/measure.sh "recipe: Vulkan driver" sudo apt-get install -qq -y --no-install-recommends mesa-vulkan-drivers > /dev/null

cmake -S . -B build/recipe -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
    -DSPIKE_EXTENSION=ON -DSPIKE_TRIMMED=ON -DSPIKE_SCALE_FILES=100 > /dev/null
ci/measure.sh "recipe: build" cmake --build build/recipe --target all spike_scale > build/recipe/build.log
tail -n 1 build/recipe/build.log
ctest --test-dir build/recipe --output-on-failure

mkdir -p game/.godot
echo "res://spike.gdextension" > game/.godot/extension_list.cfg
ci/measure.sh "recipe: Godot import" "$godot" --headless --path game --import > /dev/null
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json ci/shoot.sh "$godot" recipe 200 10 1 \
    --rendering-method forward_plus --rendering-driver vulkan
