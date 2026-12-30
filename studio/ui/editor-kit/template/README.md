# An editor for waveod Studio

A starting point for a block's own editor in waveod Studio: a web page of yours in place of the block's knobs. Copy
this folder anywhere, make it your block's, build it, and put the two files it makes in the Studio's data folder.

The editor runs only in the Studio. On the pedal the block keeps its knobs (or its pedal editor, if it has one).

## Start

You need Node 20.19 or later (or 22.12 or later).

1. Copy this folder and open it.
2. In `editor.json`, set your block:

   ```json
   { "waveod-editor": 1, "kind": "web", "abi": 1, "block": "0x57FF0001", "params": 3,
     "name": { "en": "Editor", "pt-BR": "Editor" } }
   ```

   | field | |
   |---|---|
   | `block` | your block's id, as in its descriptor (`WVFX_ID`). Several blocks: `"blocks": ["0x...", "0x..."]` |
   | `params` | the block's number of parameters. The Studio gives the editor to a block only when the id and this number are both the block's |
   | `name` | the word on the button that opens the editor: one text, or one per language (`en` is required) |
   | `abi` | the version of the interface the editor is made for: 1 |

3. `npm install`, then `npm run build`. The result is `dist/editor.js` and `dist/editor.json`.
   (To give the editor to others, name this folder as `"editor"` in the effect's `.wvfx.json`: `tools/wvfx.py pack` builds
   it and puts it in the package. See `docs/tutorial_effect.md`, step 10.)
4. Put those two files in a folder of any name under the Studio's data folder:

   | system | folder |
   |---|---|
   | Windows | `%APPDATA%\waveodStudio\editors\my-editor\` |
   | macOS | `~/Library/Application Support/waveodStudio/editors/my-editor/` |
   | Linux | `~/waveodStudio/editors/my-editor/` |

5. Start the Studio again and select your block: its panel has a button with your word. The sheet marks the editor
   **Local**.

As built, the template shows every parameter of the block as a slider or a list. `npm run check` checks the types.

## What you write

`src/main.ts` is the whole contract: a default export with the interface's version and a `mount`.

```ts
export default {
  abi: 1,
  mount(target, host) { /* fill `target`; `host` is all you have of the Studio */ },
};
```

`host` is described in `src/kit/waveod-editor.d.ts`. In short:

| | |
|---|---|
| `host.params()` | the block's parameters, in its descriptor's order: `name`, `value`, `min`, `max`, `step`, `default`, `text` (the value as the pedal writes it), `options`, `synced` |
| `host.set(i, value)` | set parameter `i`. The value is brought into the parameter's range and step, shown at once and sent to the pedal |
| `host.hold(true / false)` | call around a drag, so the Studio leaves the parameters alone while it lasts |
| `host.on('params' / 'tempo' / 'block', fn)` | told when they change, from anywhere: your editor, a knob on the pedal, a scene, another preset. Returns a function that stops it |
| `host.tempo()`, `host.block()`, `host.language()` | beats a minute; the block's id, name and whether it is on; the Studio's language |
| `host.status(size, fn)` | the block as it runs (what its `WVFX_STATUS` answers), about 20 times a second while you listen; `null` when there is nothing to show |

With Svelte, `src/kit/block.svelte.ts` wraps that in reactive state:

```svelte
<script lang="ts">
  import { useBlock, useStatus, drag } from './kit/block.svelte';
  const block = useBlock();        // block.params, block.tempo, block.block, block.set(i, v), block.hold(on)
  const status = useStatus(12);    // status.bytes: a Uint8Array, or null
</script>
```

Svelte is a choice, not part of the contract: anything that builds to one ES module with nothing left to load
works.

## The look

The Studio's theme reaches your page as CSS custom properties, kept up when the user changes it, and its typeface is
loaded for you (`var(--f-display)`):

- grounds: `--bg --sunk --surface --deep --raised --picked`
- lines and texts: `--edge --faint --quiet --mid --second --primary`
- `--accent --accent-bg --ok --error --problem`
- your block's two colours: `--block` and `--block-dim`

Use them and the editor follows the Studio's themes, dark and light. The frame is as wide as the sheet (up to 1000
pixels) and as tall as what you put in `target`.

## What the editor cannot do

The Studio runs an editor's code in a frame of its own, because the code may be anyone's:

- no network: `fetch`, images, fonts, scripts and styles from an address do not load. The build puts everything
  in `editor.js` (styles and Svelte's runtime included); an image goes in as a `data:` address;
- no storage (`localStorage`, cookies), no other window, no access to the Studio's page;
- sending the frame to another address ends the editor;
- what you get of the pedal is your block: its parameters, name and state, the tempo and its status.

What an editor should remember between sessions belongs in the block's parameters.

## When the Studio moves on

`abi` is the version of the interface. The Studio keeps running editors made for an older one. An editor made for a
later one than the Studio has is not offered: the block keeps its knobs.
