# LibMUI Resources & Assets

Dealing with loose files for fonts, dialog layouts, and icons in C/C++ projects is usually a massive pain in the neck. You either have to use a `make install` to put them in `/usr/local/share`, or you end up with messy environment variables like `MYPROG_ASSETS_DIR` just to run the thing from your build folder.

LibMUI fixes this by letting the application carry its own backpack.

## WTH, "Device Tree" for dialogs?!?!

If you've worked with Linux kernels or embedded systems, you've seen `.dts` (source) and `.dtb` (binary) files. They are used to describe hardware.

Wait, why on earth would we use that for UI layouts?
1. **It's a Tree**: UI layouts are naturally hierarchical (Windows have Groups, which have Controls).
2. **Text Based**: `.dts` files are human-readable, easy to edit, and play nice with Git.
3. **`libfdt` is Awesome**: There's a tiny, robust, MIT-licensed library called `libfdt` that does all the heavy lifting. It's already debugged, fast, and handles everything we need.

So instead of writing a custom XML/JSON parser and format, we just piggyback on a standard that is perfect for describing nested properties.

## But is it mandatory?

Nope! LibMUI is perfectly happy even if you don't give it a backpack.

All the absolutely essential bits (like the main UI font) are still baked directly into the C code using the classic `xxd` trick. This means the library works right out of the box even without the appended ZIP. The external assets are just there for the "extra" stuff like complex dialog layouts, secondary fonts, or theme-specific icons that you don't want to bloat your C source with.

## The `.mapp` Magic (ELF + ZIP)

This is the clever bit. A `.mapp` file (MUI App) is just a standard Linux ELF executable with a ZIP file slapped onto the end of it.

```text
       The .mapp File Structure
   +=========================+  \
   | ELF Magic Header        |   |
   |-------------------------|   |
   | Compiled C Code (.text) |    > Standard OS Executable
   |-------------------------|   |  (The OS runs this natively)
   | Data & BSS              |   |
   +=========================+  /
   | ZIP Magic Header        |  \
   |-------------------------|   |
   | dialogs.dtb             |   |
   |-------------------------|    > The Appended Asset ZIP
   | mui_main_font.ttf       |   |  (LibMUI reads itself at runtime!)
   |-------------------------|   |
   | ZIP Central Directory   |   |
   +=========================+  /
```

The OS loader starts at the beginning of the file, sees the ELF header, and runs the program normally. It doesn't care that there's extra junk at the end.

Meanwhile, the ZIP format stores its "table of contents" (the Central Directory) right at the very end of the file. When LibMUI's `mui_resource_map` API opens its own executable, the ZIP library (we use `miniz`) skips the ELF part, finds the ZIP directory at the end, and suddenly the app has access to all its assets in memory.

## The `mui_resource_map` API

In your code, it's dead simple to use:

1. The `Makefile` concatenates the binary and the zip: `cat app.elf assets.zip > app.mapp`.
2. At startup, the app calls `mui_resource_map_load_all()`.
3. LibMUI scans the appended ZIP, finds all the `.dtb` files and fonts, and loads them.

No searching for paths. No missing files. The app *is* the assets.

## Why it's Cool

* **Zero Deployment**: You can just copy the `.mapp` file to another machine (or your `~/bin`) and it just works. No installers needed.
* **Local Testing**: You can run the program directly from the `build/` directory without any special environment variables.
* **Atomic Updates**: If the binary and the assets are out of sync, you'll know immediately because they are the same file.
* **Portable**: It keeps the project small and self-contained, just the way we like it.
