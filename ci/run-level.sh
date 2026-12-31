#!/bin/sh
# ci/run-level.sh unit|component|integration: builds with coverage, runs one CTest label, writes JUnit
# into $CI_RESULTS_DIR and Cobertura into $CI_COVERAGE_DIR (defaults under build/).
set -eu
level=$1
: "${CI_RESULTS_DIR:=build/results}" "${CI_COVERAGE_DIR:=build/coverage}"
mkdir -p "$CI_RESULTS_DIR" "$CI_COVERAGE_DIR"
generator=
command -v ninja >/dev/null 2>&1 && generator="-G Ninja"
# shellcheck disable=SC2086
cmake -S . -B build $generator -DCMAKE_BUILD_TYPE=Debug -DGLANCE_COVERAGE=ON -DGLANCE_WERROR=ON
cmake --build build -j"$(nproc)"
find build -name '*.gcda' -delete
# The tests mostly wait, and each has its own home and bus, so they run side by side. Not those of
# the integration level: they start the whole service, a compositor and a video player.
jobs=$(nproc)
[ "$level" != integration ] || jobs=1
status=0
ctest --test-dir build -L "$level" -j"$jobs" --no-tests=error --output-on-failure \
      --output-junit "$(realpath "$CI_RESULTS_DIR")/$level.xml" || status=$?
# The suite's contract kit against the real service, when installed ($CONTRACT_KIT): it starts its
# own dbus-daemon, a fake bridge and screen saver, and the service with fresh HOME and XDG folders.
if [ "$level" = integration ] && [ -n "${CONTRACT_KIT:-}" ]; then
    mkdir -p build/kit-config/plasma-glance
    printf '{"trusted_origins": ["http://127.0.0.1:8123"]}\n' >build/kit-config/plasma-glance/settings.json
    "$CONTRACT_KIT" check glance --launch "build/bin/plasma-glance-service" \
        --trusted-origin http://127.0.0.1:8123 --env "XDG_CONFIG_HOME=$(realpath build/kit-config)" \
        --junitxml "$(realpath "$CI_RESULTS_DIR")/contract.xml" || status=$?
fi
"${GCOVR:-gcovr}" --config ci/gcovr.cfg --cobertura "$CI_COVERAGE_DIR/coverage.xml" --print-summary build
exit "$status"
