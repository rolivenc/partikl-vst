# Factory presets

Drop factory presets (`*.partikl`) in this folder and push. Both installers pick them up automatically:

- they are installed into **Documents/Soundkiller/PARTIKL/Presets/Factory** for the user who runs the installer
- and into a shared, read-only copy (macOS `/Library/Application Support/Soundkiller/PARTIKL/Factory Presets`,
  Windows `C:\ProgramData\Soundkiller\PARTIKL\Factory Presets`). On first launch the plugin copies any factory
  preset that is missing from Documents back in from there.

To make one: in PARTIKL, dial it in, type a name and your author name in the preset menu and press SAVE.
It lands in Documents/Soundkiller/PARTIKL/Presets/User - copy that file here.
