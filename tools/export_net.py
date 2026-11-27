"""Export a PureTD five-output net to the BGNV binary that nn_eval.c reads.

Runs the vendored export_weights.py unchanged on one checkpoint of NETS, after
checking the checkpoint's md5 against the prefix the PureTD README lists.
Prints the header fields the engine depends on and the sha256 of the output,
for the research doc.

--net picks the network:

- october: the network Grebe 1.0 ships, from the pinned tree (vendor/puretd).
  The default. It writes the same bytes as before the argument existed. Its
  file names in build/ are the shipped ones: the Makefile, the native tests
  and the release read them, so they must not change.
- november, wide: two networks that PureTD published after the pinned commit,
  on trial (docs/plans/2026-11-26-grebe-new-networks-and-sage-references.md).
  scripts/fetch-upstream.sh fetches them beside the pin, into
  vendor/puretd-nets/<md5 prefix>/.

Each NETS entry gives the checkpoint, its md5 prefix, the hidden sizes that
the export must report, the weights file in build/, and the 0-ply parity
reference in build/. parity_reference.py reads this table too. Two JS files
name the weights files again, each for its own runtime:
selfplay/players/grebe.mjs (PURETD_NETS, for Node) and bench/bench.mjs
(WEIGHTS_BY_NET, for the browser). Change a file name in all three.

The header check is the same for every network, but for the hidden sizes: the
engine's encoder gives 196 perspective inputs, the engine reads five
probabilities, and the shipped network uses ReLU. A network that differs in
one of these needs an engine change, so the export stops.

The spike uses PureTD's format unchanged. Our own versioned weights format
(spec section 3.1) is the integration plan's job.

Run from local-engine/tools/:
    UV_PROJECT_ENVIRONMENT=.venv-wsl uv run python export_net.py [--net october|november|wide]
"""

import argparse
import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PURETD = ROOT / 'vendor' / 'puretd'
TRIAL = ROOT / 'vendor' / 'puretd-nets'
BUILD = ROOT / 'build'

NETS = {
    'october': {
        'checkpoint': PURETD / 'best_models' / 'cubeless_prob5_512_512_256_256.pt',
        'md5_prefix': 'ac95a983',
        'hidden_sizes': [512, 512, 256, 256],
        'weights': BUILD / 'puretd-prob5-512-512-256-256.bin',
        'parity': BUILD / 'parity-reference.jsonl',
    },
    'november': {
        'checkpoint': TRIAL / '88b03c1c' / 'cubeless_prob5_512_512_256_256.pt',
        'md5_prefix': '88b03c1c',
        'hidden_sizes': [512, 512, 256, 256],
        'weights': BUILD / 'puretd-prob5-512-512-256-256-88b03c1c.bin',
        'parity': BUILD / 'parity-reference-november.jsonl',
    },
    'wide': {
        'checkpoint': TRIAL / 'b8d4306c' / 'cubeless_prob5_768_768_256_256_256.pt',
        'md5_prefix': 'b8d4306c',
        'hidden_sizes': [768, 768, 256, 256, 256],
        'weights': BUILD / 'puretd-prob5-768-768-256-256-256-b8d4306c.bin',
        'parity': BUILD / 'parity-reference-wide.jsonl',
    },
}

# The header fields every network must share with the shipped one. activation
# 0 is ReLU in export_weights.py's ACTIVATION_MAP.
EXPECTED = {
    'encoder_name': 'perspective196',
    'output_mode': 2,
    'input_size': 196,
    'activation': 0,
}


def digest(path, algo):
    """
    @returns {str} the hex digest of the file under the named hash
    """
    h = hashlib.new(algo)
    h.update(path.read_bytes())
    return h.hexdigest()


def checked_checkpoint(name):
    """The checkpoint of a network, after its md5 check. Exits when the file
    is missing or is not the file PureTD's README lists.

    @returns {tuple[Path, str]} the checkpoint path and its full md5
    """
    net = NETS[name]
    path = net['checkpoint']
    if not path.is_file():
        sys.exit(f'{path} is missing')

    md5 = digest(path, 'md5')
    if not md5.startswith(net['md5_prefix']):
        sys.exit(f'checkpoint md5 {md5} does not start with {net["md5_prefix"]}')

    return path, md5


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--net', choices=sorted(NETS), default='october')
    args = parser.parse_args()

    net = NETS[args.net]
    checkpoint, md5 = checked_checkpoint(args.net)
    output = net['weights']

    sys.path.insert(0, str(PURETD))
    import export_weights

    output.parent.mkdir(parents=True, exist_ok=True)
    export_weights.export_model(str(checkpoint), str(output))
    header = export_weights.read_header(str(output))
    for key, want in {**EXPECTED, 'hidden_sizes': net['hidden_sizes']}.items():
        if header[key] != want:
            sys.exit(f'header {key} = {header[key]!r}, expected {want!r}')

    print(f'net: {args.net}')
    print(f'checkpoint md5: {md5}')
    print(
        f'encoder: {header["encoder_name"]}, output_mode: {header["output_mode"]}, '
        f'activation: {header["activation"]}, hidden: {header["hidden_sizes"]}'
    )
    print(f'output: {output.name}, {output.stat().st_size} bytes')
    print(f'sha256: {digest(output, "sha256")}')


if __name__ == '__main__':
    main()
