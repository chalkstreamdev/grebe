/*
local-engine/js/node.mjs — Grebe in Node: read the package's files from disk
and start one engine (Grebe release plan Task 1 Step 3).

The package's `./node` export. It is the only module of the API that imports
a Node built-in, so js/grebe.mjs loads in a browser and a bundler as it is.
The file names come from grebe.mjs GREBE_FILES. In this repo the engine's
files live in local-engine/release/, not in the package's dist/ and data/,
so this loader runs from the exported tree (Task 2).

Exports: loadGrebeNode()
*/

import { readFile } from 'node:fs/promises'
import { createGrebe, GREBE_FILES } from './grebe.mjs'

/**
 * @param {object} [args] { root }: the package's root folder as a file URL; the default is the package this file is in
 * @returns {Promise<object>} createGrebe's engine
 */
export async function loadGrebeNode ({ root = new URL('../', import.meta.url) } = {}) {
  const file = name => new URL(GREBE_FILES[name], root)
  const [{ default: createModule }, wasmBinary, weights, bearoff] = await Promise.all([
    import(file('loader').href),
    readFile(file('wasm')),
    readFile(file('weights')),
    readFile(file('bearoff')),
  ])
  return createGrebe({ createModule, weights, bearoff, wasmBinary })
}
