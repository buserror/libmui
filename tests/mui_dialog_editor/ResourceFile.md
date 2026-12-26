
Libmui resource file format is based on the device tree format used by the linux kernel,
it might sound like an odd choice but it works quite well for various reasons:
- it is a text based format, easy to read and edit
- it supports hierarchical data, which is useful for UI elements that contain other elements
- it supports properties with various data types, including strings, integers, and arrays
- it is extensible, allowing for custom properties and nodes to be added as needed
- it is widely used and supported, with existing tools available for parsing and manipulating device tree files
- The license is permissive (BSD), making it easy to integrate into other projects

It it also very easy to load, parse, panipulate and save back to disk, supports "overrides" and "includes" natively.

Apart from this esoteric choice of base format, we are just going to use a structure similar to the good old Mac resource files in terms of layout, but we'll be using text files instead of binary files.
The ID will be a string instead of a number, making it easier to remember and avoid collisions, but we will only use 4 characters for the ID to keep things short, and make it fit in a uint32_t like the rest of the library. Any extra characters will be ignored.

Here is an example of a libmui resource file defining a dialog with a button and a label:

```dts
/mui_dialogs/example_dialog {
	compatible = "mui,dialog";
	title = "Example Dialog";
	width = <300>;
	height = <200>;
	x = <100>; // optional
	y = <100>; // optional
	modal = <1>; // optional
	controls {
		button1: button@1 {
			compatible = "mui,button";
			name = "Click Me";
			id = "btn1";
			x = <50>;
			y = <100>;
			width = <100>;
			height = <30>;
		};
		label1: label@2 {
			compatible = "mui,label";
			text = "Hello, World!";
			id = "lbl1";
			x = <50>;
			y = <50>;
			width = <200>;
			height = <20>;
		};
	};
};
```

