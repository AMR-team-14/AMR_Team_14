# Build script for AGV Optimization Suite (C++20 + OpenMP)
$ErrorActionPreference = "Stop"

if (-not (Test-Path "bin")) {
    New-Item -ItemType Directory -Path "bin" | Out-Null
}

$targets = @(
    "agv_solver",
    "alternating_flow_beam_sa",
    "ocba_ils_beam_v6",
    "leaderboard_polish_11_15",
    "dfs_bnb_solo",
    "exp_cost_ratio_dir_11_15",
    "exp_band_polish_11_15",
    "exp_bottleneck_cycle_lns",
    "export_dir_dataset"
)

foreach ($name in $targets) {
    Write-Host "Building bin/$name.exe..."
    g++ -O2 -fopenmp -std=c++20 -Isrc -Wall -Wextra -s -o "bin/$name.exe" "src/$name.cpp"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host "Build completed successfully ($($targets.Count) targets)."
