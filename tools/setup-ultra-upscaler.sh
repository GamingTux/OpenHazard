#!/usr/bin/env bash
# Setup isolated Python environment for OpenHazard Ultra-Quality Transformer Upscaler
# (4xNomos8kHAT-L_otf + 4xNomos8kDAT via PyTorch + Spandrel).
# Works on Raspberry Pi 5 (ARM64 CPU), Linux/macOS/Windows CPU, NVIDIA CUDA & Apple Silicon MPS.

set -euo pipefail

VENV_DIR="${OPENHAZARD_UPSCALE_VENV:-$HOME/.venv-openhazard-upscale}"
PYTHON_BIN="${PYTHON_BIN:-python3}"

echo "=== OpenHazard Ultra Upscaler Setup ==="
echo "Python : $(${PYTHON_BIN} --version)"
echo "Arch   : $(uname -m)"
echo "Venv   : ${VENV_DIR}"

if [[ ! -d "${VENV_DIR}" ]]; then
  "${PYTHON_BIN}" -m venv "${VENV_DIR}"
fi

# shellcheck disable=SC1091
source "${VENV_DIR}/bin/activate"

python -m pip install --upgrade pip wheel

# Install PyTorch (CPU index on Linux ARM64/x86_64 unless CUDA is explicitly requested)
if [[ "${OPENHAZARD_CUDA:-0}" == "1" ]]; then
  echo "Installing PyTorch with CUDA support..."
  python -m pip install torch
elif [[ "$(uname -s)" == "Linux" ]]; then
  echo "Installing PyTorch (CPU wheel; set OPENHAZARD_CUDA=1 for NVIDIA GPU)..."
  python -m pip install torch --index-url https://download.pytorch.org/whl/cpu \
    || python -m pip install torch
else
  # macOS (MPS/CPU) uses standard PyPI wheels
  echo "Installing PyTorch for $(uname -s)/$(uname -m)..."
  python -m pip install torch
fi

echo "Installing Spandrel, Safetensors, NumPy, Pillow..."
python -m pip install "spandrel>=0.4.0" safetensors numpy pillow

echo ""
echo "=== Verifying Installation ==="
python - <<'EOF'
import torch, spandrel, numpy, PIL
print(f"torch      : {torch.__version__} (cuda={torch.cuda.is_available()}, mps={getattr(torch.backends, 'mps', None) and torch.backends.mps.is_available()}, threads={torch.get_num_threads()})")
print(f"spandrel   : {spandrel.__version__}")
print(f"numpy      : {numpy.__version__}")
print(f"pillow     : {PIL.__version__}")
EOF

echo ""
echo "Setup complete! Example commands:"
echo "  # 1) Quick 3-texture quality preview (Borg wall, LCARS, Crew face):"
echo "  ${VENV_DIR}/bin/python tools/upscale-ultra.py --sample --tta 1"
echo ""
echo "  # 2) Single map test (e.g. borg2, hero textures 4x + world 2x):"
echo "  ${VENV_DIR}/bin/python tools/upscale-ultra.py --map borg2 --hero-4x --tta 1"
echo ""
echo "  # 3) Full game, MAXIMUM quality (HAT-L + DAT, 4x hero / 2x world, 4x TTA, resumable):"
echo "  ${VENV_DIR}/bin/python tools/upscale-ultra.py --all --hero-4x --tta 4 --pack-astc --gen-normals"
echo ""
echo "  # 4) Absolute zero-compromise (full 4x everywhere + 8x TTA, multi-day on Pi 5):"
echo "  ${VENV_DIR}/bin/python tools/upscale-ultra.py --all --scale 4 --tta 8 --pack-astc --gen-normals"
