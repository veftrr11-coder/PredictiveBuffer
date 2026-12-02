# Predictive Input Buffer (Geode 6 / GD 2.2091)

## Build locally
1. Install the Geode CLI (4.0.0 or newer) and run `geode sdk install` / `geode sdk update` / `geode sdk install-binaries`.
2. `geode build` in this folder. The `.geode` file lands in `build/`.

## Build on GitHub
Push this folder to a GitHub repo. The "Build Binaries" action produces the `.geode` as an artifact.
If `sdk: v6.1.0` is rejected, check the tag name on https://github.com/geode-sdk/geode/releases.

## If it doesn't compile
APIs shift between Geode majors. Compare `CMakeLists.txt` and the includes with a fresh `geode new` template and
the v6 migration guide: https://docs.geode-sdk.org/tutorials/migrate-v6
