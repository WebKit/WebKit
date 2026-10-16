//@ mustCrash!
//@ skip if $secAccel4Removed
// Structure::setMaxOffset() must reject offsets above maxPropertyOffset, even in release builds.
$vm.assertPropertyOffsetBoundIsEnforced();
throw new Error("Structure::setMaxOffset accepted an offset above maxPropertyOffset");
