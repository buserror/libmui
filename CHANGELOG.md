# MUI Version Changelog

## 1.4

It took a while to get a new version out, but it is rather massive.
 
* Sticky Menus! Also Refactored the menu logic. Split it into separate files for mouse and keyboard handling because, like mui.h before it, it was just getting too big.
* New "Growbox" control to resize windows.
* Added a clipboard manager API, with "Flavors" like old old style macs did.
* New "Resource Manager" (Also see [ResourceManager](doc/ResourceFile.md)):
	+ Added a Flattened Device Tree (FDT) parser in *contrib/fdt*. New "dialogs" generated with the Dialog Editor use .dtb files.
	* Introduced a proper Resource mapping system. You can now initialize MUI with a resource map, which makes managing assets and fonts much less of a headache.
	* Added a Dialog Editor tool in *tests/*. You can do pretty much all the dialog editing with it, appart from editing popup menu items.
	* You can zip your resource assets and add them to your executable, the resource map loads them from there with *minizip*
* Reworked the font system, font caches are now per size/style, and you can now instantiate fonts for use using a small descriptor, for example, "geneva:20:bi" will give you Bold+Italic.
+ Therefore added a "font" property to the controls, so labels and text boxes can now use different fonts.
* The Text Editor is finally "prime time", no longer marked as WIP in the demo. Pretty chuffed with that.
<center>
   <img src="doc/img/text_editor.png" alt="Text Editor"></br>
   <i>Multi and single line Text Editor</i>
</center>

* Added some fancy new synthetic text styles including Outline and "Skewytalics".
<center>
   <img src="doc/img/new_text_styles.png" alt="New Text Styles"></br>
   <i>New Text Styles</i>
</center>

* The Standard Put File API and dialog are now working too... could do with a better API for filtering filenames, but, works for most purpose.
<center>
   <img src="doc/img/stdput.png" alt="Standard Put File"></br>
   <i>Standard Put File</i>
</center>


## 1.3
* Split the big mui.h header into smaller headers. It was just getting too big really.
* Removed *incbin.h* -- this was incompatible with several linkers, and didn't work for webassemly. Now the fonts are just included as C arrays.
* Introduced a new *mui_control_group*. Basically the list of control is now made of (optional) multiple groups. A normal window only uses one, but for tab controls for example, that'll be quite handy.
* This introduces a new API to iterate the window/control list, you can selectively iterate all, or just the visible controls.
* There is now a standard PUT file dialog, with a "New" folder button and all.
* Added an optional close box to the window title bars.

## 1.2
* More tweaks to the menus. Popup menus can be justified left/right/center. Removed quite a few fudge factors.
* Added a notion of a control (per window) having the 'focus'. Currently listboxes and text edit boxes can have the focus.

## 1.1 -- since the release of the original version
* Added support for horizontal scrollbars.
* Added a faster (vectorized) version of an obvious 'cg' function.
* Fixed a problem with mui_timers. Also typed it now.
* Added a bunch of extra comments to mui.h
* Added a *fully justified* text style for text boxes.

## 1.0 -- original version
* Initial release. Doh.
