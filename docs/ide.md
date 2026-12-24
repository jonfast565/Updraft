# Script IDE

Write an installer and design its pages. It is an app, `updraft-ide [SCRIPT.uds]`, and a window of the [fleet console](fleet-console.md)
(**Packager** > **Script IDE**). Both are the same window (`libs/ide_ui`).

![The IDE](screenshots/ide-form-light.png)

On the left is the script ([uds-grammar.md](uds-grammar.md)), on the right its custom pages as they stand in the wizard and what the computer has to
have, below what is wrong with it. **The `.uds`
file is all there is**: no project file, and what you do in the form is written into the script.

## The script
- **Completion** comes up as you type, or with Ctrl+Space: commands, their flags after `/`, variables after `$`, page and field types. Tab takes the
  first word, the arrow keys pick another; Return stays a new line.
- **Problems** are looked for shortly after you stop typing, for Windows, macOS and Linux at once. Click one to go there. Whether the files a script
  names exist is only seen by a build.
- Find and replace, go to line, comment out and zoom are in the menus.

## Wizard pages
Pick a page or add one, then add fields. The page is drawn in a picture of the wizard: click its title or a field in there to change it (the arrow
keys go from one field to the next). The wizard's own buttons are only part of the picture.

| Field | The variable holds |
|---|---|
| Text | what was typed; **Pattern** is a regular expression it has to match |
| Checkbox | `1` or `0`; other fields below it can be shown **only if** it is ticked |
| Folder | a path |
| Dropdown, Choice | the chosen one |

- Every change is one step for **Undo**, and touches only the lines it has to: comments and everything else stay as they are.
- A new field gets a variable (`Var`). Renaming it renames it in the whole script; removing the field removes it when nothing else uses it.
- **Edit in the script** on a field means the form can't change it safely: it goes over several lines, or comes from a macro.
- Only pages asked for with `Page custom` are designed here. The built-in ones, files, shortcuts and the registry are written in the script.

## Requirements
![The requirements](screenshots/ide-requirements-light.png)

The systems it runs on, memory, free disk space, runtimes and other programs, each with the least that will do. They are the script's
[`Requires`](uds-grammar.md#prerequisites) lines: setup checks them before it installs anything. An empty field isn't checked.

**Check this computer** does the same here and lists what was found. It installs nothing, but runs the commands that find the programs (`/detect`, or
`NAME --version`) and the script's own `Requires check` functions.

Lines inside an `!if` or with a `${DEFINE}` are listed below the others; the ones with a define can only be changed in the script. A package with a memory requirement needs a
setup from this version or later; an older one refuses it.

## Preview
Walks through the real wizard for this computer. **Nothing is installed**: it is a dry run on an empty made-up computer (hence the odd folder names), without `Requires` and
`Activation`, so it is not held up by a missing program and asks no licence server. A dry run starts no programs either, so a script that looks at what one
answered may end differently than for real.

## Build
Choose the folder with the files (`File "bin"` is `bin` in it; a folder `payload` beside the script is suggested), the system and where to save. The result
is an `.upkg`:

- `updraftctl run FILE.upkg --sandbox DIR` tries it without touching the system;
- drop it on the [packager](packager.md) for a signed release.

## Not verified
It has run on macOS only. The Windows installer of the console is set up to carry it, but has not been built since.
