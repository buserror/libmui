# LibMUI Dialog Editor (ResEdit for the rest of us)

Building UI layouts in C code is tedious. You spend half your time tweaking coordinates and the other half recompiling just to see that your button is 2 pixels too far to the left.

The LibMUI Dialog Editor (`mui_dialog_editor`) is here to save your sanity. It's heavily inspired by the classic Macintosh **ResEdit**, but modernized for today's workflow.

![Dialog Editor Main Window](img/dialog_editor_v15.png)
*Behold: Visual layout without the headache.*

## Wait, why Device Tree?

As mentioned in the [Resources documentation](Resources.md), LibMUI uses the Linux Device Tree format (`.dts` for source, `.dtb` for binary) to describe UI layouts.

Why? Because it's a **proven, hierarchical format** that handles nested structures (like a Window containing a GroupBox containing Buttons) perfectly.
- It's **text-based**, so you can diff it in Git.
- It's **compact**, so it doesn't bloat your binary.
- It's **extensible**, so adding new control properties doesn't break everything.
- Also it very **efficient** you can parse the blob without allocating memory.

The editor lets you manipulate these trees based dialogs visually, and then saves them as `.dtb` blobs that LibMUI can load, all your code has to do is install "callbacks".

You can still hand-edit the .dts file if you like, decompile the .dtb with `dtc -I dtb -O dts` to get back to the source format, and then recompile it with `dtc -I dts -O dtb` to get back to the binary format. But the editor is designed to make that unnecessary for most use cases.

## Whats missing?
- Popup menu editing. You can add a popup menu control, but you have to edit the .dts file to add the menu items. This is on the roadmap, but I wanted to get the basic editor out first.


## Getting Started

1. Run `make  tests`.
2. Launch the editor: `build-.../bin/mui_shell -f build-.../app/mui_dialog_editor.mapp`.
3. Open an existing `.dtb` file or create a new one.
4. Profit.

It’s small, it’s self-contained, and it makes designing LibMUI apps actually fun.
