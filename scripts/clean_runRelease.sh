#!/bin/bash

scene_path="${1:-assets/scenes/GameScene.inferno}"

rm -rf build-release/*
cmake -DCMAKE_BUILD_TYPE=Release -B build-release -S .
./ShaderCompile
make -C build-release -j8
./build-release/bin/Release/Game/Game --scene "$scene_path"
