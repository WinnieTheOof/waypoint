# Run from the primary Waypoint checkout on the Mac.
# Do not run concurrent recipes against the same container/build directory.

container := "waypoint-build"
build_dir := "/home/builder/build"
jobs := "2"

default:
    @just --list

status:
    colima status
    docker ps -a --filter name=waypoint-build

start:
    docker start {{container}}

configure:
    docker exec {{container}} cmake -S /src -B {{build_dir}} -G Ninja

build:
    docker exec {{container}} cmake --build {{build_dir}} --parallel {{jobs}}

test:
    docker exec {{container}} ctest --test-dir {{build_dir}} --output-on-failure

verify: configure build test

# Node runs on the host. The bridge and synthetic CLI run in Linux.
test-bridge:
    mkdir -p build
    docker exec {{container}} cmake --build {{build_dir}} --parallel 1 --target waypoint-native
    WAYPOINT_TEST_CONTAINER_BRIDGE=1 node tests/chromium_workflow.mjs

shell:
    docker exec -it {{container}} bash
