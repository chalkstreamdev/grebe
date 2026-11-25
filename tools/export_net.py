"""Export PureTD's five-output net to the BGNV binary that nn_eval.c reads.

Runs the vendored export_weights.py unchanged on
vendor/puretd/best_models/cubeless_prob5_512_512_256_256.pt, after checking the
checkpoint's md5 against the prefix the PureTD README lists. Prints the header
fields the engine depends on and the sha256 of the output, for the research doc.

The spike uses PureTD's format unchanged. Our own versioned weights format
(spec section 3.1) is the integration plan's job.

Run from local-engine/tools/:
    UV_PROJECT_ENVIRONMENT=.venv-wsl uv run python export_net.py
"""

import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PURETD = ROOT / 'vendor' / 'puretd'
CHECKPOINT = PURETD / 'best_models' / 'cubeless_prob5_512_512_256_256.pt'
OUTPUT = ROOT / 'build' / 'puretd-prob5-512-512-256-256.bin'
MD5_PREFIX = 'ac95a983'

EXPECTED = {
    'encoder_name': 'perspective196',
    'output_mode': 2,
    'hidden_sizes': [512, 512, 256, 256],
    'input_size': 196,
}


def digest(path, algo):
    h = hashlib.new(algo)
    h.update(path.read_bytes())
    return h.hexdigest()


def main():
    md5 = digest(CHECKPOINT, 'md5')
    if not md5.startswith(MD5_PREFIX):
        sys.exit(f'checkpoint md5 {md5} does not start with {MD5_PREFIX}')

    sys.path.insert(0, str(PURETD))
    import export_weights

    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    export_weights.export_model(str(CHECKPOINT), str(OUTPUT))
    header = export_weights.read_header(str(OUTPUT))
    for key, want in EXPECTED.items():
        if header[key] != want:
            sys.exit(f'header {key} = {header[key]!r}, expected {want!r}')

    print(f'checkpoint md5: {md5}')
    print(
        f'encoder: {header["encoder_name"]}, output_mode: {header["output_mode"]}, '
        f'hidden: {header["hidden_sizes"]}'
    )
    print(f'sha256: {digest(OUTPUT, "sha256")}')


if __name__ == '__main__':
    main()
