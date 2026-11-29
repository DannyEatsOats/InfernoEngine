#!/bin/bash

scene_path="${1:-assets/scenes/GameScene.inferno}"

rm -rf build-debug/*
cmake -DCMAKE_BUILD_TYPE=Debug -B build-debug -S .
./ShaderCompile
make -C build-debug -j8
./build-debug/bin/Debug/Game/Game --scene "$scene_path"
