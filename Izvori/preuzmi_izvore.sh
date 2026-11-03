#!/usr/bin/env bash
# Preuzima sve PDF izvore u odgovarajuce foldere. Pokretanje: bash preuzmi_izvore.sh
cd "$(dirname "$0")"
UA="Mozilla/5.0"
ok=0; n=0
get() {
  n=$((n+1)); mkdir -p "$1"
  if curl -fsSL -A "$UA" -o "$1/$2" "$3" && [ "$(head -c 5 "$1/$2")" = "%PDF-" ]; then
    echo "OK      $2"; ok=$((ok+1))
  else
    echo "GRESKA  $2 -> otvori rucno: $3"
  fi
}
D1="1 Osnova algoritma - Stable Fluids"; D2="2 Pritisak i numerika"; D3="3 Paralelizacija CPU i GPU"
get "$D1" "Stable Fluids.pdf" "https://pages.cs.wisc.edu/~chaol/data/cs777/stam-stable_fluids.pdf"
get "$D1" "Real-Time Fluid Dynamics for Games.pdf" "https://cg.informatik.uni-freiburg.de/intern/seminar/gridFluids_StableFluidsImplementation.pdf"
get "$D1" "Visual Simulation of Smoke.pdf" "https://cs237d.stanford.edu/smoke.pdf"
get "$D2" "Fluid Simulation - SIGGRAPH 2007 Course Notes.pdf" "https://www.cs.ubc.ca/~rbridson/fluidsimulation/fluids_notes.pdf"
get "$D2" "A Multigrid Tutorial (slides).pdf" "https://www.sci.utah.edu/~beiwang/teaching/cs6210-fall-2016/mgtut.pdf"
get "$D2" "A Parallel Multigrid Poisson Solver for Fluids Simulation on Large Grids.pdf" "https://www.math.ucdavis.edu/~jteran/papers/MST10.pdf"
get "$D3" "Fast Fluid Dynamics Simulation on the GPU.pdf" "https://cgweb.informatik.uni-freiburg.de/intern/seminar/gridFluids_GPU_Gems.pdf"
get "$D3" "Real-Time Simulation and Rendering of 3D Fluids.pdf" "https://wo1fsea.github.io/files/About_NavMesh/P5_GPU_Gems_3_Real-Time_Simulation_and_Rendering_of_3D_Fluids.pdf"
get "$D3" "Stencil Computation Optimization and Auto-tuning on Multicore Architectures.pdf" "https://www.osti.gov/servlets/purl/1407060"
get "$D3" "Debunking the 100X GPU vs. CPU Myth.pdf" "https://www.cs.umd.edu/class/fall2019/cmsc714/readings/Lee-GPU.pdf"
echo "Preuzeto $ok od $n PDF-ova."
