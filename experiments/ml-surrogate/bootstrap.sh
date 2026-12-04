#!/usr/bin/env bash
set -euo pipefail
source_commit=443d9e041847dc86448ad1c1ca8b37db77ddd250
source_url="https://raw.githubusercontent.com/AMR-team-14/AMR_Team_14/$source_commit"
files=(experiments/common/five-case/{lib,search,jsim}.cjs
       experiments/common/five-case/inputs.json
       best/case{1,2,3,4,5}-{robust,dashboard}.csv)
for file in "${files[@]}"; do
  mkdir -p "$(dirname -- "$file")"
  curl -fsSL --retry 3 --max-time 60 "$source_url/$file" -o "$file"
done
