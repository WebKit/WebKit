//@ mustCrash!
//@ skip if $hostOS == "windows"
//@ runDefault("--validateOptions=true", "--preset=bogus")
// An unknown preset name is an invalid option, so --validateOptions=true crashes before the script runs.
